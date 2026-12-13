// HXEngine Android editor bridge.
//
// The Android editor deliberately keeps the engine viewport native and the
// editor chrome in Java. This keeps the touch UI responsive while reusing the
// same Scene/Renderer code as the desktop and runtime builds.

#include "HXRuntime/EngineContext.h"

#include "HXCore/Config.h"
#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"
#include "HXCore/Window.h"
#include "HXEditor/SkeletalImporter.h"
#include "HXRender/SceneManager.h"

#include <android/log.h>
#include <android/native_window_jni.h>
#include <jni.h>

#include <assimp/cimport.h>
#include <assimp/material.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <assimp/texture.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct AndroidEditorState {
    hx::Window Window;
    hx::EngineContext Context;
    ANativeWindow* NativeWindow = nullptr;
    std::string ProjectPath;
    int Selected = -1;
    int DragMode = 0;
    bool Ready = false;
    bool Dragging = false;
    uint32_t Width = 1;
    uint32_t Height = 1;
    std::mutex Mutex;
};

AndroidEditorState* g_editor = nullptr;

std::string FromJava(JNIEnv* env, jstring value) {
    if (!value) return {};
    const char* chars = env->GetStringUTFChars(value, nullptr);
    std::string result = chars ? chars : "";
    if (chars) env->ReleaseStringUTFChars(value, chars);
    return result;
}

std::string EscapeJson(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            default: out += c; break;
        }
    }
    return out;
}

hx::Scene* CurrentScene() {
    if (!g_editor || !g_editor->Ready) return nullptr;
    if (g_editor->Context.Scenes.Scenes.empty()) return nullptr;
    return &g_editor->Context.Scenes.Current();
}

bool ScreenRay(float x, float y, hx::Vec3& origin, hx::Vec3& direction) {
    hx::Scene* scene = CurrentScene();
    if (!scene) return false;
    hx::Camera& camera = scene->ViewCamera;
    camera.Aspect = static_cast<float>(g_editor->Width) / std::max(1.0f, static_cast<float>(g_editor->Height));
    const float ndcX = (x / static_cast<float>(g_editor->Width)) * 2.0f - 1.0f;
    const float ndcY = (y / static_cast<float>(g_editor->Height)) * 2.0f - 1.0f;
    const hx::Vec3 forward = camera.Forward();
    hx::Vec3 right = hx::Normalize(hx::Cross(forward, hx::Vec3{0, 1, 0}));
    if (hx::Length(right) < 1e-5f) right = {1, 0, 0};
    const hx::Vec3 up = hx::Cross(right, forward);
    const float tanHalf = std::tan(hx::Radians(camera.FovYDegrees) * 0.5f);
    origin = camera.Position();
    direction = hx::Normalize(forward + right * (ndcX * tanHalf * camera.Aspect) - up * (ndcY * tanHalf));
    return true;
}

int PickEntity(float x, float y) {
    hx::Scene* scene = CurrentScene();
    if (!scene) return -1;
    hx::Vec3 origin;
    hx::Vec3 direction;
    if (!ScreenRay(x, y, origin, direction)) return -1;
    float best = 1e30f;
    int bestIndex = -1;
    for (int i = 0; i < static_cast<int>(scene->Entities.size()); ++i) {
        const hx::Entity& entity = scene->Entities[static_cast<size_t>(i)];
        const hx::Vec3 oc = entity.Position - origin;
        const float tca = hx::Dot(oc, direction);
        if (tca < 0.0f) continue;
        const float radius = std::max({entity.Scale.x, entity.Scale.y, entity.Scale.z}) * 1.2f;
        const float d2 = hx::Dot(oc, oc) - tca * tca;
        if (d2 > radius * radius) continue;
        const float t = tca - std::sqrt(std::max(0.0f, radius * radius - d2));
        if (t < best) {
            best = t;
            bestIndex = i;
        }
    }
    return bestIndex;
}

float TerrainHeight(const hx::TerrainData& terrain, float localX, float localZ) {
    const int cells = std::max(2, terrain.Resolution);
    const int row = cells + 1;
    if (terrain.Heights.size() != static_cast<size_t>(row) * row) return 0.0f;
    const float halfW = std::max(0.001f, terrain.Width * 0.5f);
    const float halfD = std::max(0.001f, terrain.Depth * 0.5f);
    if (localX < -halfW || localX > halfW || localZ < -halfD || localZ > halfD) return 0.0f;
    const float fx = (localX + halfW) / (halfW * 2.0f) * cells;
    const float fz = (localZ + halfD) / (halfD * 2.0f) * cells;
    const int x0 = std::clamp(static_cast<int>(std::floor(fx)), 0, cells - 1);
    const int z0 = std::clamp(static_cast<int>(std::floor(fz)), 0, cells - 1);
    const int x1 = std::min(cells, x0 + 1);
    const int z1 = std::min(cells, z0 + 1);
    const float tx = fx - x0;
    const float tz = fz - z0;
    const float h0 = terrain.Heights[static_cast<size_t>(z0) * row + x0] +
                     (terrain.Heights[static_cast<size_t>(z0) * row + x1] -
                      terrain.Heights[static_cast<size_t>(z0) * row + x0]) * tx;
    const float h1 = terrain.Heights[static_cast<size_t>(z1) * row + x0] +
                     (terrain.Heights[static_cast<size_t>(z1) * row + x1] -
                      terrain.Heights[static_cast<size_t>(z1) * row + x0]) * tx;
    return (h0 + (h1 - h0) * tz) * terrain.HeightScale;
}

