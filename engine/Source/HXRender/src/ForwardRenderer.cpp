#include "HXRender/ForwardRenderer.h"

#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"
#include "HXRHI/Buffer.h"
#include "HXRHI/Shader.h"
#include "HXRHI/VulkanContext.h"
#include "HXRender/Image.h"
#include "HXRender/Model.h"
#include "HXRender/SpineInstance.h"

#include "HXShaders.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace hx {
namespace {

struct FrameUniforms {
    Mat4 ViewProjection;
    Vec4 LightDirection;
    Vec4 CameraPosition;
};

struct PushConstants {
    Mat4 Model;
    Vec4 Color;
};

static_assert(sizeof(FrameUniforms) == 96, "FrameUniforms must match the GLSL std140 layout");
static_assert(sizeof(PushConstants) == 80, "PushConstants must match the GLSL push constant layout");

} // namespace

bool ForwardRenderer::Init(VulkanContext& context, VkRenderPass sceneRenderPass, VkFormat colorFormat,
                           VkFormat depthFormat, uint32_t framesInFlight) {
    (void)colorFormat;
    (void)depthFormat;
    m_context = &context;
    m_renderPass = sceneRenderPass;
    framesInFlight = framesInFlight < 1 ? 1 : (framesInFlight > 3 ? 3 : framesInFlight);

    if (!CreateTextureResources(context)) return false;
    if (!CreateDescriptorResources(context, framesInFlight)) return false;

    m_meshPipeline = BuildPipeline(context, shaders::kMeshVert, shaders::kMeshVertSize, shaders::kMeshFrag,
                                   shaders::kMeshFragSize, false);
    if (!m_meshPipeline) return false;

    m_gridPipeline = BuildPipeline(context, shaders::kGridVert, shaders::kGridVertSize, shaders::kGridFrag,
                                   shaders::kGridFragSize, true);
    if (!m_gridPipeline) return false;

    if (!m_cube.CreateCube(context)) return false;
    if (!m_grid.CreateGrid(context, 10, 1.0f)) return false;
    if (!m_spineRenderer.Init(context, sceneRenderPass)) {
        HX_LOG_WARN("Spine 渲染器初始化失败，Spine 实体将回退为预览图");
    }

    const Vertex quadVertices[] = {
        {{-0.5f, -0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}},
        {{0.5f, -0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f}},
        {{0.5f, 0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}},
        {{-0.5f, 0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
    };
    const uint32_t quadIndices[] = {0, 1, 2, 2, 3, 0};
    if (!m_quad.CreateFromVertices(context, std::vector<Vertex>(quadVertices, quadVertices + 4),
                                   std::vector<uint32_t>(quadIndices, quadIndices + 6))) {
        return false;
    }

    HX_LOG_INFO("前向渲染器已就绪：网格/纹理/OBJ + 网格线管线，%u 帧并行", framesInFlight);
    return true;
}

bool ForwardRenderer::CreateDescriptorResources(VulkanContext& context, uint32_t framesInFlight) {
    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.bindingCount = 1;
    layoutInfo.pBindings = &binding;
    HX_VK_CHECK(vkCreateDescriptorSetLayout(context.Device, &layoutInfo, nullptr, &m_setLayout));

    VkDescriptorSetLayout setLayouts[] = {m_setLayout, m_textureSetLayout};
    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    pushRange.offset = 0;
    pushRange.size = sizeof(PushConstants);

    VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
    pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipelineLayoutInfo.setLayoutCount = 2;
    pipelineLayoutInfo.pSetLayouts = setLayouts;
    pipelineLayoutInfo.pushConstantRangeCount = 1;
    pipelineLayoutInfo.pPushConstantRanges = &pushRange;
    HX_VK_CHECK(vkCreatePipelineLayout(context.Device, &pipelineLayoutInfo, nullptr, &m_pipelineLayout));

    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    poolSize.descriptorCount = framesInFlight;

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.maxSets = framesInFlight;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;
    HX_VK_CHECK(vkCreateDescriptorPool(context.Device, &poolInfo, nullptr, &m_descriptorPool));

    std::vector<VkDescriptorSetLayout> layouts(framesInFlight, m_setLayout);
    VkDescriptorSetAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.descriptorPool = m_descriptorPool;
    allocInfo.descriptorSetCount = framesInFlight;
    allocInfo.pSetLayouts = layouts.data();
    m_descriptorSets.resize(framesInFlight);
    HX_VK_CHECK(vkAllocateDescriptorSets(context.Device, &allocInfo, m_descriptorSets.data()));

    for (uint32_t i = 0; i < framesInFlight; ++i) {
        if (!m_frameBuffers[i].Create(context, sizeof(FrameUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                          VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) {
            return false;
        }
        VkDescriptorBufferInfo bufferInfo{};
        bufferInfo.buffer = m_frameBuffers[i].Handle();
        bufferInfo.offset = 0;
        bufferInfo.range = sizeof(FrameUniforms);

        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = m_descriptorSets[i];
        write.dstBinding = 0;
        write.dstArrayElement = 0;
        write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        write.descriptorCount = 1;
        write.pBufferInfo = &bufferInfo;
        vkUpdateDescriptorSets(context.Device, 1, &write, 0, nullptr);
    }
    return true;
}

bool ForwardRenderer::CreateTextureResources(VulkanContext& context) {
    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.bindingCount = 1;
    layoutInfo.pBindings = &binding;
    HX_VK_CHECK(vkCreateDescriptorSetLayout(context.Device, &layoutInfo, nullptr, &m_textureSetLayout));

    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSize.descriptorCount = 512;

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    poolInfo.maxSets = 512;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;
    HX_VK_CHECK(vkCreateDescriptorPool(context.Device, &poolInfo, nullptr, &m_texturePool));

    TexturePixels white;
    white.Width = 1;
    white.Height = 1;
    white.RGBA = {255, 255, 255, 255};
    if (!m_whiteTexture.Create(context, white)) return false;

    VkDescriptorSetAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.descriptorPool = m_texturePool;
    allocInfo.descriptorSetCount = 1;
    allocInfo.pSetLayouts = &m_textureSetLayout;
    if (vkAllocateDescriptorSets(context.Device, &allocInfo, &m_whiteTextureSet) != VK_SUCCESS) return false;

    VkDescriptorImageInfo imageInfo{};
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    imageInfo.imageView = m_whiteTexture.View();
    imageInfo.sampler = m_whiteTexture.Sampler();

    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = m_whiteTextureSet;
    write.dstBinding = 0;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.descriptorCount = 1;
    write.pImageInfo = &imageInfo;
    vkUpdateDescriptorSets(context.Device, 1, &write, 0, nullptr);
    return true;
}

Texture2D* ForwardRenderer::GetTexture(const std::string& assetPath) {
    if (assetPath.empty() || !m_context) return &m_whiteTexture;
    const auto found = m_textures.find(assetPath);
    if (found != m_textures.end()) return found->second.get();

    const std::string path = FileSystem::Join(m_assetRoot, assetPath);
    TexturePixels pixels;
    if (!LoadBmpFile(path, pixels)) {
        HX_LOG_WARN("纹理加载失败：%s", path.c_str());
        return &m_whiteTexture;
    }
    auto texture = std::make_unique<Texture2D>();
    if (!texture->Create(*m_context, pixels)) {
        HX_LOG_WARN("纹理上传失败：%s", path.c_str());
        return &m_whiteTexture;
    }
    Texture2D* raw = texture.get();
    m_textures.emplace(assetPath, std::move(texture));
    return raw;
}

VkDescriptorSet ForwardRenderer::GetTextureSet(Texture2D* texture) {
    if (!texture || !m_context) return m_whiteTextureSet;
    if (texture == &m_whiteTexture) return m_whiteTextureSet;
    const auto found = m_textureSets.find(texture);
    if (found != m_textureSets.end()) return found->second;

    VkDescriptorSet set = VK_NULL_HANDLE;
    VkDescriptorSetAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.descriptorPool = m_texturePool;
    allocInfo.descriptorSetCount = 1;
    allocInfo.pSetLayouts = &m_textureSetLayout;
    if (vkAllocateDescriptorSets(m_context->Device, &allocInfo, &set) != VK_SUCCESS) return m_whiteTextureSet;

    VkDescriptorImageInfo imageInfo{};
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    imageInfo.imageView = texture->View();
    imageInfo.sampler = texture->Sampler();
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set;
    write.dstBinding = 0;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.descriptorCount = 1;
    write.pImageInfo = &imageInfo;
    vkUpdateDescriptorSets(m_context->Device, 1, &write, 0, nullptr);
    m_textureSets.emplace(texture, set);
    return set;
}

Mesh* ForwardRenderer::GetMesh(const std::string& assetPath) {    if (assetPath.empty()) return nullptr;
    const auto found = m_meshes.find(assetPath);
    if (found != m_meshes.end()) return found->second.get();

    ModelData model;
    std::string error;
    if (!LoadObj(FileSystem::Join(m_assetRoot, assetPath), model, error)) {
        HX_LOG_WARN("模型加载失败：%s (%s)", assetPath.c_str(), error.c_str());
        return nullptr;
    }

    std::vector<Vertex> vertices;
    vertices.reserve(model.Vertices.size());
    for (const ModelVertex& source : model.Vertices) {
        Vertex vertex;
        vertex.Position = source.Position;
        vertex.Normal = source.Normal;
        vertex.UV = source.UV;
        vertices.push_back(vertex);
    }
    auto mesh = std::make_unique<Mesh>();
    if (!mesh->CreateFromVertices(*m_context, vertices, model.Indices)) return nullptr;
    Mesh* raw = mesh.get();
    m_meshes.emplace(assetPath, std::move(mesh));
    return raw;
}

ForwardRenderer::SkeletalRuntime* ForwardRenderer::GetSkeletal(const std::string& assetPath) {
    if (assetPath.empty() || !m_context) return nullptr;
    const auto found = m_skeletals.find(assetPath);
    if (found != m_skeletals.end()) return found->second.get();

    SkeletalData data;
    if (!LoadSkeletal(FileSystem::Join(m_assetRoot, assetPath), data)) {
        HX_LOG_WARN("骨骼动画加载失败：%s", assetPath.c_str());
        return nullptr;
    }
    auto runtime = std::make_unique<SkeletalRuntime>();
    runtime->Data = std::move(data);
    runtime->GpuMesh = std::make_unique<Mesh>();
    if (!runtime->GpuMesh->CreateFromVertices(*m_context, runtime->Data.Frames.front(), runtime->Data.Indices)) {
        return nullptr;
    }
    runtime->CurrentFrame = 0;
    SkeletalRuntime* raw = runtime.get();
    m_skeletals.emplace(assetPath, std::move(runtime));
    return raw;
}

bool ForwardRenderer::BuildTerrainMesh(VulkanContext& context, const Entity& entity, TerrainRuntime& runtime) {
    const TerrainData& terrain = entity.Terrain;
    if (!std::isfinite(terrain.Width) || !std::isfinite(terrain.Depth) ||
        !std::isfinite(terrain.HeightScale) || terrain.Width < 0.01f || terrain.Depth < 0.01f ||
        terrain.HeightScale < 0.01f) {
        return false;
    }
    const int cells = std::clamp(terrain.Resolution, 2, 256);
    const int row = cells + 1;
    if (terrain.Heights.size() != static_cast<size_t>(row) * row) return false;
    const float cellWidth = terrain.Width / static_cast<float>(cells);
    const float cellDepth = terrain.Depth / static_cast<float>(cells);

    std::vector<Vertex> vertices;
    vertices.reserve(static_cast<size_t>(row) * row);
    for (int z = 0; z < row; ++z) {
        for (int x = 0; x < row; ++x) {
            const int ix = std::clamp(x, 0, cells);
            const int iz = std::clamp(z, 0, cells);
            const float height = terrain.Heights[static_cast<size_t>(iz) * row + ix] * terrain.HeightScale;
            const float left = terrain.Heights[static_cast<size_t>(iz) * row + std::max(0, ix - 1)];
            const float right = terrain.Heights[static_cast<size_t>(iz) * row + std::min(cells, ix + 1)];
            const float back = terrain.Heights[static_cast<size_t>(std::max(0, iz - 1)) * row + ix];
            const float front = terrain.Heights[static_cast<size_t>(std::min(cells, iz + 1)) * row + ix];
            const float dx = (right - left) * terrain.HeightScale / (2.0f * cellWidth);
            const float dz = (front - back) * terrain.HeightScale / (2.0f * cellDepth);
            Vertex vertex;
            vertex.Position = Vec3{-terrain.Width * 0.5f + static_cast<float>(x) * cellWidth, height,
                                   -terrain.Depth * 0.5f + static_cast<float>(z) * cellDepth};
            vertex.Normal = Normalize(Vec3{-dx, 1.0f, -dz});
            vertex.UV = Vec2{static_cast<float>(x) / cells, static_cast<float>(z) / cells};
            vertices.push_back(vertex);
        }
    }

    std::vector<uint32_t> indices;
    indices.reserve(static_cast<size_t>(cells) * cells * 6);
    for (int z = 0; z < cells; ++z) {
        for (int x = 0; x < cells; ++x) {
            const uint32_t i0 = static_cast<uint32_t>(z * row + x);
            const uint32_t i1 = i0 + 1;
            const uint32_t i2 = i0 + static_cast<uint32_t>(row);
            const uint32_t i3 = i2 + 1;
            indices.push_back(i0);
            indices.push_back(i2);
            indices.push_back(i1);
            indices.push_back(i1);
            indices.push_back(i2);
            indices.push_back(i3);
        }
    }
    if (!runtime.GpuMesh.CreateFromVertices(context, vertices, indices)) return false;
    runtime.Revision = terrain.Revision;
    HX_LOG_INFO("地形网格已更新：%d x %d 单元，%u 顶点", cells, cells, static_cast<unsigned>(vertices.size()));
    return true;
}

VkPipeline ForwardRenderer::GetCustomPipeline(const Scene& scene) {
    if (scene.CustomShaderSpv.empty() || !m_context) return m_meshPipeline;
    const std::string key = scene.CustomShaderSpv + "#" + std::to_string(scene.CustomShaderRevision);
    if (const auto found = m_customPipelines.find(key); found != m_customPipelines.end()) return found->second;
    if (m_failedCustomShaders.count(key)) return m_meshPipeline;

    const std::string path = FileSystem::Join(m_assetRoot, scene.CustomShaderSpv);
    const std::vector<uint8_t> data = FileSystem::ReadBinary(path);
    if (data.size() < 4 || data.size() % 4 != 0) {
        HX_LOG_WARN("自定义片元着色器无效：%s", path.c_str());
        m_failedCustomShaders.insert(key);
        return m_meshPipeline;
    }
    std::vector<uint32_t> words(data.size() / 4);
    std::memcpy(words.data(), data.data(), data.size());
    VkPipeline pipeline = BuildPipeline(*m_context, shaders::kMeshVert, shaders::kMeshVertSize, words.data(),
                                        static_cast<uint32_t>(words.size()), false);
    if (pipeline == VK_NULL_HANDLE) {
        HX_LOG_WARN("自定义片元着色器管线创建失败：%s", path.c_str());
        m_failedCustomShaders.insert(key);
        return m_meshPipeline;
    }
    HX_LOG_INFO("已应用场景自定义 GLSL 片元着色器：%s", path.c_str());
    m_customPipelines[key] = pipeline;
    return pipeline;
}

void ForwardRenderer::DestroyCustomPipelines() {
    if (!m_context) return;
    for (auto& entry : m_customPipelines) {
        if (entry.second) vkDestroyPipeline(m_context->Device, entry.second, nullptr);
    }
    m_customPipelines.clear();
    m_failedCustomShaders.clear();
}

void ForwardRenderer::DestroyAssetCaches() {
    if (!m_context) return;
    m_terrains.clear();
    DestroyCustomPipelines();
    m_spineInstances.clear();
    m_skeletals.clear();
    m_meshes.clear();
    m_textures.clear();
    m_textureSets.clear();
    m_whiteTexture.Destroy(*m_context);
}

void ForwardRenderer::ClearAssetCaches() {
    if (!m_context) return;
    m_context->WaitIdle();
    DestroyAssetCaches();
    // Recreate the white fallback so the next frame can always bind set 1.
    TexturePixels white;
    white.Width = 1;
    white.Height = 1;
    white.RGBA = {255, 255, 255, 255};
    if (!m_whiteTexture.Create(*m_context, white)) return;
    VkDescriptorImageInfo imageInfo{};
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    imageInfo.imageView = m_whiteTexture.View();
    imageInfo.sampler = m_whiteTexture.Sampler();
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = m_whiteTextureSet;
    write.dstBinding = 0;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.descriptorCount = 1;
    write.pImageInfo = &imageInfo;
    vkUpdateDescriptorSets(m_context->Device, 1, &write, 0, nullptr);
}

VkPipeline ForwardRenderer::BuildPipeline(VulkanContext& context, const uint32_t* vertexSpirv, uint32_t vertexWords,
                                          const uint32_t* fragmentSpirv, uint32_t fragmentWords, bool gridPipeline) {
    VkShaderModule vertexModule = CreateShaderModule(context.Device, vertexSpirv, vertexWords);
    VkShaderModule fragmentModule = CreateShaderModule(context.Device, fragmentSpirv, fragmentWords);
    if (!vertexModule || !fragmentModule) {
        if (vertexModule) vkDestroyShaderModule(context.Device, vertexModule, nullptr);
        if (fragmentModule) vkDestroyShaderModule(context.Device, fragmentModule, nullptr);
        return VK_NULL_HANDLE;
    }

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexModule;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragmentModule;
    stages[1].pName = "main";

    VkVertexInputBindingDescription vertexBinding{};
    vertexBinding.binding = 0;
    vertexBinding.stride = sizeof(Vertex);
    vertexBinding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    VkVertexInputAttributeDescription attributes[3]{};
    attributes[0].location = 0;
    attributes[0].binding = 0;
    attributes[0].format = VK_FORMAT_R32G32B32_SFLOAT;
    attributes[0].offset = offsetof(Vertex, Position);
    attributes[1].location = 1;
    attributes[1].binding = 0;
    attributes[1].format = VK_FORMAT_R32G32B32_SFLOAT;
    attributes[1].offset = offsetof(Vertex, Normal);
    attributes[2].location = 2;
    attributes[2].binding = 0;
    attributes[2].format = VK_FORMAT_R32G32_SFLOAT;
    attributes[2].offset = offsetof(Vertex, UV);

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &vertexBinding;
    vertexInput.vertexAttributeDescriptionCount = gridPipeline ? 1u : 3u;
    vertexInput.pVertexAttributeDescriptions = attributes;

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = gridPipeline ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    inputAssembly.primitiveRestartEnable = VK_FALSE;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterizer{};
    rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterizer.depthClampEnable = VK_FALSE;
    rasterizer.rasterizerDiscardEnable = VK_FALSE;
    rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
    rasterizer.cullMode = gridPipeline ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT;
    rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterizer.depthBiasEnable = VK_FALSE;
    rasterizer.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    multisampling.sampleShadingEnable = VK_FALSE;

    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_TRUE;
    depthStencil.depthWriteEnable = VK_TRUE;
    depthStencil.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    depthStencil.depthBoundsTestEnable = VK_FALSE;
    depthStencil.stencilTestEnable = VK_FALSE;

    VkPipelineColorBlendAttachmentState blendAttachment{};
    blendAttachment.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    blendAttachment.blendEnable = gridPipeline ? VK_TRUE : VK_FALSE;
    blendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
    blendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;

    VkPipelineColorBlendStateCreateInfo colorBlend{};
    colorBlend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlend.logicOpEnable = VK_FALSE;
    colorBlend.attachmentCount = 1;
    colorBlend.pAttachments = &blendAttachment;

    const VkDynamicState dynamicStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = 2;
    dynamicState.pDynamicStates = dynamicStates;

    VkGraphicsPipelineCreateInfo pipelineInfo{};
    pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipelineInfo.stageCount = 2;
    pipelineInfo.pStages = stages;
    pipelineInfo.pVertexInputState = &vertexInput;
    pipelineInfo.pInputAssemblyState = &inputAssembly;
    pipelineInfo.pViewportState = &viewportState;
    pipelineInfo.pRasterizationState = &rasterizer;
    pipelineInfo.pMultisampleState = &multisampling;
    pipelineInfo.pDepthStencilState = &depthStencil;
    pipelineInfo.pColorBlendState = &colorBlend;
    pipelineInfo.pDynamicState = &dynamicState;
    pipelineInfo.layout = m_pipelineLayout;
    pipelineInfo.renderPass = m_renderPass;
    pipelineInfo.subpass = 0;

    VkPipeline pipeline = VK_NULL_HANDLE;
    const VkResult result = vkCreateGraphicsPipelines(context.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pipeline);
    vkDestroyShaderModule(context.Device, vertexModule, nullptr);
    vkDestroyShaderModule(context.Device, fragmentModule, nullptr);
    if (result != VK_SUCCESS) {
        HX_LOG_ERROR("创建图形管线失败：%s", VkResultName(result));
        return VK_NULL_HANDLE;
    }
    return pipeline;
}

void ForwardRenderer::UpdateFrame(VulkanContext& context, uint32_t frameIndex, const Camera& camera,
                                  const Scene& scene) {
    if (frameIndex >= m_frameBuffers.size()) return;

    FrameUniforms uniforms{};
    uniforms.ViewProjection = camera.ViewProjection();
    uniforms.LightDirection = Vec4(Normalize(scene.LightDirection), 0.0f);
    uniforms.CameraPosition = Vec4(camera.Position(), 1.0f);

    void* data = m_frameBuffers[frameIndex].Map(context);
    std::memcpy(data, &uniforms, sizeof(uniforms));
    m_frameBuffers[frameIndex].Unmap(context);
}

void ForwardRenderer::RenderScene(VkCommandBuffer commandBuffer, const Scene& scene, VkExtent2D viewport,
                                  uint32_t frameIndex) {
    if (!m_meshPipeline || frameIndex >= m_descriptorSets.size() || viewport.width == 0 || viewport.height == 0) {
        return;
    }

    VkViewport vkViewport{};
    vkViewport.width = static_cast<float>(viewport.width);
    vkViewport.height = static_cast<float>(viewport.height);
    vkViewport.maxDepth = 1.0f;
    vkCmdSetViewport(commandBuffer, 0, 1, &vkViewport);

    VkRect2D scissor{};
    scissor.extent = viewport;
    vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

    VkDescriptorSet frameSet = m_descriptorSets[frameIndex];
    vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelineLayout, 0, 1, &frameSet, 0,
                            nullptr);
    vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelineLayout, 1, 1,
                            &m_whiteTextureSet, 0, nullptr);

    m_lastDrawCalls = 0;
    const VkDeviceSize offset = 0;
    vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, GetCustomPipeline(scene));

    std::vector<const Entity*> drawOrder;
    drawOrder.reserve(scene.Entities.size());
    for (const Entity& entity : scene.Entities) drawOrder.push_back(&entity);
    if (scene.Is2D) {
        std::stable_sort(drawOrder.begin(), drawOrder.end(), [](const Entity* a, const Entity* b) {
            return a->Layer < b->Layer;
        });
    }
    for (const Entity* entityPtr : drawOrder) {
        const Entity& entity = *entityPtr;
        if (entity.Terrain.Enabled) {
            auto& runtimePtr = m_terrains[&entity];
            if (!runtimePtr) runtimePtr = std::make_unique<TerrainRuntime>();
            TerrainRuntime& runtime = *runtimePtr;
            if (runtime.Revision != entity.Terrain.Revision) {
                // Terrain geometry is rebuilt while dragging in the editor.
                // The previous vertex/index buffers may still be referenced by
                // an in-flight frame, so finish them before recreating.
                vkDeviceWaitIdle(m_context->Device);
                if (!BuildTerrainMesh(*m_context, entity, runtime)) {
                    continue;
                }
            }
            if (runtime.GpuMesh.IsIndexed()) {
                VkBuffer vertexBuffer = runtime.GpuMesh.VertexBuffer();
                vkCmdBindVertexBuffers(commandBuffer, 0, 1, &vertexBuffer, &offset);
                vkCmdBindIndexBuffer(commandBuffer, runtime.GpuMesh.IndexBuffer(), 0, VK_INDEX_TYPE_UINT32);
                Texture2D* texture = GetTexture(entity.TextureAsset);
                VkDescriptorSet textureSet = GetTextureSet(texture);
                vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelineLayout, 1, 1,
                                        &textureSet, 0, nullptr);
                PushConstants push{entity.ModelMatrix(), entity.Color};
                vkCmdPushConstants(commandBuffer, m_pipelineLayout,
                                   VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push),
                                   &push);
                vkCmdDrawIndexed(commandBuffer, runtime.GpuMesh.IndexCount(), 1, 0, 0, 0);
                ++m_lastDrawCalls;
            }
            continue;
        }
        if (scene.Is2D && !entity.SpineAsset.empty()) {
            std::string folder = entity.SpineAsset;
            std::string atlasPath = entity.SpineAtlas;
            std::string skeletonPath = entity.SpineSkeleton;
            const auto resolve = [&](std::string& path) {
                if (!path.empty() && !m_assetRoot.empty() && !(path.size() > 2 && path[1] == ':')) {
                    path = FileSystem::Join(m_assetRoot, path);
                }
            };
            resolve(folder);
            resolve(atlasPath);
            resolve(skeletonPath);
            const std::string cacheKey = folder + "|" + atlasPath + "|" + skeletonPath;
            auto found = m_spineInstances.find(cacheKey);
            if (found == m_spineInstances.end()) {
                auto instance = std::make_unique<SpineInstance>();
                if (instance->Load(*m_context, folder, atlasPath, skeletonPath)) {
                    found = m_spineInstances.emplace(cacheKey, std::move(instance)).first;
                } else {
                    HX_LOG_WARN("Spine 实体 %s 加载失败：%s；使用预览图", entity.Name.c_str(),
                                instance->LastError().c_str());
                    found = m_spineInstances.emplace(cacheKey, nullptr).first;
                }
            }
            if (found->second && found->second->IsLoaded()) {
                std::vector<SpineDrawBatch> batches;
                found->second->BuildBatches(scene, entity, viewport.width, viewport.height, batches);
                if (!batches.empty()) {
                    m_spineRenderer.Render(commandBuffer, viewport.width, viewport.height, batches, frameIndex);
                    ++m_lastDrawCalls;
                    continue;
                }
            }
        }
        Mesh* mesh = nullptr;
        if (entity.ModelAsset.size() > 7 && entity.ModelAsset.substr(entity.ModelAsset.size() - 7) == ".hxskel") {
            SkeletalRuntime* skeletal = GetSkeletal(entity.ModelAsset);
            if (skeletal && !skeletal->Data.Frames.empty()) {
                const int frameCount = static_cast<int>(skeletal->Data.Frames.size());
                const float time = std::max(0.0f, entity.SkeletalTime);
                int frame = static_cast<int>(time * skeletal->Data.Fps);
                frame = ((frame % frameCount) + frameCount) % frameCount;
                if (frame != skeletal->CurrentFrame) {
                    skeletal->GpuMesh->UpdateVertices(*m_context, skeletal->Data.Frames[frame]);
                    skeletal->CurrentFrame = frame;
                }
                mesh = skeletal->GpuMesh.get();
            }
        } else if (!entity.ModelAsset.empty()) {
            mesh = GetMesh(entity.ModelAsset);
        } else if (!entity.TextureAsset.empty()) {
            mesh = &m_quad;
        } else {
            mesh = &m_cube;
        }
        if (!mesh) mesh = &m_cube;

        VkBuffer vertexBuffer = mesh->VertexBuffer();
        vkCmdBindVertexBuffers(commandBuffer, 0, 1, &vertexBuffer, &offset);
        if (mesh->IsIndexed()) {
            vkCmdBindIndexBuffer(commandBuffer, mesh->IndexBuffer(), 0, VK_INDEX_TYPE_UINT32);
        }

        std::string texturePath = entity.TextureAsset;
        if (entity.FrameCount > 0 && !entity.FrameDirectory.empty()) {
            int frame = static_cast<int>(entity.FrameTime * std::max(1.0f, entity.FrameFps));
            frame = ((frame % entity.FrameCount) + entity.FrameCount) % entity.FrameCount + 1;
            char frameName[32]{};
            std::snprintf(frameName, sizeof(frameName), "/frame_%05d.bmp", frame);
            texturePath = entity.FrameDirectory + frameName;
        }
        Texture2D* texture = GetTexture(texturePath);
        VkDescriptorSet textureSet = GetTextureSet(texture);
        vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelineLayout, 1, 1, &textureSet, 0,
                                nullptr);

        Mat4 model = entity.ModelMatrix();
        if (scene.Is2D) model = Mat4::Translation(Vec3{0.0f, 0.0f, static_cast<float>(entity.Layer) * 0.01f}) * model;
        PushConstants push{model, entity.Color};
        vkCmdPushConstants(commandBuffer, m_pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                           0, sizeof(push), &push);
        if (mesh->IsIndexed()) {
            vkCmdDrawIndexed(commandBuffer, mesh->IndexCount(), 1, 0, 0, 0);
        } else {
            vkCmdDraw(commandBuffer, mesh->VertexCount(), 1, 0, 0);
        }
        ++m_lastDrawCalls;
    }

    if (scene.Is2D) return;
    vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_gridPipeline);
    VkBuffer gridVertices = m_grid.VertexBuffer();
    vkCmdBindVertexBuffers(commandBuffer, 0, 1, &gridVertices, &offset);
    PushConstants gridPush{Mat4::Translation(Vec3{0.0f, scene.GridHeight, 0.0f}),
                           Vec4{0.55f, 0.62f, 0.72f, scene.GridAlpha}};
    vkCmdPushConstants(commandBuffer, m_pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                       sizeof(gridPush), &gridPush);
    vkCmdDraw(commandBuffer, m_grid.VertexCount(), 1, 0, 0);
    ++m_lastDrawCalls;
}

