#include "HXRender/SpriteRenderer.h"

#include "HXRHI/Buffer.h"
#include "HXRHI/Shader.h"
#include "HXRHI/VulkanContext.h"
#include "HXCore/Log.h"

#include "HXShaders.h"

#include <cstddef>
#include <cstring>

namespace hx {
namespace {

struct SpriteVertex {
    float X;
    float Y;
};

struct SpritePushConstants {
    Mat4 Projection;
    Vec4 Rect;
    Vec4 Color;
};

static_assert(sizeof(SpritePushConstants) == 96, "Sprite push constants must match GLSL");

const SpriteVertex kQuadVertices[6] = {
    {-0.5f, -0.5f},
    {0.5f, -0.5f},
    {0.5f, 0.5f},
    {-0.5f, -0.5f},
    {0.5f, 0.5f},
    {-0.5f, 0.5f},
};

Mat4 OrthoPixels(uint32_t width, uint32_t height) {
    Mat4 matrix = Mat4::Identity();
    matrix.m[0] = 2.0f / static_cast<float>(width);
    matrix.m[5] = -2.0f / static_cast<float>(height);
    matrix.m[12] = -1.0f;
    matrix.m[13] = 1.0f;
    return matrix;
}

} // namespace

bool SpriteRenderer::Init(VulkanContext& context, VkRenderPass sceneRenderPass) {
    m_context = &context;
    if (!CreateTextureResources(context)) return false;

    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    pushRange.offset = 0;
    pushRange.size = sizeof(SpritePushConstants);

    VkDescriptorSetLayout setLayouts[] = {m_textureSetLayout};
    VkPipelineLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = setLayouts;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &pushRange;
    HX_VK_CHECK(vkCreatePipelineLayout(context.Device, &layoutInfo, nullptr, &m_pipelineLayout));

    VkShaderModule vertex = CreateShaderModule(context.Device, shaders::kSpriteVert, shaders::kSpriteVertSize);
    VkShaderModule fragment = CreateShaderModule(context.Device, shaders::kSpriteFrag, shaders::kSpriteFragSize);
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
    binding.stride = sizeof(SpriteVertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    VkVertexInputAttributeDescription attributes[1]{};
    attributes[0] = {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(SpriteVertex, X)};

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &binding;
    vertexInput.vertexAttributeDescriptionCount = 1;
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
    blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend.colorBlendOp = VK_BLEND_OP_ADD;
    blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend.alphaBlendOp = VK_BLEND_OP_ADD;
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

    const VkResult result =
        vkCreateGraphicsPipelines(context.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &m_pipeline);
    vkDestroyShaderModule(context.Device, vertex, nullptr);
    vkDestroyShaderModule(context.Device, fragment, nullptr);
    if (result != VK_SUCCESS) {
        HX_LOG_ERROR("创建精灵管线失败：%s", VkResultName(result));
        return false;
    }

    if (!m_quad.CreateHostVisible(context, kQuadVertices, sizeof(kQuadVertices), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) {
        return false;
    }
    return true;
}

void SpriteRenderer::Render(VkCommandBuffer commandBuffer, uint32_t width, uint32_t height,
                            const std::vector<Sprite>& sprites) {
    if (!m_pipeline || !m_quad.IsValid() || sprites.empty() || width == 0 || height == 0) return;

    VkViewport viewport{};
    viewport.width = static_cast<float>(width);
    viewport.height = static_cast<float>(height);
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(commandBuffer, 0, 1, &viewport);

    VkRect2D scissor{};
    scissor.extent = {width, height};
    vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

    vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeline);
    const VkDeviceSize offset = 0;
    VkBuffer quad = m_quad.Handle();
    vkCmdBindVertexBuffers(commandBuffer, 0, 1, &quad, &offset);

    const Mat4 projection = OrthoPixels(width, height);
    for (const Sprite& sprite : sprites) {
        VkDescriptorSet set = GetDescriptorSet(sprite.Texture);
        vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelineLayout, 0, 1, &set, 0,
                                nullptr);

        SpritePushConstants push{};
        push.Projection = projection;
        push.Rect = Vec4{sprite.X, sprite.Y, sprite.Width, sprite.Height};
        push.Color = sprite.Color;
        vkCmdPushConstants(commandBuffer, m_pipelineLayout,
                           VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
        vkCmdDraw(commandBuffer, 6, 1, 0, 0);
    }
}

bool SpriteRenderer::CreateTextureResources(VulkanContext& context) {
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
    poolSize.descriptorCount = 256;

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    poolInfo.maxSets = 256;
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

VkDescriptorSet SpriteRenderer::GetDescriptorSet(Texture2D* texture) {
    if (!texture || texture == &m_whiteTexture || !m_context) return m_whiteTextureSet;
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

void SpriteRenderer::Shutdown() {
    if (!m_context) return;
    m_context->WaitIdle();
    m_textureSets.clear();
    m_whiteTexture.Destroy(*m_context);
    m_quad.Destroy(*m_context);
    if (m_pipeline) vkDestroyPipeline(m_context->Device, m_pipeline, nullptr);
    if (m_pipelineLayout) vkDestroyPipelineLayout(m_context->Device, m_pipelineLayout, nullptr);
    if (m_texturePool) vkDestroyDescriptorPool(m_context->Device, m_texturePool, nullptr);
    if (m_textureSetLayout) vkDestroyDescriptorSetLayout(m_context->Device, m_textureSetLayout, nullptr);
    m_pipeline = VK_NULL_HANDLE;
    m_pipelineLayout = VK_NULL_HANDLE;
    m_texturePool = VK_NULL_HANDLE;
    m_textureSetLayout = VK_NULL_HANDLE;
    m_whiteTextureSet = VK_NULL_HANDLE;
    m_context = nullptr;
}

} // namespace hx
