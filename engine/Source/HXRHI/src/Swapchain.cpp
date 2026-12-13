#include "HXRHI/Swapchain.h"
#include "HXRHI/Buffer.h"
#include "HXCore/Log.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace hx {
namespace {

VkFormat ChooseDepthFormat(VkPhysicalDevice physicalDevice) {
    const std::array<VkFormat, 3> candidates = {
        VK_FORMAT_D32_SFLOAT,
        VK_FORMAT_D24_UNORM_S8_UINT,
        VK_FORMAT_D16_UNORM,
    };
    for (VkFormat format : candidates) {
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(physicalDevice, format, &properties);
        if (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) return format;
    }
    return VK_FORMAT_D32_SFLOAT;
}

} // namespace

Swapchain::~Swapchain() { Shutdown(); }

bool Swapchain::Init(VulkanContext& context, uint32_t width, uint32_t height, bool vsync) {
    m_context = &context;
    m_width = std::max(1u, width);
    m_height = std::max(1u, height);
    m_vsync = vsync;

    if (!CreateSwapchain(context, m_width, m_height, vsync)) return false;
    if (!CreateRenderPasses(context)) return false;
    if (!CreateFramebuffers(context)) return false;

    context.OnSwapchainCreated(ImageCount());
    HX_LOG_INFO("交换链：%ux%u | 图像 %u 张 | 格式 %d | 深度 %d", m_extent.width, m_extent.height,
                ImageCount(), static_cast<int>(m_colorFormat), static_cast<int>(m_depthFormat));
    return true;
}

bool Swapchain::Recreate(VulkanContext& context, uint32_t width, uint32_t height, bool vsync) {
    if (!m_context) return false;
    m_width = std::max(1u, width);
    m_height = std::max(1u, height);
    m_vsync = vsync;

    const VkFormat oldColor = m_colorFormat;
    const VkFormat oldDepth = m_depthFormat;

    context.WaitIdle();
    DestroySwapchainResources();

    if (!CreateSwapchain(context, m_width, m_height, vsync)) return false;

    if (m_colorFormat != oldColor || m_depthFormat != oldDepth) {
        DestroyRenderPasses();
        if (!CreateRenderPasses(context)) return false;
    }

    if (!CreateFramebuffers(context)) return false;
    context.OnSwapchainCreated(ImageCount());
    return true;
}

