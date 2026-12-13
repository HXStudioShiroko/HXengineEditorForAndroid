#include "HXRHI/Buffer.h"
#include "HXRHI/VulkanContext.h"
#include "HXCore/Log.h"

#include <cstring>

namespace hx {

uint32_t FindMemoryType(VulkanContext& context, uint32_t typeBits, VkMemoryPropertyFlags properties) {
    for (uint32_t i = 0; i < context.MemoryProperties.memoryTypeCount; ++i) {
        if ((typeBits & (1u << i)) &&
            (context.MemoryProperties.memoryTypes[i].propertyFlags & properties) == properties) {
            return i;
        }
    }
    throw std::runtime_error("No suitable Vulkan memory type found");
}

Buffer::~Buffer() = default;

bool Buffer::Create(VulkanContext& context, VkDeviceSize size, VkBufferUsageFlags usage,
                    VkMemoryPropertyFlags properties) {
    Destroy(context);
    if (size == 0) return false;

    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = size;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    HX_VK_CHECK(vkCreateBuffer(context.Device, &info, nullptr, &m_buffer));

    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(context.Device, m_buffer, &requirements);

    VkMemoryAllocateInfo alloc{};
    alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc.allocationSize = requirements.size;
    alloc.memoryTypeIndex = FindMemoryType(context, requirements.memoryTypeBits, properties);
    HX_VK_CHECK(vkAllocateMemory(context.Device, &alloc, nullptr, &m_memory));
    HX_VK_CHECK(vkBindBufferMemory(context.Device, m_buffer, m_memory, 0));
    m_size = size;
    return true;
}

bool Buffer::CreateHostVisible(VulkanContext& context, const void* data, VkDeviceSize size,
                               VkBufferUsageFlags usage) {
    if (!Create(context, size, usage, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) {
        return false;
    }
    if (data && size > 0) {
        void* mapped = nullptr;
        HX_VK_CHECK(vkMapMemory(context.Device, m_memory, 0, size, 0, &mapped));
        std::memcpy(mapped, data, static_cast<size_t>(size));
        vkUnmapMemory(context.Device, m_memory);
    }
    return true;
}

void Buffer::Destroy(VulkanContext& context) {
    if (m_mapped) {
        vkUnmapMemory(context.Device, m_memory);
        m_mapped = nullptr;
    }
    if (m_buffer) {
        vkDestroyBuffer(context.Device, m_buffer, nullptr);
        m_buffer = VK_NULL_HANDLE;
    }
    if (m_memory) {
        vkFreeMemory(context.Device, m_memory, nullptr);
        m_memory = VK_NULL_HANDLE;
    }
    m_size = 0;
}

void* Buffer::Map(VulkanContext& context) {
    if (!m_mapped) {
        HX_VK_CHECK(vkMapMemory(context.Device, m_memory, 0, m_size, 0, &m_mapped));
    }
    return m_mapped;
}

void Buffer::Unmap(VulkanContext& context) {
    if (m_mapped) {
        vkUnmapMemory(context.Device, m_memory);
        m_mapped = nullptr;
    }
}

} // namespace hx
