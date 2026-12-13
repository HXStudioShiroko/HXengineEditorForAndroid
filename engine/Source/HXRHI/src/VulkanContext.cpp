#include "HXRHI/VulkanContext.h"
#include "HXRHI/Swapchain.h"
#include "HXCore/Log.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

namespace hx {
namespace {

VKAPI_ATTR VkBool32 VKAPI_CALL DebugCallback(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                             VkDebugUtilsMessageTypeFlagsEXT /*types*/,
                                             const VkDebugUtilsMessengerCallbackDataEXT* data, void* /*user*/) {
    if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
        HX_LOG_ERROR("[Vulkan 校验] %s", data->pMessage);
    } else if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        HX_LOG_WARN("[Vulkan 校验] %s", data->pMessage);
    } else {
        HX_LOG_INFO("[Vulkan 校验] %s", data->pMessage);
    }
    return VK_FALSE;
}

VKAPI_ATTR VkResult VKAPI_CALL CreateDebugUtilsMessengerEXT(
    VkInstance instance, const VkDebugUtilsMessengerCreateInfoEXT* createInfo,
    const VkAllocationCallbacks* allocator, VkDebugUtilsMessengerEXT* messenger) {
    auto func = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
        vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
    return func ? func(instance, createInfo, allocator, messenger) : VK_ERROR_EXTENSION_NOT_PRESENT;
}

VKAPI_ATTR void VKAPI_CALL DestroyDebugUtilsMessengerEXT(VkInstance instance, VkDebugUtilsMessengerEXT messenger,
                                                         const VkAllocationCallbacks* allocator) {
    auto func = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
        vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
    if (func) func(instance, messenger, allocator);
}

bool HasExtension(const std::vector<VkExtensionProperties>& extensions, const char* name) {
    for (const auto& extension : extensions) {
        if (std::strcmp(extension.extensionName, name) == 0) return true;
    }
    return false;
}

bool HasLayer(const std::vector<VkLayerProperties>& layers, const char* name) {
    for (const auto& layer : layers) {
        if (std::strcmp(layer.layerName, name) == 0) return true;
    }
    return false;
}

uint32_t DeviceScore(const VkPhysicalDeviceProperties& properties) {
    uint32_t score = 0;
    switch (properties.deviceType) {
        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: score = 1000; break;
        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: score = 700; break;
        case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: score = 400; break;
        case VK_PHYSICAL_DEVICE_TYPE_CPU: score = 100; break;
        default: score = 50; break;
    }
    return score + ApiVersionMinor(properties.apiVersion) * 10;
}

} // namespace

std::string ApiVersionString(uint32_t version) {
    char buffer[32] = {};
    std::snprintf(buffer, sizeof(buffer), "%u.%u.%u", ApiVersionMajor(version), ApiVersionMinor(version),
                  ApiVersionPatch(version));
    return buffer;
}

const char* VkResultName(VkResult result) {
    switch (result) {
        case VK_SUCCESS: return "VK_SUCCESS";
        case VK_NOT_READY: return "VK_NOT_READY";
        case VK_TIMEOUT: return "VK_TIMEOUT";
        case VK_EVENT_SET: return "VK_EVENT_SET";
        case VK_EVENT_RESET: return "VK_EVENT_RESET";
        case VK_INCOMPLETE: return "VK_INCOMPLETE";
        case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
        case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
        case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
        case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
        case VK_ERROR_MEMORY_MAP_FAILED: return "VK_ERROR_MEMORY_MAP_FAILED";
        case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
        case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
        case VK_ERROR_FEATURE_NOT_PRESENT: return "VK_ERROR_FEATURE_NOT_PRESENT";
        case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
        case VK_ERROR_TOO_MANY_OBJECTS: return "VK_ERROR_TOO_MANY_OBJECTS";
        case VK_ERROR_FORMAT_NOT_SUPPORTED: return "VK_ERROR_FORMAT_NOT_SUPPORTED";
        case VK_ERROR_FRAGMENTED_POOL: return "VK_ERROR_FRAGMENTED_POOL";
        case VK_ERROR_OUT_OF_POOL_MEMORY: return "VK_ERROR_OUT_OF_POOL_MEMORY";
        case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR";
        case VK_ERROR_NATIVE_WINDOW_IN_USE_KHR: return "VK_ERROR_NATIVE_WINDOW_IN_USE_KHR";
        case VK_SUBOPTIMAL_KHR: return "VK_SUBOPTIMAL_KHR";
        case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR";
        case VK_ERROR_INCOMPATIBLE_DISPLAY_KHR: return "VK_ERROR_INCOMPATIBLE_DISPLAY_KHR";
        default: return "VK_ERROR_UNKNOWN";
    }
}

