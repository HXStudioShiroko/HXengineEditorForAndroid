#include "HXRHI/Screenshot.h"
#include "HXRHI/Swapchain.h"
#include "HXRHI/VulkanContext.h"
#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"

#include <cstring>
#include <vector>

namespace hx {
namespace {

void Put16(std::vector<uint8_t>& data, size_t offset, uint16_t value) {
    data[offset + 0] = static_cast<uint8_t>(value & 0xFF);
    data[offset + 1] = static_cast<uint8_t>((value >> 8) & 0xFF);
}

void Put32(std::vector<uint8_t>& data, size_t offset, uint32_t value) {
    data[offset + 0] = static_cast<uint8_t>(value & 0xFF);
    data[offset + 1] = static_cast<uint8_t>((value >> 8) & 0xFF);
    data[offset + 2] = static_cast<uint8_t>((value >> 16) & 0xFF);
    data[offset + 3] = static_cast<uint8_t>((value >> 24) & 0xFF);
}

bool WriteBmp(const std::string& path, uint32_t width, uint32_t height, const uint8_t* pixels, bool bgra) {
    const uint32_t rowBytes = width * 4;
    const uint32_t imageBytes = rowBytes * height;
    std::vector<uint8_t> file(54 + imageBytes, 0);

    file[0] = 'B';
    file[1] = 'M';
    Put32(file, 2, 54 + imageBytes);
    Put32(file, 10, 54);
    Put32(file, 14, 40);
    Put32(file, 18, width);
    Put32(file, 22, height);
    Put16(file, 26, 1);
    Put16(file, 28, 32);
    Put32(file, 34, imageBytes);

    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* source = pixels + static_cast<size_t>(y) * rowBytes;
        uint8_t* destination = file.data() + 54 + static_cast<size_t>(height - 1 - y) * rowBytes;
        for (uint32_t x = 0; x < width; ++x) {
            const uint8_t* texel = source + x * 4;
            if (bgra) {
                destination[x * 4 + 0] = texel[0];
                destination[x * 4 + 1] = texel[1];
                destination[x * 4 + 2] = texel[2];
            } else {
                destination[x * 4 + 0] = texel[2];
                destination[x * 4 + 1] = texel[1];
                destination[x * 4 + 2] = texel[0];
            }
            destination[x * 4 + 3] = 255;
        }
    }

    return FileSystem::WriteBinary(path, file.data(), file.size());
}

} // namespace

bool RecordSwapchainScreenshot(VulkanContext& context, Swapchain& swapchain, VkCommandBuffer commandBuffer,
                               uint32_t imageIndex, Buffer& outBuffer, VkExtent2D& outExtent) {
    if (imageIndex >= swapchain.ImageCount()) return false;

    const VkFormat format = swapchain.ColorFormat();
    if (format != VK_FORMAT_B8G8R8A8_SRGB && format != VK_FORMAT_B8G8R8A8_UNORM &&
        format != VK_FORMAT_R8G8B8A8_SRGB && format != VK_FORMAT_R8G8B8A8_UNORM) {
        HX_LOG_ERROR("截图不支持该交换链格式：%d", static_cast<int>(format));
        return false;
    }

    const VkExtent2D extent = swapchain.Extent();
    const VkDeviceSize byteSize = static_cast<VkDeviceSize>(extent.width) * extent.height * 4;
    if (!outBuffer.IsValid()) {
        if (!outBuffer.Create(context, byteSize, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                              VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) {
            return false;
        }
    }
    outExtent = extent;

    VkImageMemoryBarrier toTransfer{};
    toTransfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toTransfer.srcAccessMask = 0;
    toTransfer.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    toTransfer.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    toTransfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.image = swapchain.Image(imageIndex);
    toTransfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &toTransfer);

    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {extent.width, extent.height, 1};
    vkCmdCopyImageToBuffer(commandBuffer, swapchain.Image(imageIndex), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           outBuffer.Handle(), 1, &copy);

    VkImageMemoryBarrier toPresent = toTransfer;
    toPresent.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    toPresent.dstAccessMask = 0;
    toPresent.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    toPresent.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &toPresent);
    return true;
}

bool SaveScreenshotBuffer(VulkanContext& context, Buffer& buffer, VkExtent2D extent, VkFormat format,
                          const std::string& path) {
    if (!buffer.IsValid() || extent.width == 0 || extent.height == 0) return false;

    const bool bgra = format == VK_FORMAT_B8G8R8A8_SRGB || format == VK_FORMAT_B8G8R8A8_UNORM;
    const bool rgba = format == VK_FORMAT_R8G8B8A8_SRGB || format == VK_FORMAT_R8G8B8A8_UNORM;
    if (!bgra && !rgba) return false;

    void* mapped = buffer.Map(context);
    const size_t byteSize = static_cast<size_t>(extent.width) * extent.height * 4;
    std::vector<uint8_t> pixels(byteSize);
    std::memcpy(pixels.data(), mapped, byteSize);
    buffer.Unmap(context);

    const bool written = WriteBmp(path, extent.width, extent.height, pixels.data(), bgra);
    if (written) {
        HX_LOG_INFO("截图已保存：%s（%ux%u）", path.c_str(), extent.width, extent.height);
    } else {
        HX_LOG_ERROR("写入截图失败：%s", path.c_str());
    }
    return written;
}

} // namespace hx
