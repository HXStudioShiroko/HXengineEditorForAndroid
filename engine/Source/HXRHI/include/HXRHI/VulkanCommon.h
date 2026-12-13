#pragma once

#include "HXCore/BuildConfig.h"

#if HX_PLATFORM_WINDOWS
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#define VK_USE_PLATFORM_WIN32_KHR
#elif HX_PLATFORM_ANDROID
#include <android/native_window.h>
#define VK_USE_PLATFORM_ANDROID_KHR
#endif

#include <vulkan/vulkan.h>

#include <cstdint>
#include <stdexcept>
#include <string>

namespace hx {

inline uint32_t MakeApiVersion(uint32_t major, uint32_t minor, uint32_t patch = 0) {
    return (major << 22) | (minor << 12) | patch;
}

inline uint32_t ApiVersionMajor(uint32_t version) { return (version >> 22) & 0x7Fu; }
inline uint32_t ApiVersionMinor(uint32_t version) { return (version >> 12) & 0x3FFu; }
inline uint32_t ApiVersionPatch(uint32_t version) { return version & 0xFFFu; }

std::string ApiVersionString(uint32_t version);
const char* VkResultName(VkResult result);

[[noreturn]] void ThrowVulkan(VkResult result, const char* expression, const char* file, int line);

inline void CheckVulkan(VkResult result, const char* expression, const char* file, int line) {
    if (result != VK_SUCCESS) ThrowVulkan(result, expression, file, line);
}

} // namespace hx

#define HX_VK_CHECK(expr) \
    ::hx::CheckVulkan((expr), #expr, __FILE__, __LINE__)