void ThrowVulkan(VkResult result, const char* expression, const char* file, int line) {
    HX_LOG_ERROR("Vulkan 错误 %s（%d），位置 %s:%d：%s", VkResultName(result), static_cast<int>(result), file, line,
                 expression);
    throw std::runtime_error(std::string("Vulkan call failed: ") + expression + " (" + VkResultName(result) + ")");
}

VulkanContext::~VulkanContext() { Shutdown(); }

bool VulkanContext::Init(const RHIInitInfo& info) {
    m_requestedApiVersion = info.ApiVersion;
    m_validation = info.EnableValidation;

    if (!CreateInstance(info)) return false;
    if (!CreateSurface(info.NativeWindow)) return false;
    if (!PickPhysicalDevice()) return false;
    if (!CreateDevice()) return false;

    CreateFrameData(info.FramesInFlight);
    m_initialized = true;

    HX_LOG_INFO("Vulkan 已就绪：%s | 接口 %s（请求 %s）| %s", m_deviceName.c_str(),
                ApiVersionString(m_apiVersion).c_str(), ApiVersionString(m_requestedApiVersion).c_str(),
                m_validation ? "validation ON" : "validation OFF");
    return true;
}

bool VulkanContext::CreateInstance(const RHIInitInfo& info) {
    uint32_t loaderVersion = VK_API_VERSION_1_0;
    auto enumerateVersion =
        reinterpret_cast<PFN_vkEnumerateInstanceVersion>(vkGetInstanceProcAddr(nullptr, "vkEnumerateInstanceVersion"));
    if (enumerateVersion) {
        HX_VK_CHECK(enumerateVersion(&loaderVersion));
    }

    uint32_t apiVersion = info.ApiVersion;
    if (apiVersion > loaderVersion) {
        HX_LOG_WARN("请求的 Vulkan %s 高于加载器版本（%s），已自动降低。",
                    ApiVersionString(info.ApiVersion).c_str(), ApiVersionString(loaderVersion).c_str());
        apiVersion = loaderVersion;
    }

    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = info.AppName.c_str();
    appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.pEngineName = "HXEngine";
    appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.apiVersion = apiVersion;

    std::vector<const char*> extensions = {VK_KHR_SURFACE_EXTENSION_NAME};
#if HX_PLATFORM_WINDOWS
    extensions.push_back(VK_KHR_WIN32_SURFACE_EXTENSION_NAME);
#elif HX_PLATFORM_ANDROID
    extensions.push_back(VK_KHR_ANDROID_SURFACE_EXTENSION_NAME);
#endif

    std::vector<VkExtensionProperties> availableExtensions;
    {
        uint32_t count = 0;
        vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr);
        availableExtensions.resize(count);
        vkEnumerateInstanceExtensionProperties(nullptr, &count, availableExtensions.data());
    }

    std::vector<const char*> layers;
    if (m_validation) {
        std::vector<VkLayerProperties> availableLayers;
        uint32_t count = 0;
        vkEnumerateInstanceLayerProperties(&count, nullptr);
        availableLayers.resize(count);
        vkEnumerateInstanceLayerProperties(&count, availableLayers.data());

        if (HasLayer(availableLayers, "VK_LAYER_KHRONOS_validation")) {
            layers.push_back("VK_LAYER_KHRONOS_validation");
        } else {
            HX_LOG_WARN("未安装 VK_LAYER_KHRONOS_validation，校验层已禁用。");
            m_validation = false;
        }
        if (HasExtension(availableExtensions, VK_EXT_DEBUG_UTILS_EXTENSION_NAME)) {
            extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        } else {
            HX_LOG_WARN("VK_EXT_debug_utils 不可用，调试信息将受限。");
        }
    }

    VkInstanceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    createInfo.pApplicationInfo = &appInfo;
    createInfo.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    createInfo.ppEnabledExtensionNames = extensions.data();
    createInfo.enabledLayerCount = static_cast<uint32_t>(layers.size());
    createInfo.ppEnabledLayerNames = layers.data();
    HX_VK_CHECK(vkCreateInstance(&createInfo, nullptr, &Instance));

    m_apiVersion = apiVersion;

    if (m_validation) {
        VkDebugUtilsMessengerCreateInfoEXT messengerInfo{};
        messengerInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
        messengerInfo.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                                        VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        messengerInfo.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                                    VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                                    VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        messengerInfo.pfnUserCallback = DebugCallback;
        HX_VK_CHECK(CreateDebugUtilsMessengerEXT(Instance, &messengerInfo, nullptr, &DebugMessenger));
    }
    return true;
}

