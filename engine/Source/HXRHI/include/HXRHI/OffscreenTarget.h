#pragma once

#include "HXRHI/VulkanCommon.h"

namespace hx {

class VulkanContext;

// Color + depth render target used by the editor viewport. The color image is
// left in SHADER_READ_ONLY_OPTIMAL after each render pass so it can be sampled.
class OffscreenTarget {
public:
    OffscreenTarget() = default;
    ~OffscreenTarget();

    OffscreenTarget(const OffscreenTarget&) = delete;
    OffscreenTarget& operator=(const OffscreenTarget&) = delete;

    bool Init(VulkanContext& context, uint32_t width, uint32_t height, VkFormat colorFormat, VkFormat depthFormat);
    bool Resize(VulkanContext& context, uint32_t width, uint32_t height);
    void Shutdown();

    VkRenderPass RenderPass() const { return m_renderPass; }
    VkFramebuffer Framebuffer() const { return m_framebuffer; }
    VkImage ColorImage() const { return m_colorImage; }
    VkImageView ColorView() const { return m_colorView; }
    VkSampler Sampler() const { return m_sampler; }
    VkExtent2D Extent() const { return m_extent; }
    VkFormat ColorFormat() const { return m_colorFormat; }
    bool IsValid() const { return m_framebuffer != VK_NULL_HANDLE; }

private:
    bool CreateImages(VulkanContext& context);
    void DestroyImages(VulkanContext& context);
    bool CreateRenderPass(VulkanContext& context);
    bool CreateSampler(VulkanContext& context);

    VulkanContext* m_context = nullptr;
    VkFormat m_colorFormat = VK_FORMAT_B8G8R8A8_SRGB;
    VkFormat m_depthFormat = VK_FORMAT_D32_SFLOAT;
    VkExtent2D m_extent{};
    VkRenderPass m_renderPass = VK_NULL_HANDLE;
    VkImage m_colorImage = VK_NULL_HANDLE;
    VkDeviceMemory m_colorMemory = VK_NULL_HANDLE;
    VkImageView m_colorView = VK_NULL_HANDLE;
    VkImage m_depthImage = VK_NULL_HANDLE;
    VkDeviceMemory m_depthMemory = VK_NULL_HANDLE;
    VkImageView m_depthView = VK_NULL_HANDLE;
    VkFramebuffer m_framebuffer = VK_NULL_HANDLE;
    VkSampler m_sampler = VK_NULL_HANDLE;
};

} // namespace hx