int PickTerrain(float x, float y, hx::Vec3& hit) {
    hx::Scene* scene = CurrentScene();
    if (!scene) return -1;
    hx::Vec3 origin;
    hx::Vec3 direction;
    if (!ScreenRay(x, y, origin, direction)) return -1;
    int bestIndex = -1;
    float bestDistance = 1e30f;
    for (int i = 0; i < static_cast<int>(scene->Entities.size()); ++i) {
        const hx::Entity& entity = scene->Entities[static_cast<size_t>(i)];
        if (!entity.Terrain.Enabled || entity.Terrain.Heights.empty()) continue;
        const float sx = std::abs(entity.Scale.x) < 1e-4f ? 1.0f : entity.Scale.x;
        const float sy = std::abs(entity.Scale.y) < 1e-4f ? 1.0f : entity.Scale.y;
        const float sz = std::abs(entity.Scale.z) < 1e-4f ? 1.0f : entity.Scale.z;
        const float halfW = entity.Terrain.Width * 0.5f * std::abs(sx);
        const float halfD = entity.Terrain.Depth * 0.5f * std::abs(sz);
        for (float t = 0.1f; t < 250.0f; t += 0.1f) {
            const hx::Vec3 p = origin + direction * t;
            if (p.x < entity.Position.x - halfW || p.x > entity.Position.x + halfW ||
                p.z < entity.Position.z - halfD || p.z > entity.Position.z + halfD) {
                continue;
            }
            const float localX = (p.x - entity.Position.x) / sx;
            const float localZ = (p.z - entity.Position.z) / sz;
            const float terrainY = entity.Position.y + TerrainHeight(entity.Terrain, localX, localZ) * sy;
            if (p.y <= terrainY) {
                if (t < bestDistance) {
                    bestDistance = t;
                    bestIndex = i;
                    hit = {p.x, terrainY, p.z};
                }
                break;
            }
        }
    }
    return bestIndex;
}

int SculptTerrain(float x, float y, int mode, float radius, float strength) {
    hx::Scene* scene = CurrentScene();
    if (!scene) return -1;
    hx::Vec3 hit;
    const int index = PickTerrain(x, y, hit);
    if (index < 0 || index >= static_cast<int>(scene->Entities.size())) return -1;
    hx::Entity& entity = scene->Entities[static_cast<size_t>(index)];
    hx::TerrainData& terrain = entity.Terrain;
    const int cells = std::max(2, terrain.Resolution);
    const int row = cells + 1;
    if (terrain.Heights.size() != static_cast<size_t>(row) * row) return -1;
    const float sx = std::abs(entity.Scale.x) < 1e-4f ? 1.0f : entity.Scale.x;
    const float sz = std::abs(entity.Scale.z) < 1e-4f ? 1.0f : entity.Scale.z;
    const float localX = (hit.x - entity.Position.x) / sx;
    const float localZ = (hit.z - entity.Position.z) / sz;
    const float cellW = terrain.Width / cells;
    const float cellD = terrain.Depth / cells;
    const int minX = std::clamp(static_cast<int>(std::floor((localX - radius) / cellW + cells * 0.5f)), 0, cells);
    const int maxX = std::clamp(static_cast<int>(std::ceil((localX + radius) / cellW + cells * 0.5f)), 0, cells);
    const int minZ = std::clamp(static_cast<int>(std::floor((localZ - radius) / cellD + cells * 0.5f)), 0, cells);
    const int maxZ = std::clamp(static_cast<int>(std::ceil((localZ + radius) / cellD + cells * 0.5f)), 0, cells);
    for (int z = minZ; z <= maxZ; ++z) {
        for (int xIndex = minX; xIndex <= maxX; ++xIndex) {
            const float wx = (static_cast<float>(xIndex) - cells * 0.5f) * cellW;
            const float wz = (static_cast<float>(z) - cells * 0.5f) * cellD;
            const float distance = std::sqrt((wx - localX) * (wx - localX) + (wz - localZ) * (wz - localZ));
            if (distance > radius) continue;
            const float falloff = 1.0f - distance / radius;
            const float weight = falloff * falloff;
            const int heightIndex = z * row + xIndex;
            if (mode == 0) terrain.Heights[heightIndex] += strength * 0.02f * weight;
            else if (mode == 1) terrain.Heights[heightIndex] -= strength * 0.02f * weight;
            else {
                float sum = 0.0f;
                int count = 0;
                for (int dz = -1; dz <= 1; ++dz) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int hx = std::clamp(xIndex + dx, 0, cells);
                        const int hz = std::clamp(z + dz, 0, cells);
                        sum += terrain.Heights[hz * row + hx];
                        ++count;
                    }
                }
                terrain.Heights[heightIndex] += (sum / count - terrain.Heights[heightIndex]) * strength * weight;
            }
            terrain.Heights[heightIndex] = std::clamp(terrain.Heights[heightIndex], -2.0f, 2.0f);
        }
    }
    ++terrain.Revision;
    return index;
}

