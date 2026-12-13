#pragma once

#include "HXRHI/Buffer.h"
#include "HXRHI/VulkanCommon.h"

#include <string>

namespace hx {

class VulkanContext;
class Swapchain;

// Records a swapchain readback into `outBuffer` inside the caller's frame command
// buffer (call before vkEndCommandBuffer, while the image is still owned by the
// application). The buffer is left for Execution after the frame is submitted.
bool RecordSwapchainScreenshot(VulkanContext& context, Swapchain& swapchain, VkCommandBuffer commandBuffer,
                               uint32_t imageIndex, Buffer& outBuffer, VkExtent2D& outExtent);

// Call after the frame has been submitted and the device is idle.
bool SaveScreenshotBuffer(VulkanContext& context, Buffer& buffer, VkExtent2D extent, VkFormat format,
                          const std::string& path);

} // namespace hx
