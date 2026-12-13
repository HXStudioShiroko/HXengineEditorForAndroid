#pragma once

#include "HXCore/Math.h"
#include "HXRHI/Buffer.h"
#include "HXRHI/Texture2D.h"
#include "HXRHI/VulkanCommon.h"

#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace hx {

class VulkanContext;

struct SpineVertex {
    float X = 0.0f;
    float Y = 0.0f;
    float U = 0.0f;
    float V = 0.0f;
    Vec4 Color{1.0f, 1.0f, 1.0f, 1.0f};
};

struct SpineDrawBatch {
    Texture2D* Texture = nullptr;
    int BlendMode = 0; // 0 normal, 1 additive, 2 multiply, 3 screen
    std::vector<SpineVertex> Vertices;
    std::vector<uint16_t> Indices;
};

// Screen-space triangle renderer used by Spine skeletons. Positions are in
// pixels (top-left origin), matching the HUD SpriteRenderer convention.
class SpineRenderer {
public:
    bool Init(VulkanContext& context, VkRenderPass sceneRenderPass);
    void Shutdown();
    void Render(VkCommandBuffer commandBuffer, uint32_t width, uint32_t height,
                const std::vector<SpineDrawBatch>& batches, uint32_t frameIndex);

private:
    bool CreateTextureResources(VulkanContext& context);
    VkDescriptorSet GetDescriptorSet(Texture2D* texture);
    bool EnsureBuffers(VulkanContext& context, uint32_t frameIndex, size_t vertexBytes, size_t indexBytes);

    VulkanContext* m_context = nullptr;
    VkDescriptorSetLayout m_textureSetLayout = VK_NULL_HANDLE;
    VkDescriptorPool m_texturePool = VK_NULL_HANDLE;
    VkSampler m_atlasSampler = VK_NULL_HANDLE;
    VkPipelineLayout m_pipelineLayout = VK_NULL_HANDLE;
    VkPipeline m_pipelines[4]{};
    Texture2D m_whiteTexture;
    VkDescriptorSet m_whiteTextureSet = VK_NULL_HANDLE;
    std::unordered_map<const Texture2D*, VkDescriptorSet> m_textureSets;
    std::vector<std::unique_ptr<Buffer>> m_vertexBuffers;
    std::vector<std::unique_ptr<Buffer>> m_indexBuffers;
};

} // namespace hx
