#include "HXRHI/OffscreenTarget.h"
#include "HXRHI/Buffer.h"
#include "HXRHI/VulkanContext.h"
#include "HXCore/Log.h"

#include <algorithm>

namespace hx {

OffscreenTarget::~OffscreenTarget() { Shutdown(); }

bool OffscreenTarget::Init(VulkanContext& context, uint32_t width, uint32_t height, VkFormat colorFormat,
                           VkFormat depthFormat) {
    m_context = &context;
    m_extent = {std::max(1u, width), std::max(1u, height)};
    m_colorFormat = colorFormat;
    m_depthFormat = depthFormat;

    if (!CreateRenderPass(context)) return false;
    if (!CreateSampler(context)) return false;
    if (!CreateImages(context)) return false;
    return true;
}

bool OffscreenTarget::Resize(VulkanContext& context, uint32_t width, uint32_t height) {
    width = std::max(1u, width);
    height = std::max(1u, height);
    if (width == m_extent.width && height == m_extent.height && m_framebuffer != VK_NULL_HANDLE) return true;

    DestroyImages(context);
    m_extent = {width, height};
    return CreateImages(context);
}

bool OffscreenTarget::CreateRenderPass(VulkanContext& context) {
    VkAttachmentDescription color{};
    color.format = m_colorFormat;
    color.samples = VK_SAMPLE_COUNT_1_BIT;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    color.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    VkAttachmentDescription depth{};
    depth.format = m_depthFormat;
    depth.samples = VK_SAMPLE_COUNT_1_BIT;
    depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depth.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    depth.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference colorRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference depthRef{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};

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

    const VkAttachmentDescription attachments[2] = {color, depth};
    VkRenderPassCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    info.attachmentCount = 2;
    info.pAttachments = attachments;
    info.subpassCount = 1;
    info.pSubpasses = &subpass;
    info.dependencyCount = 1;
    info.pDependencies = &dependency;
    HX_VK_CHECK(vkCreateRenderPass(context.Device, &info, nullptr, &m_renderPass));
    return true;
}

bool OffscreenTarget::CreateSampler(VulkanContext& context) {
    VkSamplerCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    info.magFilter = VK_FILTER_LINEAR;
    info.minFilter = VK_FILTER_LINEAR;
    info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.maxAnisotropy = 1.0f;
    info.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;
    HX_VK_CHECK(vkCreateSampler(context.Device, &info, nullptr, &m_sampler));
    return true;
}

bool OffscreenTarget::CreateImages(VulkanContext& context) {
    VkImageCreateInfo colorInfo{};
    colorInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    colorInfo.imageType = VK_IMAGE_TYPE_2D;
    colorInfo.format = m_colorFormat;
    colorInfo.extent = {m_extent.width, m_extent.height, 1};
    colorInfo.mipLevels = 1;
    colorInfo.arrayLayers = 1;
    colorInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    colorInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    colorInfo.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    colorInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    colorInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    HX_VK_CHECK(vkCreateImage(context.Device, &colorInfo, nullptr, &m_colorImage));

    VkMemoryRequirements colorRequirements{};
    vkGetImageMemoryRequirements(context.Device, m_colorImage, &colorRequirements);
    VkMemoryAllocateInfo colorAlloc{};
    colorAlloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    colorAlloc.allocationSize = colorRequirements.size;
    colorAlloc.memoryTypeIndex =
        FindMemoryType(context, colorRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    HX_VK_CHECK(vkAllocateMemory(context.Device, &colorAlloc, nullptr, &m_colorMemory));
    HX_VK_CHECK(vkBindImageMemory(context.Device, m_colorImage, m_colorMemory, 0));

    VkImageViewCreateInfo colorView{};
    colorView.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    colorView.image = m_colorImage;
    colorView.viewType = VK_IMAGE_VIEW_TYPE_2D;
    colorView.format = m_colorFormat;
    colorView.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    colorView.subresourceRange.levelCount = 1;
    colorView.subresourceRange.layerCount = 1;
    HX_VK_CHECK(vkCreateImageView(context.Device, &colorView, nullptr, &m_colorView));

    VkImageCreateInfo depthInfo{};
    depthInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    depthInfo.imageType = VK_IMAGE_TYPE_2D;
    depthInfo.format = m_depthFormat;
    depthInfo.extent = {m_extent.width, m_extent.height, 1};
    depthInfo.mipLevels = 1;
    depthInfo.arrayLayers = 1;
    depthInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    depthInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    depthInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    depthInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    depthInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    HX_VK_CHECK(vkCreateImage(context.Device, &depthInfo, nullptr, &m_depthImage));

    VkMemoryRequirements depthRequirements{};
    vkGetImageMemoryRequirements(context.Device, m_depthImage, &depthRequirements);
    VkMemoryAllocateInfo depthAlloc{};
    depthAlloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    depthAlloc.allocationSize = depthRequirements.size;
    depthAlloc.memoryTypeIndex =
        FindMemoryType(context, depthRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    HX_VK_CHECK(vkAllocateMemory(context.Device, &depthAlloc, nullptr, &m_depthMemory));
    HX_VK_CHECK(vkBindImageMemory(context.Device, m_depthImage, m_depthMemory, 0));

    VkImageViewCreateInfo depthView{};
    depthView.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    depthView.image = m_depthImage;
    depthView.viewType = VK_IMAGE_VIEW_TYPE_2D;
    depthView.format = m_depthFormat;
    depthView.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    if (m_depthFormat == VK_FORMAT_D24_UNORM_S8_UINT || m_depthFormat == VK_FORMAT_D32_SFLOAT_S8_UINT) {
        depthView.subresourceRange.aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
    }
    depthView.subresourceRange.levelCount = 1;
    depthView.subresourceRange.layerCount = 1;
    HX_VK_CHECK(vkCreateImageView(context.Device, &depthView, nullptr, &m_depthView));

    const VkImageView attachments[2] = {m_colorView, m_depthView};
    VkFramebufferCreateInfo framebufferInfo{};
    framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    framebufferInfo.renderPass = m_renderPass;
    framebufferInfo.attachmentCount = 2;
    framebufferInfo.pAttachments = attachments;
    framebufferInfo.width = m_extent.width;
    framebufferInfo.height = m_extent.height;
    framebufferInfo.layers = 1;
    HX_VK_CHECK(vkCreateFramebuffer(context.Device, &framebufferInfo, nullptr, &m_framebuffer));
    return true;
}

void OffscreenTarget::DestroyImages(VulkanContext& context) {
    if (!m_context) return;
    if (m_framebuffer) vkDestroyFramebuffer(context.Device, m_framebuffer, nullptr);
    m_framebuffer = VK_NULL_HANDLE;
    if (m_depthView) vkDestroyImageView(context.Device, m_depthView, nullptr);
    m_depthView = VK_NULL_HANDLE;
    if (m_depthImage) vkDestroyImage(context.Device, m_depthImage, nullptr);
    m_depthImage = VK_NULL_HANDLE;
    if (m_depthMemory) vkFreeMemory(context.Device, m_depthMemory, nullptr);
    m_depthMemory = VK_NULL_HANDLE;
    if (m_colorView) vkDestroyImageView(context.Device, m_colorView, nullptr);
    m_colorView = VK_NULL_HANDLE;
    if (m_colorImage) vkDestroyImage(context.Device, m_colorImage, nullptr);
    m_colorImage = VK_NULL_HANDLE;
    if (m_colorMemory) vkFreeMemory(context.Device, m_colorMemory, nullptr);
    m_colorMemory = VK_NULL_HANDLE;
}

void OffscreenTarget::Shutdown() {
    if (!m_context) return;
    DestroyImages(*m_context);
    if (m_sampler) vkDestroySampler(m_context->Device, m_sampler, nullptr);
    m_sampler = VK_NULL_HANDLE;
    if (m_renderPass) vkDestroyRenderPass(m_context->Device, m_renderPass, nullptr);
    m_renderPass = VK_NULL_HANDLE;
    m_context = nullptr;
}

} // namespace hx