bool VulkanContext::CreateSurface(void* nativeWindow) {
    if (!nativeWindow) {
        HX_LOG_ERROR("没有原生窗口句柄，无法创建 Vulkan 表面。");
        return false;
    }
#if HX_PLATFORM_WINDOWS
    VkWin32SurfaceCreateInfoKHR createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
    createInfo.hinstance = GetModuleHandleW(nullptr);
    createInfo.hwnd = reinterpret_cast<HWND>(nativeWindow);
    HX_VK_CHECK(vkCreateWin32SurfaceKHR(Instance, &createInfo, nullptr, &Surface));
#elif HX_PLATFORM_ANDROID
    VkAndroidSurfaceCreateInfoKHR createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR;
    createInfo.window = reinterpret_cast<ANativeWindow*>(nativeWindow);
    HX_VK_CHECK(vkCreateAndroidSurfaceKHR(Instance, &createInfo, nullptr, &Surface));
#else
    HX_LOG_ERROR("当前平台不支持创建 Vulkan 表面。");
    return false;
#endif
    return true;
}

bool VulkanContext::PickPhysicalDevice() {
    uint32_t deviceCount = 0;
    HX_VK_CHECK(vkEnumeratePhysicalDevices(Instance, &deviceCount, nullptr));
    if (deviceCount == 0) {
        HX_LOG_ERROR("未找到支持 Vulkan 的物理设备。");
        return false;
    }
    std::vector<VkPhysicalDevice> devices(deviceCount);
    HX_VK_CHECK(vkEnumeratePhysicalDevices(Instance, &deviceCount, devices.data()));

    VkPhysicalDevice best = VK_NULL_HANDLE;
    uint32_t bestScore = 0;
    uint32_t bestQueue = 0;

    for (uint32_t deviceIndex = 0; deviceIndex < deviceCount; ++deviceIndex) {
        VkPhysicalDevice device = devices[deviceIndex];
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(device, &properties);

        uint32_t extensionCount = 0;
        vkEnumerateDeviceExtensionProperties(device, nullptr, &extensionCount, nullptr);
        std::vector<VkExtensionProperties> deviceExtensions(extensionCount);
        vkEnumerateDeviceExtensionProperties(device, nullptr, &extensionCount, deviceExtensions.data());
        if (!HasExtension(deviceExtensions, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) continue;

        uint32_t queueFamilyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(device, &queueFamilyCount, nullptr);
        std::vector<VkQueueFamilyProperties> families(queueFamilyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(device, &queueFamilyCount, families.data());

        int graphicsFamily = -1;
        for (uint32_t i = 0; i < queueFamilyCount; ++i) {
            VkBool32 presentSupport = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(device, i, Surface, &presentSupport);
            if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && presentSupport) {
                graphicsFamily = static_cast<int>(i);
                break;
            }
        }
        if (graphicsFamily < 0) continue;

        const uint32_t score = DeviceScore(properties);
        HX_LOG_INFO("Vulkan 设备 [%u]：%s | 接口 %s | 评分 %u", deviceIndex, properties.deviceName,
                    ApiVersionString(properties.apiVersion).c_str(), score);
        if (score > bestScore) {
            bestScore = score;
            best = device;
            bestQueue = static_cast<uint32_t>(graphicsFamily);
        }
    }

    if (!best) {
        HX_LOG_ERROR("没有同时支持图形与呈现的 Vulkan 设备。");
        return false;
    }

    PhysicalDevice = best;
    GraphicsQueueFamily = bestQueue;
    vkGetPhysicalDeviceProperties(PhysicalDevice, &Properties);
    vkGetPhysicalDeviceMemoryProperties(PhysicalDevice, &MemoryProperties);
    m_deviceName = Properties.deviceName;

    if (m_apiVersion > Properties.apiVersion) {
        HX_LOG_WARN("设备仅支持 Vulkan %s，低于请求的 %s，使用 %s。",
                    ApiVersionString(Properties.apiVersion).c_str(), ApiVersionString(m_apiVersion).c_str(),
                    ApiVersionString(Properties.apiVersion).c_str());
        m_apiVersion = Properties.apiVersion;
    }
    return true;
}

bool VulkanContext::CreateDevice() {
    const float priority = 1.0f;
    VkDeviceQueueCreateInfo queueInfo{};
    queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queueInfo.queueFamilyIndex = GraphicsQueueFamily;
    queueInfo.queueCount = 1;
    queueInfo.pQueuePriorities = &priority;

    const char* extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    VkPhysicalDeviceFeatures features{};
    features.samplerAnisotropy = VK_FALSE;
    features.fillModeNonSolid = VK_FALSE;

    VkDeviceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    createInfo.queueCreateInfoCount = 1;
    createInfo.pQueueCreateInfos = &queueInfo;
    createInfo.enabledExtensionCount = 1;
    createInfo.ppEnabledExtensionNames = extensions;
    createInfo.pEnabledFeatures = &features;
    HX_VK_CHECK(vkCreateDevice(PhysicalDevice, &createInfo, nullptr, &Device));

    vkGetDeviceQueue(Device, GraphicsQueueFamily, 0, &GraphicsQueue);
    return true;
}

void VulkanContext::CreateFrameData(uint32_t framesInFlight) {
    framesInFlight = std::clamp(framesInFlight, 1u, 3u);

    VkCommandPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    poolInfo.queueFamilyIndex = GraphicsQueueFamily;
    HX_VK_CHECK(vkCreateCommandPool(Device, &poolInfo, nullptr, &CommandPool));

    m_frames.resize(framesInFlight);
    std::vector<VkCommandBuffer> commandBuffers(framesInFlight);
    VkCommandBufferAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocInfo.commandPool = CommandPool;
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocInfo.commandBufferCount = framesInFlight;
    HX_VK_CHECK(vkAllocateCommandBuffers(Device, &allocInfo, commandBuffers.data()));

    VkSemaphoreCreateInfo semaphoreInfo{};
    semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    VkFenceCreateInfo fenceInfo{};
    fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    for (uint32_t i = 0; i < framesInFlight; ++i) {
        m_frames[i].CommandBuffer = commandBuffers[i];
        HX_VK_CHECK(vkCreateSemaphore(Device, &semaphoreInfo, nullptr, &m_frames[i].ImageAvailable));
        HX_VK_CHECK(vkCreateFence(Device, &fenceInfo, nullptr, &m_frames[i].InFlight));
    }

    HX_LOG_INFO("并行帧数：%u", framesInFlight);
}

void VulkanContext::CreatePresentSemaphores(uint32_t imageCount) {
    DestroyPresentSemaphores();
    m_presentSemaphores.resize(imageCount, VK_NULL_HANDLE);
    VkSemaphoreCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    for (auto& semaphore : m_presentSemaphores) {
        HX_VK_CHECK(vkCreateSemaphore(Device, &info, nullptr, &semaphore));
    }
}

void VulkanContext::DestroyPresentSemaphores() {
    for (VkSemaphore semaphore : m_presentSemaphores) {
        if (semaphore) vkDestroySemaphore(Device, semaphore, nullptr);
    }
    m_presentSemaphores.clear();
}

void VulkanContext::OnSwapchainCreated(uint32_t imageCount) {
    if (imageCount == 0) return;
    CreatePresentSemaphores(imageCount);
    HX_LOG_INFO("交换链图像：%u 张", imageCount);
}

bool VulkanContext::BeginFrame(Swapchain& swapchain, uint32_t& imageIndex, VkCommandBuffer& commandBuffer) {
    if (!m_initialized || m_frames.empty()) return false;

    FrameData& frame = m_frames[m_frameIndex];
    HX_VK_CHECK(vkWaitForFences(Device, 1, &frame.InFlight, VK_TRUE, UINT64_MAX));

    VkResult result =
        vkAcquireNextImageKHR(Device, swapchain.Handle(), UINT64_MAX, frame.ImageAvailable, VK_NULL_HANDLE, &imageIndex);
    if (result == VK_ERROR_OUT_OF_DATE_KHR) {
        return false;
    }
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
        HX_VK_CHECK(result);
    }

    HX_VK_CHECK(vkResetFences(Device, 1, &frame.InFlight));
    HX_VK_CHECK(vkResetCommandBuffer(frame.CommandBuffer, 0));

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    HX_VK_CHECK(vkBeginCommandBuffer(frame.CommandBuffer, &beginInfo));

    commandBuffer = frame.CommandBuffer;
    m_pendingImage = imageIndex;
    m_pendingSwapchain = swapchain.Handle();
    return true;
}

