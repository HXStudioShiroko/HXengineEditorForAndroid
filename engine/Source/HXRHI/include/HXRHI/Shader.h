#pragma once

#include <vulkan/vulkan.h>

#include <cstdint>

namespace hx {

VkShaderModule CreateShaderModule(VkDevice device, const uint32_t* spirv, uint32_t wordCount);

} // namespace hx