std::string SceneInfo() {
    std::ostringstream stream;
    stream << "{";
    hx::Scene* scene = CurrentScene();
    if (!scene) {
        stream << "\"ready\":false}";
        return stream.str();
    }
    stream << "\"ready\":true,\"scene\":\"" << EscapeJson(scene->Name) << "\",\"selected\":"
           << g_editor->Selected << ",\"sceneIndex\":" << g_editor->Context.Scenes.ActiveIndex
           << ",\"is2D\":" << (scene->Is2D ? 1 : 0)
           << ",\"gravity\":" << (scene->GravityEnabled ? 1 : 0)
           << ",\"cameraPhysics\":" << (scene->CameraPhysics ? 1 : 0)
           << ",\"orthoHeight\":" << scene->OrthoHeight
           << ",\"lightX\":" << scene->LightDirection.x << ",\"lightY\":" << scene->LightDirection.y
           << ",\"lightZ\":" << scene->LightDirection.z << ",\"ambient\":" << scene->Ambient
           << ",\"gridAlpha\":" << scene->GridAlpha
           << ",\"scenes\":[";
    for (size_t i = 0; i < g_editor->Context.Scenes.Scenes.size(); ++i) {
        if (i) stream << ',';
        stream << "{\"index\":" << i << ",\"name\":\""
               << EscapeJson(g_editor->Context.Scenes.Scenes[i].Name) << "\"}";
    }
    stream << "],\"cutscenes\":[";
    for (size_t i = 0; i < scene->Cutscenes.size(); ++i) {
        if (i) stream << ',';
        stream << "{\"index\":" << i << ",\"name\":\""
               << EscapeJson(scene->Cutscenes[i].Name) << "\",\"duration\":"
               << scene->Cutscenes[i].Duration << ",\"keys\":" << scene->Cutscenes[i].Keys.size()
               << ",\"video\":\"" << EscapeJson(scene->Cutscenes[i].Video) << "\"}";
    }
    stream << "],\"animations\":[";
    for (size_t i = 0; i < scene->Animations.size(); ++i) {
        if (i) stream << ',';
        stream << "{\"index\":" << i << ",\"name\":\""
               << EscapeJson(scene->Animations[i].Name) << "\",\"duration\":"
               << scene->Animations[i].Duration << ",\"tracks\":"
               << scene->Animations[i].Tracks.size() << "}";
    }
    stream << "],\"entities\":[";    for (size_t i = 0; i < scene->Entities.size(); ++i) {
        const hx::Entity& entity = scene->Entities[i];
        if (i) stream << ',';
        stream << "{\"index\":" << i << ",\"name\":\"" << EscapeJson(entity.Name) << "\",\"x\":"
               << entity.Position.x << ",\"y\":" << entity.Position.y << ",\"z\":" << entity.Position.z
               << ",\"rx\":" << entity.RotationDegrees.x << ",\"ry\":" << entity.RotationDegrees.y
               << ",\"rz\":" << entity.RotationDegrees.z << ",\"sx\":" << entity.Scale.x
               << ",\"sy\":" << entity.Scale.y << ",\"sz\":" << entity.Scale.z
               << ",\"r\":" << entity.Color.x << ",\"g\":" << entity.Color.y << ",\"b\":"
               << entity.Color.z << ",\"a\":" << entity.Color.w
               << ",\"collision\":" << (entity.Collision ? 1 : 0)
               << ",\"physics\":" << (entity.Physics ? 1 : 0)
               << ",\"layer\":" << entity.Layer
               << ",\"model\":\"" << EscapeJson(entity.ModelAsset) << "\",\"texture\":\""
               << EscapeJson(entity.TextureAsset) << "\""
               << ",\"terrain\":" << (entity.Terrain.Enabled ? 1 : 0)
               << ",\"terrainW\":" << entity.Terrain.Width
               << ",\"terrainD\":" << entity.Terrain.Depth
               << ",\"terrainH\":" << entity.Terrain.HeightScale << "}";
    }
    stream << "]}";
    return stream.str();
}

void SaveProject() {
    if (!g_editor || !g_editor->Ready) return;
    const std::string path = g_editor->Context.CurrentProject.IsLoaded()
                                 ? g_editor->Context.CurrentProject.SceneFile()
                                 : hx::FileSystem::Join(g_editor->ProjectPath, "Config/Scenes.hxscene");
    if (g_editor->Context.Scenes.SaveToFile(path)) {
        HX_LOG_INFO("Android 编辑器：场景已保存 %s", path.c_str());
    } else {
        HX_LOG_ERROR("Android 编辑器：场景保存失败 %s", path.c_str());
    }
}

void WriteLe16(std::ostream& out, uint16_t value) {
    char bytes[2] = {static_cast<char>(value & 0xff), static_cast<char>((value >> 8) & 0xff)};
    out.write(bytes, 2);
}

void WriteLe32(std::ostream& out, uint32_t value) {
    char bytes[4] = {static_cast<char>(value & 0xff), static_cast<char>((value >> 8) & 0xff),
                     static_cast<char>((value >> 16) & 0xff), static_cast<char>((value >> 24) & 0xff)};
    out.write(bytes, 4);
}

bool WriteBmp32(const std::string& path, uint32_t width, uint32_t height, const aiTexel* pixels) {
    if (!pixels || width == 0 || height == 0) return false;
    const uint32_t rowBytes = width * 4;
    const uint32_t imageBytes = rowBytes * height;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    out.put('B'); out.put('M');
    WriteLe32(out, 54 + imageBytes);
    WriteLe16(out, 0); WriteLe16(out, 0);
    WriteLe32(out, 54);
    WriteLe32(out, 40);
    WriteLe32(out, width); WriteLe32(out, height);
    WriteLe16(out, 1); WriteLe16(out, 32);
    WriteLe32(out, 0);
    WriteLe32(out, imageBytes);
    WriteLe32(out, 2835); WriteLe32(out, 2835);
    WriteLe32(out, 0); WriteLe32(out, 0);
    for (int y = static_cast<int>(height) - 1; y >= 0; --y) {
        for (uint32_t x = 0; x < width; ++x) {
            const aiTexel& texel = pixels[static_cast<size_t>(y) * width + x];
            out.put(static_cast<char>(texel.b));
            out.put(static_cast<char>(texel.g));
            out.put(static_cast<char>(texel.r));
            out.put(static_cast<char>(texel.a));
        }
    }
    return out.good();
}