bool VulkanContext::EndFrame(VkCommandBuffer commandBuffer, uint32_t imageIndex) {
    HX_VK_CHECK(vkEndCommandBuffer(commandBuffer));

    FrameData& frame = m_frames[m_frameIndex];
    VkSemaphore waitSemaphore = frame.ImageAvailable;
    VkSemaphore signalSemaphore = m_presentSemaphores[imageIndex];

    VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.waitSemaphoreCount = 1;
    submitInfo.pWaitSemaphores = &waitSemaphore;
    submitInfo.pWaitDstStageMask = &waitStage;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &commandBuffer;
    submitInfo.signalSemaphoreCount = 1;
    submitInfo.pSignalSemaphores = &signalSemaphore;
    HX_VK_CHECK(vkQueueSubmit(GraphicsQueue, 1, &submitInfo, frame.InFlight));

    VkPresentInfoKHR presentInfo{};
    presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    presentInfo.waitSemaphoreCount = 1;
    presentInfo.pWaitSemaphores = &signalSemaphore;
    presentInfo.swapchainCount = 1;
    presentInfo.pSwapchains = &m_pendingSwapchain;
    presentInfo.pImageIndices = &imageIndex;

    const VkResult presentResult = vkQueuePresentKHR(GraphicsQueue, &presentInfo);
    m_pendingSwapchain = VK_NULL_HANDLE;
    m_frameIndex = (m_frameIndex + 1) % static_cast<uint32_t>(m_frames.size());

    if (presentResult == VK_ERROR_OUT_OF_DATE_KHR || presentResult == VK_SUBOPTIMAL_KHR) {
        return false;
    }
    HX_VK_CHECK(presentResult);
    return true;
}