void ForwardRenderer::Shutdown() {
    if (!m_context) return;
    VulkanContext& context = *m_context;
    context.WaitIdle();
    DestroyAssetCaches();
    m_spineRenderer.Shutdown();
    m_cube.Destroy(context);
    m_quad.Destroy(context);
    m_grid.Destroy(context);
    for (Buffer& buffer : m_frameBuffers) buffer.Destroy(context);
    m_descriptorSets.clear();

    if (m_meshPipeline) vkDestroyPipeline(context.Device, m_meshPipeline, nullptr);
    if (m_gridPipeline) vkDestroyPipeline(context.Device, m_gridPipeline, nullptr);
    if (m_pipelineLayout) vkDestroyPipelineLayout(context.Device, m_pipelineLayout, nullptr);
    if (m_descriptorPool) vkDestroyDescriptorPool(context.Device, m_descriptorPool, nullptr);
    if (m_texturePool) vkDestroyDescriptorPool(context.Device, m_texturePool, nullptr);
    if (m_setLayout) vkDestroyDescriptorSetLayout(context.Device, m_setLayout, nullptr);
    if (m_textureSetLayout) vkDestroyDescriptorSetLayout(context.Device, m_textureSetLayout, nullptr);

    m_meshPipeline = VK_NULL_HANDLE;
    m_gridPipeline = VK_NULL_HANDLE;
    m_pipelineLayout = VK_NULL_HANDLE;
    m_descriptorPool = VK_NULL_HANDLE;
    m_texturePool = VK_NULL_HANDLE;
    m_setLayout = VK_NULL_HANDLE;
    m_textureSetLayout = VK_NULL_HANDLE;
    m_whiteTextureSet = VK_NULL_HANDLE;
    m_context = nullptr;
}

} // namespace hx
