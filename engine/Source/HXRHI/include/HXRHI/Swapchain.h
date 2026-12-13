#pragma once

#include "HXRHI/VulkanContext.h"

#include <cstdint>
#include <vector>

namespace hx {

class Swapchain {
public:
    Swapchain() = default;
    ~Swapchain();

    Swapchain(const Swapchain&) = delete;
    Swapchain& operator=(const Swapchain&) = delete;

    bool Init(VulkanContext& context, uint32_t width, uint32_t height, bool vsync);
    bool Recreate(VulkanContext& context, uint32_t width, uint32_t height, bool vsync);
    void Shutdown();

    VkSwapchainKHR Handle() const { return m_swapchain; }
    VkExtent2D Extent() const { return m_extent; }
    VkFormat ColorFormat() const { return m_colorFormat; }
    VkFormat DepthFormat() const { return m_depthFormat; }
    uint32_t ImageCount() const { return static_cast<uint32_t>(m_images.size()); }
    VkRenderPass SceneRenderPass() const { return m_sceneRenderPass; }
    VkRenderPass UiRenderPass() const { return m_uiRenderPass; }
    VkFramebuffer SceneFramebuffer(uint32_t index) const { return m_sceneFramebuffers[index]; }
    VkFramebuffer UiFramebuffer(uint32_t index) const { return m_uiFramebuffers[index]; }
    VkImage Image(uint32_t index) const { return m_images[index]; }
    VkImageView ImageView(uint32_t index) const { return m_imageViews[index]; }

private:
    bool CreateSwapchain(VulkanContext& context, uint32_t width, uint32_t height, bool vsync);
    bool CreateRenderPasses(VulkanContext& context);
    bool CreateFramebuffers(VulkanContext& context);
    void DestroyFramebuffers();
    void DestroySwapchainResources();
    void DestroyRenderPasses();

    VulkanContext* m_context = nullptr;
    VkSwapchainKHR m_swapchain = VK_NULL_HANDLE;
    VkFormat m_colorFormat = VK_FORMAT_B8G8R8A8_SRGB;
    VkFormat m_depthFormat = VK_FORMAT_D32_SFLOAT;
    VkColorSpaceKHR m_colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    VkExtent2D m_extent{};
    VkRenderPass m_sceneRenderPass = VK_NULL_HANDLE;
    VkRenderPass m_uiRenderPass = VK_NULL_HANDLE;
    std::vector<VkImage> m_images;
    std::vector<VkImageView> m_imageViews;
    std::vector<VkImage> m_depthImages;
    std::vector<VkDeviceMemory> m_depthMemory;
    std::vector<VkImageView> m_depthViews;
    std::vector<VkFramebuffer> m_sceneFramebuffers;
    std::vector<VkFramebuffer> m_uiFramebuffers;
    uint32_t m_width = 0;
    uint32_t m_height = 0;
    bool m_vsync = true;
};

} // namespace hx