std::string ExtractAssimpTexture(const std::string& source, const std::string& stem) {
    const aiScene* scene = aiImportFile(source.c_str(), aiProcess_Triangulate);
    if (!scene) return {};
    int chosenTexture = -1;
    std::string chosenExternal;
    uint64_t chosenScore = 0;
    for (unsigned m = 0; m < scene->mNumMaterials; ++m) {
        aiString texturePath;
        if (aiGetMaterialTexture(scene->mMaterials[m], aiTextureType_DIFFUSE, 0, &texturePath,
                                 nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) != aiReturn_SUCCESS) {
            continue;
        }
        const std::string path = texturePath.C_Str();
        if (path.empty()) continue;
        if (path[0] == '*') {
            const int index = std::atoi(path.c_str() + 1);
            if (index < 0 || index >= static_cast<int>(scene->mNumTextures)) continue;
            const aiTexture* texture = scene->mTextures[index];
            if (!texture || !texture->pcData) continue;
            const uint64_t score = texture->mHeight > 0
                                       ? static_cast<uint64_t>(texture->mWidth) * texture->mHeight * 4
                                       : static_cast<uint64_t>(texture->mWidth);
            if (score > chosenScore) {
                chosenScore = score;
                chosenTexture = index;
                chosenExternal.clear();
            }
        } else {
            const size_t slash = source.find_last_of("/\\");
            const std::string dir = slash == std::string::npos ? std::string() : source.substr(0, slash + 1);
            std::string normalized = path;
            std::replace(normalized.begin(), normalized.end(), '\\', '/');
            const std::string external = dir + normalized;
            const std::vector<uint8_t> data = hx::FileSystem::ReadBinary(external);
            if (data.empty()) continue;
            if (data.size() > chosenScore) {
                chosenScore = data.size();
                chosenTexture = -1;
                chosenExternal = external;
            }
        }
    }
    if (chosenTexture < 0 && chosenExternal.empty()) {
        aiReleaseImport(scene);
        return {};
    }
    const std::string directory = g_editor->Context.CurrentProject.Resolve("Assets/Images");
    std::error_code directoryError;
    std::filesystem::create_directories(std::filesystem::path(directory), directoryError);
    std::string extension = "bmp";
    std::string destination = hx::FileSystem::Join(directory, stem + "_texture.bmp");
    bool ok = false;
    if (chosenTexture >= 0) {
        const aiTexture* texture = scene->mTextures[chosenTexture];
        if (texture->mHeight > 0) {
            ok = WriteBmp32(destination, texture->mWidth, texture->mHeight,
                            reinterpret_cast<const aiTexel*>(texture->pcData));
        } else {
            if (texture->CheckFormat("jpg") || texture->CheckFormat("jpeg")) extension = "jpg";
            else if (texture->CheckFormat("bmp")) extension = "bmp";
            else if (texture->CheckFormat("tga")) extension = "tga";
            else extension = "png";
            destination = hx::FileSystem::Join(directory, stem + "_texture." + extension);
            ok = hx::FileSystem::WriteBinary(destination, texture->pcData, texture->mWidth);
        }
    } else {
        const size_t dot = chosenExternal.find_last_of('.');
        if (dot != std::string::npos) extension = chosenExternal.substr(dot + 1);
        destination = hx::FileSystem::Join(directory, stem + "_texture." + extension);
        const std::vector<uint8_t> data = hx::FileSystem::ReadBinary(chosenExternal);
        ok = !data.empty() && hx::FileSystem::WriteBinary(destination, data.data(), data.size());
    }
    aiReleaseImport(scene);
    if (!ok) return {};
    HX_LOG_INFO("Android 模型贴图已提取：%s（%llu 字节）", destination.c_str(),
                static_cast<unsigned long long>(chosenScore));
    return g_editor->Context.CurrentProject.Relative(destination);
}

} // namespace

