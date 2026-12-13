#pragma once

#include "HXRHI/VulkanCommon.h"

#include <cstddef>

namespace hx {

class VulkanContext;

uint32_t FindMemoryType(VulkanContext& context, uint32_t typeBits, VkMemoryPropertyFlags properties);

class Buffer {
public:
    Buffer() = default;
    ~Buffer();

    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;

    bool Create(VulkanContext& context, VkDeviceSize size, VkBufferUsageFlags usage,
                VkMemoryPropertyFlags properties);
    bool CreateHostVisible(VulkanContext& context, const void* data, VkDeviceSize size, VkBufferUsageFlags usage);
    void Destroy(VulkanContext& context);

    void* Map(VulkanContext& context);
    void Unmap(VulkanContext& context);

    VkBuffer Handle() const { return m_buffer; }
    VkDeviceSize Size() const { return m_size; }
    bool IsValid() const { return m_buffer != VK_NULL_HANDLE; }

private:
    VkBuffer m_buffer = VK_NULL_HANDLE;
    VkDeviceMemory m_memory = VK_NULL_HANDLE;
    VkDeviceSize m_size = 0;
    void* m_mapped = nullptr;
};

} // namespace hx
