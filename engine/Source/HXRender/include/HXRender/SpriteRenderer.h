#pragma once

#include "HXCore/Math.h"
#include "HXRHI/Buffer.h"
#include "HXRHI/Texture2D.h"
#include "HXRHI/VulkanCommon.h"

#include <unordered_map>
#include <vector>

namespace hx {

class VulkanContext;

// Simple screen-space sprite batch (the 2D path). Coordinates are pixels with
// the origin at the top-left, matching ImGui and typical 2D UI layout.
struct Sprite {
    float X = 0.0f;
    float Y = 0.0f;
    float Width = 0.0f;
    float Height = 0.0f;
    Vec4 Color{1.0f, 1.0f, 1.0f, 1.0f};
    Texture2D* Texture = nullptr;
};

class SpriteRenderer {
public:
    bool Init(VulkanContext& context, VkRenderPass sceneRenderPass);
    void Shutdown();
    void Render(VkCommandBuffer commandBuffer, uint32_t width, uint32_t height, const std::vector<Sprite>& sprites);

private:
    bool CreateTextureResources(VulkanContext& context);
    VkDescriptorSet GetDescriptorSet(Texture2D* texture);

    VulkanContext* m_context = nullptr;
    VkDescriptorSetLayout m_textureSetLayout = VK_NULL_HANDLE;
    VkDescriptorPool m_texturePool = VK_NULL_HANDLE;
    VkPipelineLayout m_pipelineLayout = VK_NULL_HANDLE;
    VkPipeline m_pipeline = VK_NULL_HANDLE;
    Buffer m_quad;
    Texture2D m_whiteTexture;
    VkDescriptorSet m_whiteTextureSet = VK_NULL_HANDLE;
    std::unordered_map<const Texture2D*, VkDescriptorSet> m_textureSets;
};

} // namespace hx