extern "C" {

JNIEXPORT jboolean JNICALL Java_com_hxengine_editor_EditorSurface_nativeCreate(JNIEnv* env, jobject,
                                                                                jobject surface,
                                                                                jstring projectPath,
                                                                                jint width, jint height) {
    if (!surface) return JNI_FALSE;
    if (g_editor) {
        delete g_editor;
        g_editor = nullptr;
    }
    g_editor = new AndroidEditorState();
    g_editor->NativeWindow = ANativeWindow_fromSurface(env, surface);
    if (!g_editor->NativeWindow) {
        delete g_editor;
        g_editor = nullptr;
        return JNI_FALSE;
    }
    g_editor->ProjectPath = FromJava(env, projectPath);
    hx::WindowDesc desc;
    desc.Title = "HXEngine Android Editor";
    desc.Width = static_cast<uint32_t>(std::max(1, static_cast<int>(width)));
    desc.Height = static_cast<uint32_t>(std::max(1, static_cast<int>(height)));
    desc.NativeWindow = g_editor->NativeWindow;
    if (!g_editor->Window.Create(desc)) {
        ANativeWindow_release(g_editor->NativeWindow);
        delete g_editor;
        g_editor = nullptr;
        return JNI_FALSE;
    }
    g_editor->Width = g_editor->Window.Width();
    g_editor->Height = g_editor->Window.Height();
    hx::EngineConfig config = hx::EngineConfig::Load("Config/HXEngine.ini");
    config.ProjectPath = g_editor->ProjectPath;
    config.EditorMode = true;
    config.DemoMode = false;
    config.ShowHud = false;
    config.Validation = false;
    config.FramesInFlight = 2;
    config.Width = g_editor->Width;
    config.Height = g_editor->Height;
    config.Vulkan = hx::DefaultVulkanVersion();
    if (!g_editor->Context.Init(config, &g_editor->Window)) {
        HX_LOG_ERROR("Android 编辑器：EngineContext 初始化失败");
        g_editor->Window.Destroy();
        ANativeWindow_release(g_editor->NativeWindow);
        delete g_editor;
        g_editor = nullptr;
        return JNI_FALSE;
    }
    g_editor->Ready = true;
    HX_LOG_INFO("Android 编辑器已启动：%ux%u，项目 %s", g_editor->Width, g_editor->Height,
                g_editor->ProjectPath.c_str());
    return JNI_TRUE;
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeDestroy(JNIEnv*, jobject) {
    AndroidEditorState* state = g_editor;
    if (!state) return;
    g_editor = nullptr;
    {
        std::lock_guard<std::mutex> lock(state->Mutex);
        if (state->Ready) {
            state->Context.Device.WaitIdle();
            state->Context.Shutdown();
            state->Window.Destroy();
            ANativeWindow_release(state->NativeWindow);
        }
    }
    delete state;
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeResize(JNIEnv*, jobject, jint width,
                                                                           jint height) {
    if (!g_editor || !g_editor->Ready || width <= 0 || height <= 0) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    g_editor->Width = static_cast<uint32_t>(width);
    g_editor->Height = static_cast<uint32_t>(height);
    g_editor->Window.OnResized(g_editor->Width, g_editor->Height);
    g_editor->Context.RecreateSwapchain(g_editor->Width, g_editor->Height);
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeFrame(JNIEnv*, jobject) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    if (g_editor->Window.IsMinimized()) return;
    if (g_editor->Window.ConsumeResized()) {
        g_editor->Context.RecreateSwapchain(g_editor->Window.Width(), g_editor->Window.Height());
    }
    uint32_t imageIndex = 0;
    VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
    if (!g_editor->Context.Device.BeginFrame(g_editor->Context.Swapchain, imageIndex, commandBuffer)) {
        g_editor->Context.RecreateSwapchain(g_editor->Window.Width(), g_editor->Window.Height());
        return;
    }
    g_editor->Context.RenderFrame(commandBuffer, imageIndex, g_editor->Context.Swapchain.Extent());
    if (!g_editor->Context.Device.EndFrame(commandBuffer, imageIndex)) {
        g_editor->Context.RecreateSwapchain(g_editor->Window.Width(), g_editor->Window.Height());
    }
}

JNIEXPORT jint JNICALL Java_com_hxengine_editor_EditorSurface_nativePick(JNIEnv*, jobject, jfloat x,
                                                                         jfloat y) {
    if (!g_editor || !g_editor->Ready) return -1;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    g_editor->Selected = PickEntity(x, y);
    return g_editor->Selected;
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeTap(JNIEnv*, jobject, jfloat x,
                                                                        jfloat y) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    g_editor->Selected = PickEntity(x, y);
    g_editor->Dragging = false;
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeBeginDrag(JNIEnv*, jobject, jfloat x,
                                                                             jfloat y, jint mode) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    g_editor->Selected = PickEntity(x, y);
    g_editor->Dragging = g_editor->Selected >= 0;
    g_editor->DragMode = mode;
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeDrag(JNIEnv*, jobject, jfloat dx,
                                                                        jfloat dy) {
    if (!g_editor || !g_editor->Ready || !g_editor->Dragging) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || g_editor->Selected < 0 || g_editor->Selected >= static_cast<int>(scene->Entities.size())) return;
    hx::Entity& entity = scene->Entities[static_cast<size_t>(g_editor->Selected)];
    if (g_editor->DragMode == 1) {
        entity.Position.y -= dy * 0.02f;
    } else if (g_editor->DragMode == 2) {
        entity.RotationDegrees.y += dx * 0.4f;
    } else {
        const hx::Vec3 forward = scene->ViewCamera.Forward();
        hx::Vec3 flat = hx::Normalize(hx::Vec3{forward.x, 0, forward.z});
        if (hx::Length(flat) < 1e-4f) flat = {0, 0, -1};
        hx::Vec3 right = hx::Normalize(hx::Cross(flat, hx::Vec3{0, 1, 0}));
        if (hx::Length(right) < 1e-4f) right = {1, 0, 0};
        entity.Position += right * (dx * 0.015f) + flat * (-dy * 0.015f);
    }
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeOrbit(JNIEnv*, jobject, jfloat dx,
                                                                         jfloat dy) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene) return;
    if (!scene->ViewCamera.Free) scene->ViewCamera.SetFree(scene->ViewCamera.Position(), scene->ViewCamera.LookTarget());
    scene->ViewCamera.FreeLook(dx * 0.18f, -dy * 0.18f);
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeZoom(JNIEnv*, jobject, jfloat delta) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene) return;
    if (!scene->ViewCamera.Free) scene->ViewCamera.SetFree(scene->ViewCamera.Position(), scene->ViewCamera.LookTarget());
    scene->ViewCamera.FreeMove(scene->ViewCamera.Forward() * delta * 0.35f);
}

JNIEXPORT jint JNICALL Java_com_hxengine_editor_EditorSurface_nativeAddCube(JNIEnv*, jobject) {
    if (!g_editor || !g_editor->Ready) return -1;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene) return -1;
    const hx::Vec3 position = scene->ViewCamera.LookTarget();
    g_editor->Selected = scene->AddCube("方块", hx::Vec3{position.x, std::max(0.5f, position.y), position.z});
    SaveProject();
    return g_editor->Selected;
}

JNIEXPORT jint JNICALL Java_com_hxengine_editor_EditorSurface_nativeAddTerrain(JNIEnv*, jobject, jint resolution,
                                                                               jfloat width, jfloat depth,
                                                                               jfloat heightScale) {
    if (!g_editor || !g_editor->Ready) return -1;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene) return -1;
    hx::Entity terrain;
    terrain.Name = "地形";
    terrain.Color = {0.42f, 0.46f, 0.38f, 1.0f};
    terrain.Terrain.Enabled = true;
    terrain.Terrain.Resolution = std::clamp(static_cast<int>(resolution), 8, 256);
    terrain.Terrain.Width = std::clamp(width, 1.0f, 500.0f);
    terrain.Terrain.Depth = std::clamp(depth, 1.0f, 500.0f);
    terrain.Terrain.HeightScale = std::clamp(heightScale, 0.1f, 100.0f);
    const int row = terrain.Terrain.Resolution + 1;
    terrain.Terrain.Heights.assign(static_cast<size_t>(row) * row, 0.0f);
    terrain.Terrain.Revision = 1;
    scene->Entities.push_back(std::move(terrain));
    g_editor->Selected = static_cast<int>(scene->Entities.size()) - 1;
    SaveProject();
    return g_editor->Selected;
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSave(JNIEnv*, jobject) {
    if (!g_editor) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeResetCamera(JNIEnv*, jobject) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene) return;
    scene->ViewCamera.Free = false;
    scene->ViewCamera.Reset();
    scene->ViewCamera.Aspect = static_cast<float>(g_editor->Width) / std::max(1.0f, static_cast<float>(g_editor->Height));
}

