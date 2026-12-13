#include "HXRuntime/EngineContext.h"
#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"
#include "HXCore/ResourcePacks.h"
#include "HXRender/RenderUtils.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace hx {

bool EngineContext::Init(const EngineConfig& config, Window* window) {
    Config = config;
    WindowPtr = window;
    if (!window) {
        HX_LOG_ERROR("EngineContext 初始化需要一个窗口。");
        return false;
    }

    RHIInitInfo rhi;
    rhi.AppName = config.AppName;
    rhi.ApiVersion = ToVulkanApiVersion(config.Vulkan);
    rhi.NativeWindow = window->NativeHandle();
    rhi.EnableValidation = config.Validation;
    rhi.Width = window->Width();
    rhi.Height = window->Height();
    rhi.FramesInFlight = config.FramesInFlight;

    if (!Device.Init(rhi)) return false;
    if (!Swapchain.Init(Device, window->Width(), window->Height(), config.VSync)) return false;

    Renderer.Init(Device, Swapchain.SceneRenderPass(), Swapchain.ColorFormat(), Swapchain.DepthFormat(),
                  Device.FramesInFlight());
    if (!Sprites.Init(Device, Swapchain.SceneRenderPass())) {
        HX_LOG_WARN("2D 精灵渲染器初始化失败，HUD 已禁用。");
    }

    std::string projectPath = config.ProjectPath;
    if (projectPath.empty()) {
        std::string mountedRoot;
        if (ResourcePacks::Mount(FileSystem::ExecutableDir(), mountedRoot)) {
            projectPath = FileSystem::Join(mountedRoot, "main.hxproj");
        } else {
            projectPath = Project::FindDefault();
        }
    }
    if (!projectPath.empty() && CurrentProject.Load(projectPath)) {
        Scenes.SetProjectRoot(CurrentProject.Root);
        Assets.Load(CurrentProject);
        if (!config.DemoMode && !Scenes.LoadOrCreate(config.EditorMode)) {
            HX_LOG_WARN("项目场景加载失败，创建游戏默认场景。");
            Scenes.CreateGameDefault();
        }
    } else if (config.DemoMode) {
        Scenes.CreateEditorDemo();
    } else if (!Scenes.LoadOrCreate(config.EditorMode)) {
        HX_LOG_WARN("场景初始化失败，创建游戏默认场景。");
        Scenes.CreateGameDefault();
    }
    Renderer.SetAssetRoot(CurrentProject.IsLoaded() && CurrentProject.Root != "." ? CurrentProject.Root : "");

    Touch.Configure(Config);
    Touch.SetViewport(window->Width(), window->Height());

    TexturePixels circle;
    circle.Width = 64;
    circle.Height = 64;
    circle.RGBA.resize(static_cast<size_t>(circle.Width) * circle.Height * 4);
    for (uint32_t y = 0; y < circle.Height; ++y) {
        for (uint32_t x = 0; x < circle.Width; ++x) {
            const float nx = (static_cast<float>(x) + 0.5f) / circle.Width * 2.0f - 1.0f;
            const float ny = (static_cast<float>(y) + 0.5f) / circle.Height * 2.0f - 1.0f;
            const float d = std::sqrt(nx * nx + ny * ny);
            const float a = std::clamp((1.0f - d) / 0.06f, 0.0f, 1.0f);
            const size_t i = (static_cast<size_t>(y) * circle.Width + x) * 4;
            circle.RGBA[i + 0] = 255;
            circle.RGBA[i + 1] = 255;
            circle.RGBA[i + 2] = 255;
            circle.RGBA[i + 3] = static_cast<uint8_t>(a * 255.0f);
        }
    }
    if (!TouchCircle.Create(Device, circle)) {
        HX_LOG_WARN("触控圆环纹理创建失败，使用方块代替。");
    }

    for (Scene& scene : Scenes.Scenes) {
        scene.ViewCamera.FovYDegrees = config.FovYDegrees;
        scene.ViewCamera.NearZ = config.NearZ;
        scene.ViewCamera.FarZ = config.FarZ;
        scene.ViewCamera.Aspect = static_cast<float>(window->Width()) / static_cast<float>(window->Height());
        if (scene.Is2D) scene.Set2DMode(true);
    }

    m_initialized = true;
    return true;
}

