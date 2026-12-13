#pragma once

#include "HXRHI/VulkanCommon.h"

#include <cstdint>
#include <vector>

namespace hx {

class VulkanContext;

struct TexturePixels {
    uint32_t Width = 0;
    uint32_t Height = 0;
    std::vector<uint8_t> RGBA;
    bool IsValid() const { return Width > 0 && Height > 0 && RGBA.size() >= static_cast<size_t>(Width) * Height * 4; }
};

class Texture2D {
public:
    Texture2D() = default;
    ~Texture2D() = default;

    Texture2D(const Texture2D&) = delete;
    Texture2D& operator=(const Texture2D&) = delete;

    bool Create(VulkanContext& context, const TexturePixels& pixels);
    void Destroy(VulkanContext& context);

    VkImageView View() const { return m_view; }
    VkSampler Sampler() const { return m_sampler; }
    uint32_t Width() const { return m_width; }
    uint32_t Height() const { return m_height; }
    bool IsValid() const { return m_image != VK_NULL_HANDLE && m_view != VK_NULL_HANDLE; }

private:
    bool CreateImage(VulkanContext& context, uint32_t width, uint32_t height);
    bool Upload(VulkanContext& context, const TexturePixels& pixels);

    VkImage m_image = VK_NULL_HANDLE;
    VkDeviceMemory m_memory = VK_NULL_HANDLE;
    VkImageView m_view = VK_NULL_HANDLE;
    VkSampler m_sampler = VK_NULL_HANDLE;
    uint32_t m_width = 0;
    uint32_t m_height = 0;
};

} // namespace hx