JNIEXPORT jstring JNICALL Java_com_hxengine_editor_EditorSurface_nativeInfo(JNIEnv* env, jobject) {
    if (!g_editor) return env->NewStringUTF("{\"ready\":false}");
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    return env->NewStringUTF(SceneInfo().c_str());
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetSelected(JNIEnv*, jobject, jint index) {
    if (!g_editor) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    g_editor->Selected = index;
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetPosition(JNIEnv*, jobject, jint index,
                                                                                 jfloat x, jfloat y, jfloat z) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || index < 0 || index >= static_cast<int>(scene->Entities.size())) return;
    scene->Entities[static_cast<size_t>(index)].Position = {x, y, z};
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetScale(JNIEnv*, jobject, jint index,
                                                                              jfloat x, jfloat y, jfloat z) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || index < 0 || index >= static_cast<int>(scene->Entities.size())) return;
    scene->Entities[static_cast<size_t>(index)].Scale = {std::max(0.01f, x), std::max(0.01f, y), std::max(0.01f, z)};
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetTransform(JNIEnv*, jobject, jint index,
                                                                                  jfloat px, jfloat py, jfloat pz,
                                                                                  jfloat rx, jfloat ry, jfloat rz,
                                                                                  jfloat sx, jfloat sy, jfloat sz) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || index < 0 || index >= static_cast<int>(scene->Entities.size())) return;
    hx::Entity& entity = scene->Entities[static_cast<size_t>(index)];
    entity.Position = {px, py, pz};
    entity.RotationDegrees = {rx, ry, rz};
    entity.Scale = {std::max(0.01f, sx), std::max(0.01f, sy), std::max(0.01f, sz)};
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetName(JNIEnv* env, jobject, jint index,
                                                                            jstring name) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || index < 0 || index >= static_cast<int>(scene->Entities.size())) return;
    scene->Entities[static_cast<size_t>(index)].Name = FromJava(env, name);
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetColor(JNIEnv*, jobject, jint index,
                                                                              jfloat r, jfloat g, jfloat b, jfloat a) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || index < 0 || index >= static_cast<int>(scene->Entities.size())) return;
    scene->Entities[static_cast<size_t>(index)].Color = {r, g, b, a};
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetCollision(JNIEnv*, jobject, jint index,
                                                                                  jboolean enabled) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || index < 0 || index >= static_cast<int>(scene->Entities.size())) return;
    scene->Entities[static_cast<size_t>(index)].Collision = enabled;
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetPhysics(JNIEnv*, jobject, jint index,
                                                                                jboolean enabled) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || index < 0 || index >= static_cast<int>(scene->Entities.size())) return;
    scene->Entities[static_cast<size_t>(index)].Physics = enabled;
    SaveProject();
}

JNIEXPORT jint JNICALL Java_com_hxengine_editor_EditorSurface_nativeNewScene(JNIEnv* env, jobject, jstring name) {
    if (!g_editor || !g_editor->Ready) return -1;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    const int index = g_editor->Context.Scenes.AddScene(FromJava(env, name));
    g_editor->Context.Scenes.SwitchTo(index);
    g_editor->Selected = -1;
    SaveProject();
    return index;
}

JNIEXPORT jint JNICALL Java_com_hxengine_editor_EditorSurface_nativeDeleteScene(JNIEnv*, jobject, jint index) {
    if (!g_editor || !g_editor->Ready) return -1;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    if (g_editor->Context.Scenes.Scenes.size() <= 1) return -1;
    g_editor->Context.Scenes.RemoveScene(index);
    g_editor->Context.Scenes.SwitchTo(std::clamp(index, 0, static_cast<int>(g_editor->Context.Scenes.Scenes.size()) - 1));
    g_editor->Selected = -1;
    SaveProject();
    return g_editor->Context.Scenes.ActiveIndex;
}

JNIEXPORT jint JNICALL Java_com_hxengine_editor_EditorSurface_nativeSwitchScene(JNIEnv*, jobject, jint index) {
    if (!g_editor || !g_editor->Ready) return -1;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    if (!g_editor->Context.Scenes.SwitchTo(index)) return -1;
    g_editor->Selected = -1;
    return g_editor->Context.Scenes.ActiveIndex;
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetSceneSettings(
        JNIEnv*, jobject, jboolean is2D, jboolean gravity, jboolean cameraPhysics, jfloat orthoHeight) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene) return;
    scene->Set2DMode(is2D);
    scene->GravityEnabled = gravity;
    scene->CameraPhysics = cameraPhysics;
    scene->OrthoHeight = std::clamp(orthoHeight, 1.0f, 200.0f);
    SaveProject();
}

JNIEXPORT jstring JNICALL Java_com_hxengine_editor_EditorSurface_nativeLogTail(JNIEnv* env, jobject) {
    std::ostringstream stream;
    const std::vector<hx::LogLine> lines = hx::Log::Snapshot();
    const size_t start = lines.size() > 80 ? lines.size() - 80 : 0;
    for (size_t i = start; i < lines.size(); ++i) {
        stream << '[' << lines[i].time << "] [" << hx::Log::LevelName(lines[i].level) << "] "
               << lines[i].text << '\n';
    }
    return env->NewStringUTF(stream.str().c_str());
}

