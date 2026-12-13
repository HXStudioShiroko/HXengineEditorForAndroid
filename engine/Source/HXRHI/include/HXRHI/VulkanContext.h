#pragma once

#include "HXRHI/VulkanCommon.h"

#include <cstdint>
#include <string>
#include <vector>

namespace hx {

class Swapchain;

struct RHIInitInfo {
    std::string AppName = "HXEngine";
    uint32_t ApiVersion = HX_DEFAULT_VULKAN_VERSION;
    void* NativeWindow = nullptr;
    bool EnableValidation = false;
    uint32_t Width = 1600;
    uint32_t Height = 900;
    uint32_t FramesInFlight = 2;
};

class VulkanContext {
public:
    struct FrameData {
        VkCommandBuffer CommandBuffer = VK_NULL_HANDLE;
        VkSemaphore ImageAvailable = VK_NULL_HANDLE;
        VkFence InFlight = VK_NULL_HANDLE;
    };

    VulkanContext() = default;
    ~VulkanContext();

    VulkanContext(const VulkanContext&) = delete;
    VulkanContext& operator=(const VulkanContext&) = delete;

    bool Init(const RHIInitInfo& info);
    void Shutdown();

    bool BeginFrame(Swapchain& swapchain, uint32_t& imageIndex, VkCommandBuffer& commandBuffer);
    bool EndFrame(VkCommandBuffer commandBuffer, uint32_t imageIndex);

    void WaitIdle();
    void OnSwapchainCreated(uint32_t imageCount);

    VkInstance Instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT DebugMessenger = VK_NULL_HANDLE;
    VkSurfaceKHR Surface = VK_NULL_HANDLE;
    VkPhysicalDevice PhysicalDevice = VK_NULL_HANDLE;
    VkDevice Device = VK_NULL_HANDLE;
    VkQueue GraphicsQueue = VK_NULL_HANDLE;
    uint32_t GraphicsQueueFamily = 0;
    VkCommandPool CommandPool = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties Properties{};
    VkPhysicalDeviceMemoryProperties MemoryProperties{};

    uint32_t ApiVersion() const { return m_apiVersion; }
    uint32_t RequestedApiVersion() const { return m_requestedApiVersion; }
    bool ValidationEnabled() const { return m_validation; }
    const std::string& DeviceName() const { return m_deviceName; }
    uint32_t FrameIndex() const { return m_frameIndex; }
    uint32_t FramesInFlight() const { return static_cast<uint32_t>(m_frames.size()); }

private:
    bool CreateInstance(const RHIInitInfo& info);
    bool CreateSurface(void* nativeWindow);
    bool PickPhysicalDevice();
    bool CreateDevice();
    void CreateFrameData(uint32_t framesInFlight);
    void DestroyFrameData();
    void CreatePresentSemaphores(uint32_t imageCount);
    void DestroyPresentSemaphores();

    uint32_t m_requestedApiVersion = HX_DEFAULT_VULKAN_VERSION;
    uint32_t m_apiVersion = HX_DEFAULT_VULKAN_VERSION;
    bool m_validation = false;
    std::string m_deviceName;
    std::vector<FrameData> m_frames;
    std::vector<VkSemaphore> m_presentSemaphores;
    uint32_t m_frameIndex = 0;
    uint32_t m_pendingImage = 0;
    VkSwapchainKHR m_pendingSwapchain = VK_NULL_HANDLE;
    bool m_initialized = false;
};

} // namespace hx
