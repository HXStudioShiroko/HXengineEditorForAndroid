#include "HXRender/SpineRenderer.h"

#include "HXCore/Log.h"
#include "HXRHI/Shader.h"
#include "HXRHI/VulkanContext.h"

#include "HXShaders.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace hx {
namespace {

struct SpinePushConstants {
    Mat4 Projection;
};

static_assert(sizeof(SpinePushConstants) == 64, "Spine push constants must match GLSL");

Mat4 OrthoPixels(uint32_t width, uint32_t height) {
    Mat4 matrix = Mat4::Identity();
    matrix.m[0] = 2.0f / static_cast<float>(width);
    matrix.m[5] = -2.0f / static_cast<float>(height);
    matrix.m[12] = -1.0f;
    matrix.m[13] = 1.0f;
    return matrix;
}

constexpr uint32_t kMaxFrames = 4;

} // namespace

bool SpineRenderer::Init(VulkanContext& context, VkRenderPass sceneRenderPass) {
    m_context = &context;
    if (!CreateTextureResources(context)) return false;

    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    pushRange.offset = 0;
    pushRange.size = sizeof(SpinePushConstants);

    VkDescriptorSetLayout setLayouts[] = {m_textureSetLayout};
    VkPipelineLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = setLayouts;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &pushRange;
    HX_VK_CHECK(vkCreatePipelineLayout(context.Device, &layoutInfo, nullptr, &m_pipelineLayout));

    VkShaderModule vertex = CreateShaderModule(context.Device, shaders::kSpineVert, shaders::kSpineVertSize);
    VkShaderModule fragment = CreateShaderModule(context.Device, shaders::kSpineFrag, shaders::kSpineFragSize);
    if (!vertex || !fragment) {
        if (vertex) vkDestroyShaderModule(context.Device, vertex, nullptr);
        if (fragment) vkDestroyShaderModule(context.Device, fragment, nullptr);
        return false;
    }

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragment;
    stages[1].pName = "main";

    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = sizeof(SpineVertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    VkVertexInputAttributeDescription attributes[3]{};
    attributes[0] = {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(SpineVertex, X)};
    attributes[1] = {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(SpineVertex, U)};
    attributes[2] = {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(SpineVertex, Color)};

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &binding;
    vertexInput.vertexAttributeDescriptionCount = 3;
    vertexInput.pVertexAttributeDescriptions = attributes;

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterizer{};
    rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
    rasterizer.cullMode = VK_CULL_MODE_NONE;
    rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterizer.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_FALSE;
    depthStencil.depthWriteEnable = VK_FALSE;

    VkPipelineColorBlendAttachmentState blend{};
    blend.blendEnable = VK_TRUE;
    blend.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    VkPipelineColorBlendStateCreateInfo colorBlend{};
    colorBlend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlend.attachmentCount = 1;
    colorBlend.pAttachments = &blend;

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
    pipelineInfo.renderPass = sceneRenderPass;
    pipelineInfo.subpass = 0;

    const auto createBlendPipeline = [&](VkBlendFactor srcColor, VkBlendFactor dstColor,
                                         VkBlendFactor srcAlpha, VkBlendFactor dstAlpha) -> VkPipeline {
        blend.srcColorBlendFactor = srcColor;
        blend.dstColorBlendFactor = dstColor;
        blend.colorBlendOp = VK_BLEND_OP_ADD;
        blend.srcAlphaBlendFactor = srcAlpha;
        blend.dstAlphaBlendFactor = dstAlpha;
        blend.alphaBlendOp = VK_BLEND_OP_ADD;
        VkPipeline pipeline = VK_NULL_HANDLE;
        if (vkCreateGraphicsPipelines(context.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pipeline) !=
            VK_SUCCESS) {
            return VK_NULL_HANDLE;
        }
        return pipeline;
    };

    // Premultiplied-alpha blend states: normal, additive, multiply, screen.
    m_pipelines[0] = createBlendPipeline(VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
                                         VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);
    m_pipelines[1] = createBlendPipeline(VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE,
                                         VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE);
    m_pipelines[2] = createBlendPipeline(VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
                                         VK_BLEND_FACTOR_DST_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);
    m_pipelines[3] = createBlendPipeline(VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
                                         VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);
    vkDestroyShaderModule(context.Device, vertex, nullptr);
    vkDestroyShaderModule(context.Device, fragment, nullptr);
    for (VkPipeline pipeline : m_pipelines) {
        if (!pipeline) {
            HX_LOG_ERROR("创建 Spine 混合管线失败");
            return false;
        }
    }
    HX_LOG_INFO("Spine 渲染器已就绪");
    return true;
}

bool SpineRenderer::CreateTextureResources(VulkanContext& context) {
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

    VkSamplerCreateInfo samplerInfo{};
    samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    samplerInfo.magFilter = VK_FILTER_LINEAR;
    samplerInfo.minFilter = VK_FILTER_LINEAR;
    samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    samplerInfo.maxAnisotropy = 1.0f;
    HX_VK_CHECK(vkCreateSampler(context.Device, &samplerInfo, nullptr, &m_atlasSampler));

    TexturePixels white;
    white.Width = 1;
    white.Height = 1;
    white.RGBA = {255, 255, 255, 255};
    m_whiteTexture.Create(context, white);
    if (m_whiteTexture.IsValid()) m_whiteTextureSet = GetDescriptorSet(&m_whiteTexture);
    return true;
}

VkDescriptorSet SpineRenderer::GetDescriptorSet(Texture2D* texture) {
    if (!texture || !texture->IsValid()) return m_whiteTextureSet;
    auto found = m_textureSets.find(texture);
    if (found != m_textureSets.end()) return found->second;

    VkDescriptorSetAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocateInfo.descriptorPool = m_texturePool;
    allocateInfo.descriptorSetCount = 1;
    allocateInfo.pSetLayouts = &m_textureSetLayout;

    VkDescriptorSet set = VK_NULL_HANDLE;
    if (vkAllocateDescriptorSets(m_context->Device, &allocateInfo, &set) != VK_SUCCESS) return m_whiteTextureSet;

    VkDescriptorImageInfo imageInfo{};
    imageInfo.sampler = m_atlasSampler;
    imageInfo.imageView = texture->View();
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &imageInfo;
    vkUpdateDescriptorSets(m_context->Device, 1, &write, 0, nullptr);
    m_textureSets[texture] = set;
    return set;
}

bool SpineRenderer::EnsureBuffers(VulkanContext& context, uint32_t frameIndex, size_t vertexBytes, size_t indexBytes) {
    if (vertexBytes == 0 || indexBytes == 0) return false;
    if (m_vertexBuffers.size() < kMaxFrames) {
        m_vertexBuffers.resize(kMaxFrames);
        m_indexBuffers.resize(kMaxFrames);
    }
    frameIndex %= kMaxFrames;
    if (!m_vertexBuffers[frameIndex] || m_vertexBuffers[frameIndex]->Size() < vertexBytes) {
        m_vertexBuffers[frameIndex] = std::make_unique<Buffer>();
        if (!m_vertexBuffers[frameIndex]->CreateHostVisible(context, nullptr, vertexBytes,
                                                           VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) {
            return false;
        }
    }
    if (!m_indexBuffers[frameIndex] || m_indexBuffers[frameIndex]->Size() < indexBytes) {
        m_indexBuffers[frameIndex] = std::make_unique<Buffer>();
        if (!m_indexBuffers[frameIndex]->CreateHostVisible(context, nullptr, indexBytes,
                                                           VK_BUFFER_USAGE_INDEX_BUFFER_BIT)) {
            return false;
        }
    }
    return true;
}

void SpineRenderer::Render(VkCommandBuffer commandBuffer, uint32_t width, uint32_t height,
                           const std::vector<SpineDrawBatch>& batches, uint32_t frameIndex) {
    if (!m_pipelines[0] || width == 0 || height == 0 || batches.empty()) return;

    size_t vertexCount = 0;
    size_t indexCount = 0;
    for (const SpineDrawBatch& batch : batches) {
        vertexCount += batch.Vertices.size();
        indexCount += batch.Indices.size();
    }
    if (vertexCount == 0 || indexCount == 0) return;
    if (!EnsureBuffers(*m_context, frameIndex, vertexCount * sizeof(SpineVertex), indexCount * sizeof(uint16_t))) {
        return;
    }

    frameIndex %= kMaxFrames;
    Buffer& vertexBuffer = *m_vertexBuffers[frameIndex];
    Buffer& indexBuffer = *m_indexBuffers[frameIndex];
    auto* vertices = static_cast<SpineVertex*>(vertexBuffer.Map(*m_context));
    auto* indices = static_cast<uint16_t*>(indexBuffer.Map(*m_context));
    if (!vertices || !indices) return;

    std::vector<uint32_t> firstIndices;
    std::vector<int32_t> firstVertices;
    firstIndices.reserve(batches.size());
    firstVertices.reserve(batches.size());
    size_t vertexOffset = 0;
    size_t indexOffset = 0;
    for (const SpineDrawBatch& batch : batches) {
        std::memcpy(vertices + vertexOffset, batch.Vertices.data(), batch.Vertices.size() * sizeof(SpineVertex));
        for (size_t j = 0; j < batch.Indices.size(); ++j) {
            indices[indexOffset + j] = static_cast<uint16_t>(batch.Indices[j] + vertexOffset);
        }
        firstIndices.push_back(static_cast<uint32_t>(indexOffset));
        firstVertices.push_back(0);
        vertexOffset += batch.Vertices.size();
        indexOffset += batch.Indices.size();
    }
    vertexBuffer.Unmap(*m_context);
    indexBuffer.Unmap(*m_context);

    VkViewport viewport{};
    viewport.width = static_cast<float>(width);
    viewport.height = static_cast<float>(height);
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(commandBuffer, 0, 1, &viewport);

    VkRect2D scissor{};
    scissor.extent = {width, height};
    vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

    vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelines[0]);
    const VkDeviceSize offset = 0;
    VkBuffer vb = vertexBuffer.Handle();
    VkBuffer ib = indexBuffer.Handle();
    vkCmdBindVertexBuffers(commandBuffer, 0, 1, &vb, &offset);
    vkCmdBindIndexBuffer(commandBuffer, ib, 0, VK_INDEX_TYPE_UINT16);

    SpinePushConstants push{};
    push.Projection = OrthoPixels(width, height);
    vkCmdPushConstants(commandBuffer, m_pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(push), &push);

    for (size_t i = 0; i < batches.size(); ++i) {
        const SpineDrawBatch& batch = batches[i];
        const int blendMode = std::clamp(batch.BlendMode, 0, 3);
        vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelines[blendMode]);
        VkDescriptorSet set = GetDescriptorSet(batch.Texture);
        vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelineLayout, 0, 1, &set, 0,
                                nullptr);
        vkCmdDrawIndexed(commandBuffer, static_cast<uint32_t>(batch.Indices.size()), 1, firstIndices[i],
                         firstVertices[i], 0);
    }
}

