#pragma once

#include "HXCore/Config.h"
#include "HXCore/AssetDatabase.h"
#include "HXCore/Project.h"
#include "HXCore/Window.h"
#include "HXRHI/Swapchain.h"
#include "HXRHI/Texture2D.h"
#include "HXRHI/VulkanContext.h"
#include "HXRender/ForwardRenderer.h"
#include "HXRender/SceneManager.h"
#include "HXRender/SpriteRenderer.h"
#include "HXRuntime/CutscenePlayer.h"
#include "HXRuntime/TouchOverlay.h"
#include "HXRuntime/VideoPlayer.h"

namespace hx {

class EngineContext {
public:
    bool Init(const EngineConfig& config, Window* window);
    void Shutdown();

    bool RecreateSwapchain(uint32_t width, uint32_t height);
    void RenderFrame(VkCommandBuffer commandBuffer, uint32_t imageIndex, VkExtent2D extent);
    void DrawHud(VkCommandBuffer commandBuffer, VkExtent2D extent);
    bool LoadProject(const std::string& projectFile);

    bool IsInitialized() const { return m_initialized; }

    EngineConfig Config;
    Window* WindowPtr = nullptr;
    VulkanContext Device;
    Swapchain Swapchain;
    ForwardRenderer Renderer;
    SpriteRenderer Sprites;
    SceneManager Scenes;
    Project CurrentProject;
    AssetDatabase Assets;
    VideoPlayer Video;
    CutscenePlayer Cutscene;
    TouchOverlay Touch;
    Texture2D TouchCircle;

private:
    bool m_initialized = false;
};

} // namespace hx