bool EngineContext::LoadProject(const std::string& projectFile) {
    if (projectFile.empty()) return false;
    Project project;
    if (!project.Load(projectFile)) return false;
    if (!Assets.Load(project)) {
        HX_LOG_WARN("项目没有资源清单，资源面板将为空：%s", projectFile.c_str());
    }
    Scenes.SetProjectRoot(project.Root);
    Renderer.ClearAssetCaches();
    Renderer.SetAssetRoot(project.Root == "." ? "" : project.Root);
    Video.Clear(Device);
    Cutscene.Stop(Video);
    if (!Scenes.LoadOrCreate(true)) {
        HX_LOG_WARN("项目场景加载失败，使用游戏默认场景。");
        Scenes.CreateGameDefault();
    }
    CurrentProject = project;
    Config.ProjectPath = project.File;
    for (Scene& scene : Scenes.Scenes) {
        scene.ViewCamera.FovYDegrees = Config.FovYDegrees;
        scene.ViewCamera.NearZ = Config.NearZ;
        scene.ViewCamera.FarZ = Config.FarZ;
        scene.ViewCamera.Aspect = Swapchain.Extent().width == 0
                                       ? 16.0f / 9.0f
                                       : static_cast<float>(Swapchain.Extent().width) /
                                             static_cast<float>(Swapchain.Extent().height);
    }
    HX_LOG_INFO("项目已加载：%s | 场景 %u 个 | 资源 %u 项", project.Name.c_str(),
                static_cast<unsigned>(Scenes.Scenes.size()), static_cast<unsigned>(Assets.Entries().size()));
    return true;
}

void EngineContext::Shutdown() {
    if (!m_initialized) return;
    Device.WaitIdle();
    TouchCircle.Destroy(Device);
    Sprites.Shutdown();
    Renderer.Shutdown();
    Swapchain.Shutdown();
    Device.Shutdown();
    m_initialized = false;
}

bool EngineContext::RecreateSwapchain(uint32_t width, uint32_t height) {
    if (!m_initialized || width == 0 || height == 0) return false;
    Touch.SetViewport(width, height);
    if (width == Swapchain.Extent().width && height == Swapchain.Extent().height) {
        return true;
    }

    const VkFormat oldColor = Swapchain.ColorFormat();
    const VkFormat oldDepth = Swapchain.DepthFormat();

    Device.WaitIdle();
    if (!Swapchain.Recreate(Device, width, height, Config.VSync)) return false;

    if (Swapchain.ColorFormat() != oldColor || Swapchain.DepthFormat() != oldDepth) {
        Renderer.Shutdown();
        Renderer.Init(Device, Swapchain.SceneRenderPass(), Swapchain.ColorFormat(), Swapchain.DepthFormat(),
                      Device.FramesInFlight());
    }

    Scenes.Current().ViewCamera.Aspect = static_cast<float>(width) / static_cast<float>(height);
    HX_LOG_INFO("交换链已重建：%ux%u", width, height);
    return true;
}

void EngineContext::RenderFrame(VkCommandBuffer commandBuffer, uint32_t imageIndex, VkExtent2D extent) {
    if (!m_initialized || extent.width == 0 || extent.height == 0) return;

    Scene& scene = Scenes.Current();
    scene.ViewCamera.Aspect = static_cast<float>(extent.width) / static_cast<float>(extent.height);

    const Vec4 clearColor{0.055f, 0.062f, 0.078f, 1.0f};
    BeginSceneRenderPass(commandBuffer, Swapchain.SceneRenderPass(), Swapchain.SceneFramebuffer(imageIndex), extent,
                         clearColor);

    Renderer.UpdateFrame(Device, Device.FrameIndex(), scene.ViewCamera, scene);
    Renderer.RenderScene(commandBuffer, scene, extent, Device.FrameIndex());
    if (Cutscene.Active()) {
        Cutscene.Draw(Sprites, commandBuffer, extent.width, extent.height);
    } else {
        Video.Draw(Sprites, commandBuffer, extent.width, extent.height);
    }
    if (!Cutscene.Active() && !Video.IsVisible()) DrawHud(commandBuffer, extent);

    vkCmdEndRenderPass(commandBuffer);
}

void EngineContext::DrawHud(VkCommandBuffer commandBuffer, VkExtent2D extent) {
    if (!Config.ShowHud || extent.width == 0 || extent.height == 0) return;

    const float centerX = static_cast<float>(extent.width) * 0.5f;
    const float centerY = static_cast<float>(extent.height) * 0.5f;
    std::vector<Sprite> sprites;
    sprites.push_back({centerX - 10.0f, centerY - 1.0f, 20.0f, 2.0f, {1.0f, 1.0f, 1.0f, 0.45f}});
    sprites.push_back({centerX - 1.0f, centerY - 10.0f, 2.0f, 20.0f, {1.0f, 1.0f, 1.0f, 0.45f}});
#if HX_PLATFORM_ANDROID
    Touch.AppendSprites(sprites, extent.width, extent.height, TouchCircle.IsValid() ? &TouchCircle : nullptr);
#endif
    Sprites.Render(commandBuffer, extent.width, extent.height, sprites);
}

} // namespace hx