JNIEXPORT jint JNICALL Java_com_hxengine_editor_EditorSurface_nativeSculpt(JNIEnv*, jobject, jfloat x, jfloat y,
                                                                             jint mode, jfloat radius,
                                                                             jfloat strength) {
    if (!g_editor || !g_editor->Ready) return -1;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    const int index = SculptTerrain(x, y, mode, std::max(0.2f, radius), std::max(0.01f, strength));
    if (index >= 0) g_editor->Selected = index;
    return index;
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetTexture(JNIEnv* env, jobject, jint index,
                                                                                jstring path) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || index < 0 || index >= static_cast<int>(scene->Entities.size())) return;
    scene->Entities[static_cast<size_t>(index)].TextureAsset = FromJava(env, path);
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetModel(JNIEnv* env, jobject, jint index,
                                                                              jstring path) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || index < 0 || index >= static_cast<int>(scene->Entities.size())) return;
    scene->Entities[static_cast<size_t>(index)].ModelAsset = FromJava(env, path);
    SaveProject();
}

JNIEXPORT jint JNICALL Java_com_hxengine_editor_EditorSurface_nativeAddCutscene(JNIEnv* env, jobject,
                                                                                   jstring name) {
    if (!g_editor || !g_editor->Ready) return -1;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene) return -1;
    hx::Cutscene cutscene;
    cutscene.Name = FromJava(env, name);
    if (cutscene.Name.empty()) cutscene.Name = "过场";
    cutscene.Duration = 3.0f;
    hx::CutsceneKeyframe key;
    key.Time = 0.0f;
    key.Eye = scene->ViewCamera.Position();
    key.Target = scene->ViewCamera.LookTarget();
    key.FovYDegrees = scene->ViewCamera.FovYDegrees;
    cutscene.Keys.push_back(key);
    scene->Cutscenes.push_back(cutscene);
    SaveProject();
    return static_cast<int>(scene->Cutscenes.size()) - 1;
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeAddCutsceneKey(
        JNIEnv*, jobject, jint cutsceneIndex, jfloat time) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || cutsceneIndex < 0 || cutsceneIndex >= static_cast<int>(scene->Cutscenes.size())) return;
    hx::Cutscene& cutscene = scene->Cutscenes[static_cast<size_t>(cutsceneIndex)];
    hx::CutsceneKeyframe key;
    key.Time = std::max(0.0f, time);
    key.Eye = scene->ViewCamera.Position();
    key.Target = scene->ViewCamera.LookTarget();
    key.FovYDegrees = scene->ViewCamera.FovYDegrees;
    cutscene.Keys.push_back(key);
    std::sort(cutscene.Keys.begin(), cutscene.Keys.end(),
              [](const hx::CutsceneKeyframe& a, const hx::CutsceneKeyframe& b) { return a.Time < b.Time; });
    cutscene.Duration = std::max(cutscene.Duration, key.Time + 0.5f);
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeAssignCutscene(
        JNIEnv*, jobject, jint cutsceneIndex, jboolean playOnOpen) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || cutsceneIndex < 0 || cutsceneIndex >= static_cast<int>(scene->Cutscenes.size())) return;
    scene->OpenCutscene = scene->Cutscenes[static_cast<size_t>(cutsceneIndex)].Name;
    scene->PlayOpenCutscene = playOnOpen;
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetCutsceneVideo(
        JNIEnv* env, jobject, jint cutsceneIndex, jstring path) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || cutsceneIndex < 0 || cutsceneIndex >= static_cast<int>(scene->Cutscenes.size())) return;
    scene->Cutscenes[static_cast<size_t>(cutsceneIndex)].Video = FromJava(env, path);
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeDeleteCutscene(JNIEnv*, jobject,
                                                                                     jint cutsceneIndex) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || cutsceneIndex < 0 || cutsceneIndex >= static_cast<int>(scene->Cutscenes.size())) return;
    scene->Cutscenes.erase(scene->Cutscenes.begin() + cutsceneIndex);
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetSceneShader(
        JNIEnv* env, jobject, jstring spvPath, jstring sourcePath) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene) return;
    scene->CustomShaderSpv = FromJava(env, spvPath);
    scene->CustomShaderSource = FromJava(env, sourcePath);
    ++scene->CustomShaderRevision;
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeClearSceneShader(JNIEnv*, jobject) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene) return;
    scene->CustomShaderSpv.clear();
    scene->CustomShaderSource.clear();
    ++scene->CustomShaderRevision;
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetFrameAnimation(
        JNIEnv* env, jobject, jint index, jstring directory, jint count, jfloat fps) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || index < 0 || index >= static_cast<int>(scene->Entities.size())) return;
    hx::Entity& entity = scene->Entities[static_cast<size_t>(index)];
    entity.FrameDirectory = FromJava(env, directory);
    entity.FrameCount = std::max(1, static_cast<int>(count));
    entity.FrameFps = std::max(1.0f, fps);
    entity.FrameTime = 0.0f;
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetSceneName(JNIEnv* env, jobject,
                                                                                    jstring name) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene) return;
    scene->Name = FromJava(env, name);
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetEntityLayer(
        JNIEnv*, jobject, jint index, jint layer) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || index < 0 || index >= static_cast<int>(scene->Entities.size())) return;
    scene->Entities[static_cast<size_t>(index)].Layer = layer;
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetSceneAppearance(
        JNIEnv*, jobject, jfloat lx, jfloat ly, jfloat lz, jfloat ambient, jfloat gridAlpha) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene) return;
    scene->LightDirection = hx::Normalize(hx::Vec3{lx, ly, lz});
    scene->Ambient = std::clamp(ambient, 0.0f, 1.0f);
    scene->GridAlpha = std::clamp(gridAlpha, 0.0f, 1.0f);
    SaveProject();
}

