#include "HXRHI/Shader.h"
#include "HXRHI/VulkanCommon.h"
#include "HXCore/Log.h"

#include <cstring>

namespace hx {
namespace {
constexpr uint32_t kSpirvMagic = 0x07230203u;
}

VkShaderModule CreateShaderModule(VkDevice device, const uint32_t* spirv, uint32_t wordCount) {
    if (!spirv || wordCount < 5 || spirv[0] != kSpirvMagic) {
        HX_LOG_ERROR("无效的 SPIR-V 模块（魔数不匹配或长度不足）。");
        return VK_NULL_HANDLE;
    }

    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = static_cast<size_t>(wordCount) * sizeof(uint32_t);
    info.pCode = spirv;
    VkShaderModule module = VK_NULL_HANDLE;
    const VkResult result = vkCreateShaderModule(device, &info, nullptr, &module);
    if (result != VK_SUCCESS) {
        HX_LOG_ERROR("创建着色器模块失败：%s", VkResultName(result));
        return VK_NULL_HANDLE;
    }
    return module;
}

} // namespace hx
