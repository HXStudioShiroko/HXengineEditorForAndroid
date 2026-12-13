#pragma once

#include "HXRHI/VulkanCommon.h"
#include "HXCore/Math.h"

namespace hx {

inline void BeginSceneRenderPass(VkCommandBuffer commandBuffer, VkRenderPass renderPass, VkFramebuffer framebuffer,
                                 VkExtent2D extent, const Vec4& clearColor) {
    VkClearValue clearValues[2]{};
    clearValues[0].color = {{clearColor.x, clearColor.y, clearColor.z, clearColor.w}};
    clearValues[1].depthStencil = {1.0f, 0};

    VkRenderPassBeginInfo info{};
    info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    info.renderPass = renderPass;
    info.framebuffer = framebuffer;
    info.renderArea.offset = {0, 0};
    info.renderArea.extent = extent;
    info.clearValueCount = 2;
    info.pClearValues = clearValues;
    vkCmdBeginRenderPass(commandBuffer, &info, VK_SUBPASS_CONTENTS_INLINE);
}

inline void BeginUiRenderPass(VkCommandBuffer commandBuffer, VkRenderPass renderPass, VkFramebuffer framebuffer,
                              VkExtent2D extent, const Vec4& clearColor) {
    VkClearValue clearValue{};
    clearValue.color = {{clearColor.x, clearColor.y, clearColor.z, clearColor.w}};

    VkRenderPassBeginInfo info{};
    info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    info.renderPass = renderPass;
    info.framebuffer = framebuffer;
    info.renderArea.offset = {0, 0};
    info.renderArea.extent = extent;
    info.clearValueCount = 1;
    info.pClearValues = &clearValue;
    vkCmdBeginRenderPass(commandBuffer, &info, VK_SUBPASS_CONTENTS_INLINE);
}

} // namespace hx