JNIEXPORT jint JNICALL Java_com_hxengine_editor_EditorSurface_nativeImportModel(JNIEnv* env, jobject,
                                                                                  jstring sourcePath) {    HX_LOG_INFO("Android 模型导入请求：%s", FromJava(env, sourcePath).c_str());
    if (!g_editor || !g_editor->Ready) {
        HX_LOG_ERROR("Android 模型导入：编辑器未就绪");
        return -1;
    }
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || !g_editor->Context.CurrentProject.IsLoaded()) {
        HX_LOG_ERROR("Android 模型导入：场景或项目未加载");
        return -1;
    }
    const std::string source = FromJava(env, sourcePath);
    std::string stem = source;
    const size_t slash = stem.find_last_of("/\\");
    if (slash != std::string::npos) stem = stem.substr(slash + 1);
    const size_t dot = stem.find_last_of('.');
    if (dot != std::string::npos) stem = stem.substr(0, dot);
    if (stem.empty()) stem = "model";
    const std::string destination =
            g_editor->Context.CurrentProject.Resolve("Assets/Models/" + stem + ".hxskel");
    hx::ModelImportOptions options;
    options.Unit = hx::ModelUnit::Meter;
    options.ApplyScale = true;
    options.Scale = 1.0f;
    options.MergeMeshes = true;
    std::string error;
    if (!hx::BakeAssimpModel(source, destination, 24.0f, options, error)) {
        HX_LOG_ERROR("Android 模型导入失败：%s", error.c_str());
        return -1;
    }
    if (g_editor->Selected < 0) {
        g_editor->Selected = scene->AddCube("模型");
    }
    if (g_editor->Selected >= 0 && g_editor->Selected < static_cast<int>(scene->Entities.size())) {
        scene->Entities[static_cast<size_t>(g_editor->Selected)].ModelAsset =
                g_editor->Context.CurrentProject.Relative(destination);
        const std::string texture = ExtractAssimpTexture(source, stem);
        if (!texture.empty()) {
            scene->Entities[static_cast<size_t>(g_editor->Selected)].TextureAsset = texture;
        }
        SaveProject();
    }
    HX_LOG_INFO("Android 模型已导入：%s", destination.c_str());
    return g_editor->Selected;
}

JNIEXPORT jint JNICALL Java_com_hxengine_editor_EditorSurface_nativeAddAnimation(JNIEnv* env, jobject,
                                                                                   jstring name) {
    if (!g_editor || !g_editor->Ready) return -1;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene) return -1;
    hx::AnimationClip clip;
    clip.Name = FromJava(env, name);
    if (clip.Name.empty()) clip.Name = "动画";
    for (int target = 0; target < 3; ++target) {
        hx::AnimationTrack track;
        track.Target = static_cast<hx::AnimationTarget>(target);
        hx::AnimationKey key;
        key.Time = 0.0f;
        if (g_editor->Selected >= 0 &&
            g_editor->Selected < static_cast<int>(scene->Entities.size())) {
            const hx::Entity& entity = scene->Entities[static_cast<size_t>(g_editor->Selected)];
            key.Value = target == 0 ? entity.Position : (target == 1 ? entity.RotationDegrees : entity.Scale);
        }
        track.Keys.push_back(key);
        clip.Tracks.push_back(track);
    }
    scene->Animations.push_back(clip);
    SaveProject();
    return static_cast<int>(scene->Animations.size()) - 1;
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeAddAnimationKey(
        JNIEnv*, jobject, jint animationIndex, jint target, jfloat time) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || animationIndex < 0 || animationIndex >= static_cast<int>(scene->Animations.size())) return;
    if (g_editor->Selected < 0 || g_editor->Selected >= static_cast<int>(scene->Entities.size())) return;
    hx::AnimationClip& clip = scene->Animations[static_cast<size_t>(animationIndex)];
    hx::AnimationTarget animationTarget = static_cast<hx::AnimationTarget>(std::clamp(static_cast<int>(target), 0, 2));
    hx::AnimationTrack* track = nullptr;
    for (hx::AnimationTrack& candidate : clip.Tracks) {
        if (candidate.Target == animationTarget) {
            track = &candidate;
            break;
        }
    }
    if (!track) {
        clip.Tracks.push_back({animationTarget, {}});
        track = &clip.Tracks.back();
    }
    const hx::Entity& entity = scene->Entities[static_cast<size_t>(g_editor->Selected)];
    hx::AnimationKey key;
    key.Time = std::max(0.0f, time);
    key.Value = animationTarget == hx::AnimationTarget::Position
                    ? entity.Position
                    : (animationTarget == hx::AnimationTarget::Rotation ? entity.RotationDegrees : entity.Scale);
    track->Keys.push_back(key);
    std::sort(track->Keys.begin(), track->Keys.end(),
              [](const hx::AnimationKey& a, const hx::AnimationKey& b) { return a.Time < b.Time; });
    clip.Duration = std::max(clip.Duration, key.Time + 0.5f);
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeAssignAnimation(JNIEnv*, jobject,
                                                                                     jint animationIndex) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || animationIndex < 0 || animationIndex >= static_cast<int>(scene->Animations.size())) return;
    if (g_editor->Selected < 0 || g_editor->Selected >= static_cast<int>(scene->Entities.size())) return;
    scene->Entities[static_cast<size_t>(g_editor->Selected)].AnimationClip =
            scene->Animations[static_cast<size_t>(animationIndex)].Name;
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeDeleteAnimation(JNIEnv*, jobject,
                                                                                     jint animationIndex) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || animationIndex < 0 || animationIndex >= static_cast<int>(scene->Animations.size())) return;
    scene->Animations.erase(scene->Animations.begin() + animationIndex);
    SaveProject();
}

} // extern "C"
