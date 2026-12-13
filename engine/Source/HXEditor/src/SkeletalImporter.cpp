#include "HXEditor/SkeletalImporter.h"

#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"
#include "HXCore/Process.h"
#include "HXRender/Mesh.h"
#include "HXRender/SkeletalModel.h"

#include <assimp/scene.h>
#include <assimp/mesh.h>
#include <assimp/anim.h>
#include <assimp/postprocess.h>
#include <assimp/cimport.h>

#if HX_PLATFORM_WINDOWS
#include <windows.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unordered_map>
#include <vector>

namespace hx {
namespace {

float ModelUnitToMeters(ModelUnit unit) {
    switch (unit) {
        case ModelUnit::Centimeter: return 0.01f;
        case ModelUnit::Inch: return 0.0254f;
        case ModelUnit::Millimeter: return 0.001f;
        case ModelUnit::Meter:
        default: return 1.0f;
    }
}

using ImportFn = const aiScene* (*)(const char*, unsigned int);
using ReleaseFn = void (*)(const aiScene*);
using ErrorFn = const char* (*)();
#if !HX_PLATFORM_WINDOWS
using HMODULE = void*;
#endif

void CloseAssimp(HMODULE module) {
#if HX_PLATFORM_WINDOWS
    if (module) CloseAssimp(module);
#else
    (void)module;
#endif
}

struct BoneBinding {
    std::string Name;
    aiMatrix4x4 Offset;
    aiNode* Node = nullptr;
};

struct Weight {
    int Bone = -1;
    float Value = 0.0f;
};

std::string FindAssimpDll() {
#if HX_PLATFORM_WINDOWS
    const std::string exeDir = FileSystem::ExecutableDir();
    std::filesystem::path dir = std::filesystem::path(std::u8string(
        reinterpret_cast<const char8_t*>(exeDir.data()), exeDir.size()));
    for (int i = 0; i < 7; ++i) {
        const std::filesystem::path candidate = dir / "Tools" / "assimp" / "Assimp64.dll";
        std::error_code ec;
        if (std::filesystem::exists(candidate, ec)) {
            return std::string(reinterpret_cast<const char*>(candidate.u8string().c_str()));
        }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }
#endif
    return {};
}

aiVector3D SamplePosition(const aiNodeAnim* channel, double tick) {
    if (!channel || channel->mNumPositionKeys == 0) return {};
    const aiVectorKey* keys = channel->mPositionKeys;
    if (tick <= keys[0].mTime) return keys[0].mValue;
    for (unsigned i = 1; i < channel->mNumPositionKeys; ++i) {
        if (tick > keys[i].mTime) continue;
        const double span = std::max(1e-6, keys[i].mTime - keys[i - 1].mTime);
        const double t = std::clamp((tick - keys[i - 1].mTime) / span, 0.0, 1.0);
        return keys[i - 1].mValue + (keys[i].mValue - keys[i - 1].mValue) * ai_real(t);
    }
    return keys[channel->mNumPositionKeys - 1].mValue;
}

aiQuaternion SampleRotation(const aiNodeAnim* channel, double tick) {
    if (!channel || channel->mNumRotationKeys == 0) return aiQuaternion();
    const aiQuatKey* keys = channel->mRotationKeys;
    if (tick <= keys[0].mTime) return keys[0].mValue;
    for (unsigned i = 1; i < channel->mNumRotationKeys; ++i) {
        if (tick > keys[i].mTime) continue;
        const double span = std::max(1e-6, keys[i].mTime - keys[i - 1].mTime);
        const double t = std::clamp((tick - keys[i - 1].mTime) / span, 0.0, 1.0);
        aiQuaternion result;
        aiQuaternion::Interpolate(result, keys[i - 1].mValue, keys[i].mValue, ai_real(t));
        return result;
    }
    return keys[channel->mNumRotationKeys - 1].mValue;
}

aiVector3D SampleScaling(const aiNodeAnim* channel, double tick) {
    if (!channel || channel->mNumScalingKeys == 0) return aiVector3D(1.0f, 1.0f, 1.0f);
    const aiVectorKey* keys = channel->mScalingKeys;
    if (tick <= keys[0].mTime) return keys[0].mValue;
    for (unsigned i = 1; i < channel->mNumScalingKeys; ++i) {
        if (tick > keys[i].mTime) continue;
        const double span = std::max(1e-6, keys[i].mTime - keys[i - 1].mTime);
        const double t = std::clamp((tick - keys[i - 1].mTime) / span, 0.0, 1.0);
        return keys[i - 1].mValue + (keys[i].mValue - keys[i - 1].mValue) * ai_real(t);
    }
    return keys[channel->mNumScalingKeys - 1].mValue;
}

struct BakeContext {
    const aiScene* Scene = nullptr;
    bool Pretransformed = false;
    std::unordered_map<std::string, aiNode*> Nodes;
    std::unordered_map<std::string, unsigned> ChannelIndex;
    std::unordered_map<std::string, unsigned> BoneIndex;
    std::unordered_map<unsigned, aiMatrix4x4> MeshNodeGlobals;
    std::vector<BoneBinding> Bones;
    std::vector<std::vector<Weight>> Weights;
    std::vector<aiVector3D> Positions;
    std::vector<aiVector3D> Normals;
    std::vector<aiVector2D> UVs;
    std::vector<uint32_t> Indices;
    std::vector<SkeletalSubmesh> Submeshes;
};

void CollectNodes(BakeContext& context, aiNode* node, const aiMatrix4x4& parent = aiMatrix4x4()) {
    if (!node) return;
    context.Nodes[node->mName.C_Str()] = node;
    // Assimp matrices are used column-vector style (mat * vec); the overloaded
    // operator gives parent * local for this expression.
    const aiMatrix4x4 global = node->mTransformation * parent;
    for (unsigned i = 0; i < node->mNumMeshes; ++i) {
        context.MeshNodeGlobals[node->mMeshes[i]] = global;
    }
    for (unsigned i = 0; i < node->mNumChildren; ++i) CollectNodes(context, node->mChildren[i], global);
}

void ComputeGlobals(BakeContext& context, aiNode* node, const aiMatrix4x4& parent, double tick,
                    std::unordered_map<std::string, aiMatrix4x4>& globals,
                    const aiAnimation* animation) {
    if (!node) return;
    aiMatrix4x4 local = node->mTransformation;
    const auto channelIt = context.ChannelIndex.find(node->mName.C_Str());
    if (animation && channelIt != context.ChannelIndex.end()) {
        const aiNodeAnim* channel = animation->mChannels[channelIt->second];
        const aiVector3D scaling = SampleScaling(channel, tick);
        const aiQuaternion rotation = SampleRotation(channel, tick);
        const aiVector3D translation = SamplePosition(channel, tick);
        local = aiMatrix4x4(scaling, rotation, translation);
    }
    const aiMatrix4x4 global = local * parent;
    globals[node->mName.C_Str()] = global;
    for (unsigned i = 0; i < node->mNumChildren; ++i) ComputeGlobals(context, node->mChildren[i], global, tick, globals, animation);
}

} // namespace

bool BakeAssimpModel(const std::string& source, const std::string& destination, float fps,
                     const ModelImportOptions& options, std::string& error) {
    error.clear();
    const float unitScale = ModelUnitToMeters(options.Unit);
    const float userScale = options.ApplyScale ? std::clamp(options.Scale, 0.0001f, 10000.0f) : 1.0f;
    const float finalScale = unitScale * userScale;
    HX_LOG_INFO("模型导入选项：单位=%d 单位换算=%.6f 整体缩放=%s %.4f 合并网格=%s", static_cast<int>(options.Unit),
                unitScale, options.ApplyScale ? "是" : "否", userScale, options.MergeMeshes ? "是" : "否");
    const std::string dllPath = FindAssimpDll();
    HMODULE module = nullptr;
    ImportFn import = nullptr;
    ReleaseFn release = nullptr;
    ErrorFn getError = nullptr;
#if HX_PLATFORM_WINDOWS
    if (dllPath.empty()) {
        error = "未找到 Assimp64.dll（应位于 Tools/assimp/Assimp64.dll）";
        return false;
    }
    const std::wstring widePath = Utf8ToWide(dllPath);
    module = LoadLibraryW(widePath.c_str());
    if (!module) {
        error = "Assimp64.dll 加载失败：" + dllPath;
        return false;
    }
    import = reinterpret_cast<ImportFn>(GetProcAddress(module, "aiImportFile"));
    release = reinterpret_cast<ReleaseFn>(GetProcAddress(module, "aiReleaseImport"));
    getError = reinterpret_cast<ErrorFn>(GetProcAddress(module, "aiGetErrorString"));
    if (!import || !release) {
        CloseAssimp(module);
        error = "Assimp64.dll 缺少 C API 导出";
        return false;
    }
#else
    import = aiImportFile;
    release = aiReleaseImport;
    getError = aiGetErrorString;
#endif

    const unsigned flags = aiProcess_Triangulate | aiProcess_GenSmoothNormals | aiProcess_FlipUVs |
                           aiProcess_LimitBoneWeights | aiProcess_ValidateDataStructure;
    const aiScene* scene = import(source.c_str(), flags);
    if (!scene) {
        error = std::string("Assimp 导入失败：") + (getError ? getError() : "");
        CloseAssimp(module);
        return false;
    }
    HX_LOG_INFO("Assimp 场景：mesh=%u 材质=%u 动画=%u 骨骼=%u", scene->mNumMeshes, scene->mNumMaterials,
                scene->mNumAnimations, scene->mNumSkeletons);
    // Static meshes need Assimp's full node/pre-transform pass. For skinned
    // animated meshes that post-process would destroy the bone data, so only
    // static scenes take this path. This mirrors the reference ModelViewer's
    // PreTransformVertices import and avoids duplicated FBX pivots/scales.
    const bool staticModel = scene->mNumAnimations == 0;
    if (staticModel) {
        release(scene);
        const unsigned staticFlags = aiProcess_Triangulate | aiProcess_GenSmoothNormals | aiProcess_FlipUVs |
                                     aiProcess_ValidateDataStructure | aiProcess_PreTransformVertices;
        scene = import(source.c_str(), staticFlags);
        if (!scene) {
            error = std::string("Assimp 静态模型导入失败：") + (getError ? getError() : "");
            CloseAssimp(module);
            return false;
        }
        HX_LOG_INFO("Assimp 静态模型：已使用 PreTransformVertices（合并节点变换）");
    }
    unsigned meshBoneCount = 0;
    for (unsigned m = 0; m < scene->mNumMeshes; ++m) {
        meshBoneCount += scene->mMeshes[m]->mNumBones;
        if (scene->mMeshes[m]->mNumBones > 0) {
            HX_LOG_INFO("  mesh[%u] %s：顶点=%u 骨骼=%u", m, scene->mMeshes[m]->mName.C_Str(),
                        scene->mMeshes[m]->mNumVertices, scene->mMeshes[m]->mNumBones);
        }
    }
    HX_LOG_INFO("Assimp 网格骨骼总数：%u", meshBoneCount);

    BakeContext context;
    context.Scene = scene;
    context.Pretransformed = staticModel;
    for (unsigned m = 0; m < scene->mNumMeshes; ++m) {
        const aiMesh* mesh = scene->mMeshes[m];
        for (unsigned b = 0; b < mesh->mNumBones; ++b) {
            const aiBone* bone = mesh->mBones[b];
            const std::string name = bone->mName.C_Str();
            if (context.BoneIndex.find(name) != context.BoneIndex.end()) continue;
            BoneBinding binding;
            binding.Name = name;
            binding.Offset = bone->mOffsetMatrix;
            binding.Node = nullptr;
            context.BoneIndex[name] = static_cast<unsigned>(context.Bones.size());
            context.Bones.push_back(binding);
        }
    }
    CollectNodes(context, scene->mRootNode);
    for (BoneBinding& bone : context.Bones) {
        const auto found = context.Nodes.find(bone.Name);
        if (found != context.Nodes.end()) bone.Node = found->second;
    }

    const unsigned baseVertex = 0;
    (void)baseVertex;
    for (unsigned m = 0; m < scene->mNumMeshes; ++m) {
        const aiMesh* mesh = scene->mMeshes[m];
        const unsigned vertexStart = static_cast<unsigned>(context.Positions.size());
        const uint32_t indexStart = static_cast<uint32_t>(context.Indices.size());
        // Static meshes are baked with their node transform, matching the FBX
        // SDK/Program.cs path. Only animated meshes use the skin matrices.
        const bool skinned = scene->mNumAnimations > 0 && mesh->mNumBones > 0;
        const auto globalIt = context.MeshNodeGlobals.find(m);
        const aiMatrix4x4 meshGlobal = globalIt != context.MeshNodeGlobals.end() ? globalIt->second : aiMatrix4x4();
        aiMatrix3x3 normalMatrix(meshGlobal);
        normalMatrix.Inverse();
        normalMatrix.Transpose();
        for (unsigned v = 0; v < mesh->mNumVertices; ++v) {
            aiVector3D position = mesh->mVertices[v];
            aiVector3D normal = mesh->mNormals ? mesh->mNormals[v] : aiVector3D(0, 1, 0);
            if (!skinned) {
                // Animated scenes still need node transforms for static child
                // meshes; pre-transformed static scenes must not apply them twice.
                if (!context.Pretransformed) {
                    position = meshGlobal * position;
                    normal = normalMatrix * normal;
                }
            }
            context.Positions.push_back(position);
            context.Normals.push_back(normal);
            context.UVs.push_back(mesh->mTextureCoords[0] ? aiVector2D(mesh->mTextureCoords[0][v].x,
                                                                        mesh->mTextureCoords[0][v].y)
                                                           : aiVector2D(0, 0));
            context.Weights.emplace_back();
        }
        for (unsigned b = 0; b < mesh->mNumBones; ++b) {
            const aiBone* bone = mesh->mBones[b];
            const auto boneIndex = context.BoneIndex.find(bone->mName.C_Str());
            if (boneIndex == context.BoneIndex.end()) continue;
            for (unsigned w = 0; w < bone->mNumWeights; ++w) {
                const aiVertexWeight& weight = bone->mWeights[w];
                if (weight.mVertexId >= mesh->mNumVertices) continue;
                context.Weights[vertexStart + weight.mVertexId].push_back(
                    Weight{static_cast<int>(boneIndex->second), weight.mWeight});
            }
        }
        for (unsigned f = 0; f < mesh->mNumFaces; ++f) {
            const aiFace& face = mesh->mFaces[f];
            for (unsigned i = 0; i < face.mNumIndices; ++i) context.Indices.push_back(vertexStart + face.mIndices[i]);
        }
        context.Submeshes.push_back(
            SkeletalSubmesh{indexStart, static_cast<uint32_t>(context.Indices.size()) - indexStart});
    }
    if (context.Positions.empty() || context.Indices.empty()) {
        release(scene);
        CloseAssimp(module);
        error = "模型没有可用三角面";
        return false;
    }

    const aiAnimation* animation = scene->mNumAnimations > 0 ? scene->mAnimations[0] : nullptr;
    if (animation) {
        for (unsigned i = 0; i < animation->mNumChannels; ++i) {
            context.ChannelIndex[animation->mChannels[i]->mNodeName.C_Str()] = i;
        }
    }
    const double ticksPerSecond = animation && animation->mTicksPerSecond > 0.0 ? animation->mTicksPerSecond : 25.0;
    const double duration = animation ? animation->mDuration / ticksPerSecond : 0.0;
    const int frameCount = animation ? std::clamp(static_cast<int>(std::ceil(duration * fps)) + 1, 2, 3000) : 1;

    std::vector<std::vector<Vertex>> frames(frameCount);
    for (int frame = 0; frame < frameCount; ++frame) {
        const double seconds = frameCount > 1 ? duration * static_cast<double>(frame) / (frameCount - 1) : 0.0;
        const double tick = seconds * ticksPerSecond;
        std::unordered_map<std::string, aiMatrix4x4> globals;
        ComputeGlobals(context, scene->mRootNode, aiMatrix4x4(), tick, globals, animation);

        std::vector<aiMatrix4x4> boneMatrices(context.Bones.size());
        for (size_t b = 0; b < context.Bones.size(); ++b) {
            const aiMatrix4x4 global = context.Bones[b].Node ? globals[context.Bones[b].Name] : aiMatrix4x4();
            boneMatrices[b] = context.Bones[b].Offset * global;
        }

        frames[frame].resize(context.Positions.size());
        for (size_t v = 0; v < context.Positions.size(); ++v) {
            aiVector3D position = context.Positions[v];
            aiVector3D normal = context.Normals[v];
            if (!context.Weights[v].empty()) {
                aiVector3D skinnedPosition(0.0f, 0.0f, 0.0f);
                aiVector3D skinnedNormal(0.0f, 0.0f, 0.0f);
                float totalWeight = 0.0f;
                for (const Weight& weight : context.Weights[v]) {
                    if (weight.Bone < 0 || weight.Bone >= static_cast<int>(boneMatrices.size())) continue;
                    aiVector3D p = position;
                    p *= boneMatrices[weight.Bone];
                    aiVector3D n = normal;
                    // Use the 3x3 part for normals; the 4x4 form would add translation.
                    const aiMatrix3x3 normalBone(boneMatrices[weight.Bone]);
                    n = normalBone * n;
                    skinnedPosition += p * weight.Value;
                    skinnedNormal += n * weight.Value;
                    totalWeight += weight.Value;
                }
                if (totalWeight > 0.0001f) {
                    position = skinnedPosition / totalWeight;
                    normal = skinnedNormal / totalWeight;
                }
            }
            Vertex& vertex = frames[frame][v];
            const aiVector3D scaled = position * finalScale;
            vertex.Position = Vec3{scaled.x, scaled.y, scaled.z};
            const aiVector3D normalized = normal.Normalize();
            vertex.Normal = Vec3{normalized.x, normalized.y, normalized.z};
            vertex.UV = Vec2{context.UVs[v].x, context.UVs[v].y};
        }
    }

    std::vector<uint8_t> data;
    const auto writeValue = [&](const void* value, size_t size) {
        const size_t offset = data.size();
        data.resize(offset + size);
        std::memcpy(data.data() + offset, value, size);
    };
    const uint32_t magic = 0x4858534B;
    const uint32_t version = 2;
    const uint32_t frameCountValue = static_cast<uint32_t>(frameCount);
    const uint32_t vertexCount = static_cast<uint32_t>(context.Positions.size());
    const uint32_t indexCount = static_cast<uint32_t>(context.Indices.size());
    std::vector<SkeletalSubmesh> submeshes;
    if (options.MergeMeshes || context.Submeshes.empty()) {
        submeshes.push_back(SkeletalSubmesh{0, indexCount});
    } else {
        submeshes = context.Submeshes;
    }
    const uint32_t submeshCount = static_cast<uint32_t>(submeshes.size());
    writeValue(&magic, sizeof(magic));
    writeValue(&version, sizeof(version));
    writeValue(&frameCountValue, sizeof(frameCountValue));
    writeValue(&fps, sizeof(fps));
    writeValue(&vertexCount, sizeof(vertexCount));
    writeValue(&indexCount, sizeof(indexCount));
    writeValue(&submeshCount, sizeof(submeshCount));
    writeValue(context.Indices.data(), context.Indices.size() * sizeof(uint32_t));
    writeValue(submeshes.data(), submeshes.size() * sizeof(SkeletalSubmesh));
    for (const std::vector<Vertex>& frame : frames) {
        writeValue(frame.data(), frame.size() * sizeof(Vertex));
    }

    release(scene);
    CloseAssimp(module);

    if (!FileSystem::WriteBinary(destination, data.data(), data.size())) {
        error = "写入 .hxskel 失败";
        return false;
    }
    HX_LOG_INFO("骨骼模型已烘焙：%s（%d 帧，%u 顶点，%u 子网格）", destination.c_str(), frameCount, vertexCount,
                submeshCount);
    return true;
}

float ModelUnitScale(ModelUnit unit) { return ModelUnitToMeters(unit); }

} // namespace hx