void VulkanContext::WaitIdle() {
    if (Device) vkDeviceWaitIdle(Device);
}

void VulkanContext::Shutdown() {
    if (!m_initialized && !Device) return;
    if (Device) vkDeviceWaitIdle(Device);

    DestroyPresentSemaphores();

    for (auto& frame : m_frames) {
        if (frame.InFlight) vkDestroyFence(Device, frame.InFlight, nullptr);
        if (frame.ImageAvailable) vkDestroySemaphore(Device, frame.ImageAvailable, nullptr);
        frame = {};
    }
    m_frames.clear();

    if (CommandPool) {
        vkDestroyCommandPool(Device, CommandPool, nullptr);
        CommandPool = VK_NULL_HANDLE;
    }
    if (Device) {
        vkDestroyDevice(Device, nullptr);
        Device = VK_NULL_HANDLE;
    }
    if (DebugMessenger) {
        DestroyDebugUtilsMessengerEXT(Instance, DebugMessenger, nullptr);
        DebugMessenger = VK_NULL_HANDLE;
    }
    if (Surface) {
        vkDestroySurfaceKHR(Instance, Surface, nullptr);
        Surface = VK_NULL_HANDLE;
    }
    if (Instance) {
        vkDestroyInstance(Instance, nullptr);
        Instance = VK_NULL_HANDLE;
    }
    m_initialized = false;
}

} // namespace hx