void SpineRenderer::Shutdown() {
    if (!m_context) return;
    for (auto& buffer : m_vertexBuffers) {
        if (buffer) buffer->Destroy(*m_context);
    }
    for (auto& buffer : m_indexBuffers) {
        if (buffer) buffer->Destroy(*m_context);
    }
    m_vertexBuffers.clear();
    m_indexBuffers.clear();
    if (m_whiteTexture.IsValid()) m_whiteTexture.Destroy(*m_context);
    for (VkPipeline pipeline : m_pipelines) {
        if (pipeline) vkDestroyPipeline(m_context->Device, pipeline, nullptr);
        pipeline = VK_NULL_HANDLE;
    }
    if (m_atlasSampler) vkDestroySampler(m_context->Device, m_atlasSampler, nullptr);
    if (m_pipelineLayout) vkDestroyPipelineLayout(m_context->Device, m_pipelineLayout, nullptr);
    if (m_texturePool) vkDestroyDescriptorPool(m_context->Device, m_texturePool, nullptr);
    if (m_textureSetLayout) vkDestroyDescriptorSetLayout(m_context->Device, m_textureSetLayout, nullptr);
    m_pipelineLayout = VK_NULL_HANDLE;
    m_texturePool = VK_NULL_HANDLE;
    m_textureSetLayout = VK_NULL_HANDLE;
    m_atlasSampler = VK_NULL_HANDLE;
    for (VkPipeline& pipeline : m_pipelines) pipeline = VK_NULL_HANDLE;
    m_textureSets.clear();
    m_whiteTextureSet = VK_NULL_HANDLE;
    m_context = nullptr;
}

} // namespace hx