bool Swapchain::CreateSwapchain(VulkanContext& context, uint32_t width, uint32_t height, bool vsync) {
    VkSurfaceCapabilitiesKHR capabilities{};
    HX_VK_CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(context.PhysicalDevice, context.Surface, &capabilities));
    HX_LOG_INFO("表面：变换 %d | 当前尺寸 %ux%u | 最小图像 %u | 最大图像 %u", static_cast<int>(capabilities.currentTransform),
                capabilities.currentExtent.width, capabilities.currentExtent.height, capabilities.minImageCount,
                capabilities.maxImageCount);

    uint32_t formatCount = 0;
    HX_VK_CHECK(vkGetPhysicalDeviceSurfaceFormatsKHR(context.PhysicalDevice, context.Surface, &formatCount, nullptr));
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    if (formatCount > 0) {
        HX_VK_CHECK(vkGetPhysicalDeviceSurfaceFormatsKHR(context.PhysicalDevice, context.Surface, &formatCount,
                                                         formats.data()));
    }
    if (formats.empty()) {
        HX_LOG_ERROR("表面没有可用格式。");
        return false;
    }

    VkSurfaceFormatKHR surfaceFormat = formats.front();
    bool found = false;
    for (const auto& candidate : formats) {
        if (candidate.format == VK_FORMAT_B8G8R8A8_SRGB &&
            candidate.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            surfaceFormat = candidate;
            found = true;
            break;
        }
    }
    if (!found) {
        for (const auto& candidate : formats) {
            if (candidate.format == VK_FORMAT_R8G8B8A8_SRGB &&
                candidate.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                surfaceFormat = candidate;
                found = true;
                break;
            }
        }
    }
    if (!found) {
        for (const auto& candidate : formats) {
            if (candidate.format == VK_FORMAT_B8G8R8A8_UNORM) {
                surfaceFormat = candidate;
                found = true;
                break;
            }
        }
    }
    if (!found) surfaceFormat = formats.front();

    uint32_t presentModeCount = 0;
    HX_VK_CHECK(vkGetPhysicalDeviceSurfacePresentModesKHR(context.PhysicalDevice, context.Surface, &presentModeCount,
                                                          nullptr));
    std::vector<VkPresentModeKHR> presentModes(presentModeCount);
    if (presentModeCount > 0) {
        HX_VK_CHECK(vkGetPhysicalDeviceSurfacePresentModesKHR(context.PhysicalDevice, context.Surface,
                                                              &presentModeCount, presentModes.data()));
    }

    VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
    if (!vsync) {
        for (VkPresentModeKHR mode : presentModes) {
            if (mode == VK_PRESENT_MODE_MAILBOX_KHR) {
                presentMode = mode;
                break;
            }
            if (mode == VK_PRESENT_MODE_IMMEDIATE_KHR) presentMode = mode;
        }
    }

    VkExtent2D extent = capabilities.currentExtent;
    if (extent.width == UINT32_MAX) {
        extent.width = std::clamp(width, capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
        extent.height = std::clamp(height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
    }

    uint32_t imageCount = capabilities.minImageCount + 1;
    if (capabilities.maxImageCount > 0 && imageCount > capabilities.maxImageCount) {
        imageCount = capabilities.maxImageCount;
    }
    imageCount = std::max(2u, imageCount);

    VkSurfaceTransformFlagBitsKHR preTransform = capabilities.currentTransform;
    if (capabilities.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) {
        // Android reports ROTATE_90 for landscape activities on portrait-native
        // displays. Presenting with identity keeps the rendered 1600x900 image
        // upright instead of rotating it a second time.
        preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    }

    VkSwapchainCreateInfoKHR createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    createInfo.surface = context.Surface;
    createInfo.minImageCount = imageCount;
    createInfo.imageFormat = surfaceFormat.format;
    createInfo.imageColorSpace = surfaceFormat.colorSpace;
    createInfo.imageExtent = extent;
    createInfo.imageArrayLayers = 1;
    createInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    createInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    createInfo.preTransform = preTransform;
    createInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    createInfo.presentMode = presentMode;
    createInfo.clipped = VK_TRUE;
    createInfo.oldSwapchain = VK_NULL_HANDLE;

    HX_VK_CHECK(vkCreateSwapchainKHR(context.Device, &createInfo, nullptr, &m_swapchain));

    m_colorFormat = surfaceFormat.format;
    m_colorSpace = surfaceFormat.colorSpace;
    m_extent = extent;

    uint32_t actualCount = 0;
    HX_VK_CHECK(vkGetSwapchainImagesKHR(context.Device, m_swapchain, &actualCount, nullptr));
    m_images.resize(actualCount);
    HX_VK_CHECK(vkGetSwapchainImagesKHR(context.Device, m_swapchain, &actualCount, m_images.data()));

    m_imageViews.resize(actualCount, VK_NULL_HANDLE);
    for (uint32_t i = 0; i < actualCount; ++i) {
        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = m_images[i];
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = m_colorFormat;
        viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = 1;
        HX_VK_CHECK(vkCreateImageView(context.Device, &viewInfo, nullptr, &m_imageViews[i]));
    }

    m_depthFormat = ChooseDepthFormat(context.PhysicalDevice);
    m_depthImages.resize(actualCount, VK_NULL_HANDLE);
    m_depthMemory.resize(actualCount, VK_NULL_HANDLE);
    m_depthViews.resize(actualCount, VK_NULL_HANDLE);

    for (uint32_t i = 0; i < actualCount; ++i) {
        VkImageCreateInfo imageInfo{};
        imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.format = m_depthFormat;
        imageInfo.extent = {m_extent.width, m_extent.height, 1};
        imageInfo.mipLevels = 1;
        imageInfo.arrayLayers = 1;
        imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        HX_VK_CHECK(vkCreateImage(context.Device, &imageInfo, nullptr, &m_depthImages[i]));

        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(context.Device, m_depthImages[i], &requirements);

        VkMemoryAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocInfo.allocationSize = requirements.size;
        allocInfo.memoryTypeIndex =
            FindMemoryType(context, requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        HX_VK_CHECK(vkAllocateMemory(context.Device, &allocInfo, nullptr, &m_depthMemory[i]));
        HX_VK_CHECK(vkBindImageMemory(context.Device, m_depthImages[i], m_depthMemory[i], 0));

        VkImageViewCreateInfo depthViewInfo{};
        depthViewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        depthViewInfo.image = m_depthImages[i];
        depthViewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        depthViewInfo.format = m_depthFormat;
        depthViewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        if (m_depthFormat == VK_FORMAT_D24_UNORM_S8_UINT || m_depthFormat == VK_FORMAT_D32_SFLOAT_S8_UINT) {
            depthViewInfo.subresourceRange.aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
        }
        depthViewInfo.subresourceRange.baseMipLevel = 0;
        depthViewInfo.subresourceRange.levelCount = 1;
        depthViewInfo.subresourceRange.baseArrayLayer = 0;
        depthViewInfo.subresourceRange.layerCount = 1;
        HX_VK_CHECK(vkCreateImageView(context.Device, &depthViewInfo, nullptr, &m_depthViews[i]));
    }

    return true;
}

bool Swapchain::CreateRenderPasses(VulkanContext& context) {
    VkAttachmentDescription colorAttachment{};
    colorAttachment.format = m_colorFormat;
    colorAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
    colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colorAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colorAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    colorAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    colorAttachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

    VkAttachmentDescription depthAttachment{};
    depthAttachment.format = m_depthFormat;
    depthAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
    depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depthAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    depthAttachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference colorRef{};
    colorRef.attachment = 0;
    colorRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkAttachmentReference depthRef{};
    depthRef.attachment = 1;
    depthRef.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorRef;
    subpass.pDepthStencilAttachment = &depthRef;

    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask =
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dependency.dstStageMask =
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dependency.dstAccessMask =
        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo sceneInfo{};
    sceneInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    sceneInfo.attachmentCount = 2;
    sceneInfo.pAttachments = nullptr;
    sceneInfo.subpassCount = 1;
    sceneInfo.pSubpasses = &subpass;
    sceneInfo.dependencyCount = 1;
    sceneInfo.pDependencies = &dependency;

    const VkAttachmentDescription sceneAttachments[2] = {colorAttachment, depthAttachment};
    sceneInfo.pAttachments = sceneAttachments;
    HX_VK_CHECK(vkCreateRenderPass(context.Device, &sceneInfo, nullptr, &m_sceneRenderPass));

    VkAttachmentDescription uiAttachment = colorAttachment;
    VkSubpassDescription uiSubpass{};
    uiSubpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    uiSubpass.colorAttachmentCount = 1;
    uiSubpass.pColorAttachments = &colorRef;

    VkSubpassDependency uiDependency{};
    uiDependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    uiDependency.dstSubpass = 0;
    uiDependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    uiDependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    uiDependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo uiInfo{};
    uiInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    uiInfo.attachmentCount = 1;
    uiInfo.pAttachments = &uiAttachment;
    uiInfo.subpassCount = 1;
    uiInfo.pSubpasses = &uiSubpass;
    uiInfo.dependencyCount = 1;
    uiInfo.pDependencies = &uiDependency;
    HX_VK_CHECK(vkCreateRenderPass(context.Device, &uiInfo, nullptr, &m_uiRenderPass));

    return true;
}

bool Swapchain::CreateFramebuffers(VulkanContext& context) {
    const uint32_t count = ImageCount();
    m_sceneFramebuffers.resize(count, VK_NULL_HANDLE);
    m_uiFramebuffers.resize(count, VK_NULL_HANDLE);

    for (uint32_t i = 0; i < count; ++i) {
        const VkImageView sceneAttachments[2] = {m_imageViews[i], m_depthViews[i]};
        VkFramebufferCreateInfo sceneInfo{};
        sceneInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        sceneInfo.renderPass = m_sceneRenderPass;
        sceneInfo.attachmentCount = 2;
        sceneInfo.pAttachments = sceneAttachments;
        sceneInfo.width = m_extent.width;
        sceneInfo.height = m_extent.height;
        sceneInfo.layers = 1;
        HX_VK_CHECK(vkCreateFramebuffer(context.Device, &sceneInfo, nullptr, &m_sceneFramebuffers[i]));

        VkFramebufferCreateInfo uiInfo{};
        uiInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        uiInfo.renderPass = m_uiRenderPass;
        uiInfo.attachmentCount = 1;
        uiInfo.pAttachments = &m_imageViews[i];
        uiInfo.width = m_extent.width;
        uiInfo.height = m_extent.height;
        uiInfo.layers = 1;
        HX_VK_CHECK(vkCreateFramebuffer(context.Device, &uiInfo, nullptr, &m_uiFramebuffers[i]));
    }
    return true;
}

void Swapchain::DestroyFramebuffers() {
    if (!m_context) return;
    for (VkFramebuffer framebuffer : m_sceneFramebuffers) {
        if (framebuffer) vkDestroyFramebuffer(m_context->Device, framebuffer, nullptr);
    }
    for (VkFramebuffer framebuffer : m_uiFramebuffers) {
        if (framebuffer) vkDestroyFramebuffer(m_context->Device, framebuffer, nullptr);
    }
    m_sceneFramebuffers.clear();
    m_uiFramebuffers.clear();
}

void Swapchain::DestroySwapchainResources() {
    if (!m_context || !m_context->Device) return;
    DestroyFramebuffers();

    for (size_t i = 0; i < m_depthViews.size(); ++i) {
        if (m_depthViews[i]) vkDestroyImageView(m_context->Device, m_depthViews[i], nullptr);
        if (m_depthImages[i]) vkDestroyImage(m_context->Device, m_depthImages[i], nullptr);
        if (m_depthMemory[i]) vkFreeMemory(m_context->Device, m_depthMemory[i], nullptr);
    }
    m_depthViews.clear();
    m_depthImages.clear();
    m_depthMemory.clear();

    for (VkImageView view : m_imageViews) {
        if (view) vkDestroyImageView(m_context->Device, view, nullptr);
    }
    m_imageViews.clear();

    if (m_swapchain) {
        vkDestroySwapchainKHR(m_context->Device, m_swapchain, nullptr);
        m_swapchain = VK_NULL_HANDLE;
    }
    m_images.clear();
}

void Swapchain::DestroyRenderPasses() {
    if (!m_context || !m_context->Device) return;
    if (m_sceneRenderPass) {
        vkDestroyRenderPass(m_context->Device, m_sceneRenderPass, nullptr);
        m_sceneRenderPass = VK_NULL_HANDLE;
    }
    if (m_uiRenderPass) {
        vkDestroyRenderPass(m_context->Device, m_uiRenderPass, nullptr);
        m_uiRenderPass = VK_NULL_HANDLE;
    }
}

void Swapchain::Shutdown() {
    if (!m_context) return;
    DestroySwapchainResources();
    DestroyRenderPasses();
    m_context = nullptr;
}

} // namespace hx
