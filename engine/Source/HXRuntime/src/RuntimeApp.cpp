#include "HXRuntime/RuntimeApp.h"
#include "HXRHI/Screenshot.h"
#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <thread>
#include <chrono>

namespace hx {
namespace {

// Windows virtual-key codes also used by the window input layer.
constexpr int kKeyTab = 0x09;
constexpr int kKeyShift = 0x10;
constexpr int kKeyW = 0x57;
constexpr int kKeyA = 0x41;
constexpr int kKeyS = 0x53;
constexpr int kKeyD = 0x44;
constexpr int kKeyQ = 0x51;
constexpr int kKeyE = 0x45;

bool HitTest2D(const Scene& scene, const Entity& entity, float mouseX, float mouseY, uint32_t width,
               uint32_t height) {
    if (!scene.Is2D || width == 0 || height == 0) return false;
    const float viewHeight = std::max(0.5f, scene.OrthoHeight);
    const float viewWidth = viewHeight * static_cast<float>(width) / static_cast<float>(height);
    const float worldX = -viewWidth * 0.5f + (mouseX / static_cast<float>(width)) * viewWidth;
    const float worldY = viewHeight * 0.5f - (mouseY / static_cast<float>(height)) * viewHeight;
    const float halfW = std::abs(entity.Scale.x) * 0.5f;
    const float halfH = std::abs(entity.Scale.y) * 0.5f;
    return worldX >= entity.Position.x - halfW && worldX <= entity.Position.x + halfW &&
           worldY >= entity.Position.y - halfH && worldY <= entity.Position.y + halfH;
}

std::string ResolvePath(const std::string& path) {
    if (path.empty()) return path;
    const std::filesystem::path fsPath = std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(path.data()), path.size()));
    if (fsPath.is_absolute()) return path;
    return FileSystem::Join(FileSystem::ExecutableDir(), path);
}

} // namespace

bool RuntimeApp::Init(Window* window, const EngineConfig& config) {
    m_window = window;
    if (!m_context.Init(config, window)) return false;
    if (config.StartScene > 0 && config.StartScene < static_cast<int>(m_context.Scenes.Scenes.size())) {
        m_context.Scenes.SwitchTo(config.StartScene);
    }
    m_timer.Reset();
    m_running = true;
    m_frames = 0;
    m_screenshotDone = false;
    m_fps = 0.0f;

    OnSceneChanged();
    HX_LOG_INFO("运行时已启动：%s | 场景 %u 个 | Vulkan %s",
                m_context.Device.DeviceName().c_str(),
                static_cast<unsigned>(m_context.Scenes.Scenes.size()), ToString(config.Vulkan));
    return true;
}

void RuntimeApp::UpdateGameCamera(Scene& scene, float deltaSeconds) {
    if (!scene.CameraControlled || !m_window || scene.Is2D) return;
    Camera& camera = scene.ViewCamera;
    if (!camera.Free) camera.SetFree(camera.Position(), camera.LookTarget());

    const InputState& input = m_window->Input();
    if (input.MouseDown[1]) {
        camera.FreeLook(-input.MouseDeltaX * scene.CameraLookSensitivity,
                        -input.MouseDeltaY * scene.CameraLookSensitivity);
    }

    const Vec3 forward = camera.Forward();
    Vec3 right = Normalize(Cross(forward, Vec3{0.0f, 1.0f, 0.0f}));
    if (Length(right) < 1e-5f) right = Vec3{1.0f, 0.0f, 0.0f};
    const Vec3 up = Cross(right, forward);

    if (scene.CameraPhysics) {
        Vec3 move{};
        const Vec3 flatForward = Normalize(Vec3{forward.x, 0.0f, forward.z});
        if (input.KeyDown[kKeyW]) move += flatForward;
        if (input.KeyDown[kKeyS]) move -= flatForward;
        if (input.KeyDown[kKeyD]) move += right;
        if (input.KeyDown[kKeyA]) move -= right;
        if (Length(move) > 1e-5f) move = Normalize(move);
        const float speed = scene.CameraMoveSpeed * (input.KeyDown[kKeyShift] ? 1.8f : 1.0f);
        m_cameraVelocity.x = move.x * speed;
        m_cameraVelocity.z = move.z * speed;
        m_cameraVelocity.y += scene.CameraGravity * deltaSeconds;
        if (m_cameraGrounded && input.KeyPressed[0x20]) {
            m_cameraVelocity.y = scene.CameraJumpSpeed;
            m_cameraGrounded = false;
        }

        camera.FreeEye += m_cameraVelocity * deltaSeconds;
        camera.FreeTarget = camera.FreeEye + forward * 10.0f;
        m_cameraGrounded = false;

        // Ground plane at y=0 (feet position).
        if (camera.FreeEye.y - scene.CameraHeight < 0.0f) {
            camera.FreeEye.y = scene.CameraHeight;
            if (m_cameraVelocity.y < 0.0f) m_cameraVelocity.y = 0.0f;
            m_cameraGrounded = true;
        }

        // Static AABB colliders can block the player camera.
        const Vec3 half{std::max(0.05f, scene.CameraRadius), std::max(0.1f, scene.CameraHeight * 0.5f),
                        std::max(0.05f, scene.CameraRadius)};
        for (const Entity& entity : scene.Entities) {
            if (!entity.Collision || entity.Physics || entity.Terrain.Enabled) continue;
            const Vec3 entityHalf{std::abs(entity.ColliderSize.x * entity.Scale.x) * 0.5f,
                                  std::abs(entity.ColliderSize.y * entity.Scale.y) * 0.5f,
                                  std::abs(entity.ColliderSize.z * entity.Scale.z) * 0.5f};
            const Vec3 cameraCenter{camera.FreeEye.x, camera.FreeEye.y - scene.CameraHeight * 0.5f,
                                    camera.FreeEye.z};
            const Vec3 delta = cameraCenter - entity.Position;
            const Vec3 overlap{half.x + entityHalf.x - std::abs(delta.x),
                               half.y + entityHalf.y - std::abs(delta.y),
                               half.z + entityHalf.z - std::abs(delta.z)};
            if (overlap.x <= 0.0f || overlap.y <= 0.0f || overlap.z <= 0.0f) continue;
            int axis = 1;
            if (overlap.x < overlap.y && overlap.x < overlap.z) axis = 0;
            else if (overlap.z < overlap.y) axis = 2;
            const float sign = (axis == 0 ? delta.x : (axis == 1 ? delta.y : delta.z)) >= 0.0f ? 1.0f : -1.0f;
            const float push = (axis == 0 ? overlap.x : (axis == 1 ? overlap.y : overlap.z)) * sign;
            if (axis == 0) {
                camera.FreeEye.x += push;
                m_cameraVelocity.x = 0.0f;
            } else if (axis == 1) {
                camera.FreeEye.y += push;
                if (m_cameraVelocity.y * sign < 0.0f) m_cameraVelocity.y = 0.0f;
                if (sign > 0.0f) m_cameraGrounded = true;
            } else {
                camera.FreeEye.z += push;
                m_cameraVelocity.z = 0.0f;
            }
            camera.FreeTarget = camera.FreeEye + forward * 10.0f;
        }
        return;
    }

    m_cameraVelocity = {};
    Vec3 move{};
    if (input.KeyDown[kKeyW]) move += forward;
    if (input.KeyDown[kKeyS]) move -= forward;
    if (input.KeyDown[kKeyD]) move += right;
    if (input.KeyDown[kKeyA]) move -= right;
    if (input.KeyDown[kKeyE]) move += up;
    if (input.KeyDown[kKeyQ]) move -= up;

    if (Length(move) > 1e-5f) {
        float speed = scene.CameraMoveSpeed;
        if (input.KeyDown[kKeyShift]) speed *= 2.5f;
        camera.FreeMove(Normalize(move) * speed * deltaSeconds);
    }
}

void RuntimeApp::HandleSceneInput() {
    if (!m_window || m_context.Scenes.Scenes.size() < 2) return;
    const InputState& input = m_window->Input();
    if (input.KeyPressed[kKeyTab]) {
        m_context.Scenes.NextScene();
        OnSceneChanged();
        return;
    }
    for (int i = 0; i < 9; ++i) {
        if (input.KeyPressed['1' + i] && i < static_cast<int>(m_context.Scenes.Scenes.size())) {
            m_context.Scenes.SwitchTo(i);
            OnSceneChanged();
            return;
        }
    }
}

void RuntimeApp::OnSceneChanged() {
    Scene& scene = m_context.Scenes.Current();
    m_context.Cutscene.Stop(m_context.Video);
    m_context.Video.Stop();
    m_context.Video.SetVisible(false);
    m_animations.StopAll();
    m_physics.Reset(scene);
    m_animationInside.clear();
    m_animationTriggered.clear();
    m_cameraVelocity = {};
    m_cameraGrounded = true;
    m_openCutscenePlayed = false;

    if (scene.CameraControlled && !scene.ViewCamera.Free) {
        scene.ViewCamera.SetFree(scene.ViewCamera.Position(), scene.ViewCamera.LookTarget());
    }

    if (scene.PlayOpenCutscene && !m_openCutscenePlayed) {
        if (const Cutscene* cutscene = scene.FindCutscene(scene.OpenCutscene)) {
            StartCutscene(*cutscene, -1);
            m_openCutscenePlayed = true;
        }
    }

    if (!m_context.Cutscene.Active() && scene.OpenVideo.Visible && !scene.OpenVideo.Path.empty()) {
        if (m_context.Video.LoadAsset(m_context.Device, m_context.Assets, scene.OpenVideo.Path)) {
            m_context.Video.SetFit(scene.OpenVideo.Fit);
            m_context.Video.Play(scene.OpenVideo.Loop);
        }
    }

    if (m_window) {
        m_window->SetTitle(std::string("HXEngine 运行时 | ") + scene.Name + " | Vulkan " +
                           ToString(m_context.Config.Vulkan));
    }
}

void RuntimeApp::HandleAnimations(Scene& scene) {
    if (m_context.Cutscene.Active() || !m_window) return;
    const InputState& input = m_window->Input();
    const Camera& camera = scene.ViewCamera;
    for (int i = 0; i < static_cast<int>(scene.Entities.size()); ++i) {
        Entity& entity = scene.Entities[i];
        if (entity.AnimationClip.empty()) continue;
        if (!scene.FindAnimation(entity.AnimationClip)) continue;
        const bool alreadyTriggered = m_animationTriggered.find(i) != m_animationTriggered.end();
        if (entity.AnimationTrigger == PortalMode::Click) {
            if (!input.MousePressed[0]) continue;
            if (scene.Is2D) {
                if (!HitTest2D(scene, entity, input.MouseX, input.MouseY, m_window->Width(), m_window->Height())) continue;
                if (entity.AnimationOnce && alreadyTriggered) continue;
                m_animations.Trigger(scene, i, entity.AnimationWait == AnimationWaitMode::Wait);
                continue;
            }
            if (entity.AnimationOnce && alreadyTriggered) continue;
            const Vec3 origin = camera.Position();
            const Vec3 direction = camera.Forward();
            const Vec3 oc = entity.Position - origin;
            const float tca = Dot(oc, direction);
            if (tca < 0.0f) continue;
            const float radius = std::max({entity.Scale.x, entity.Scale.y, entity.Scale.z}) * 1.15f;
            if (Dot(oc, oc) - tca * tca > radius * radius) continue;
            m_animations.Trigger(scene, i, entity.AnimationWait == AnimationWaitMode::Wait);
            m_animationTriggered.insert(i);
        } else if (entity.AnimationTrigger == PortalMode::Enter) {
            const float radius = std::max({entity.Scale.x, entity.Scale.y, entity.Scale.z}) * entity.AnimationTriggerRadius;
            const bool inside = Length(camera.Position() - entity.Position) <= radius;
            const bool wasInside = m_animationInside.find(i) != m_animationInside.end();
            if (inside && !wasInside) {
                if (!entity.AnimationOnce || !alreadyTriggered) {
                    m_animations.Trigger(scene, i, entity.AnimationWait == AnimationWaitMode::Wait);
                    m_animationTriggered.insert(i);
                }
                m_animationInside.insert(i);
            } else if (!inside && wasInside) {
                m_animationInside.erase(i);
            }
        } else {
            if (m_context.Scenes.ActiveTime() < entity.AnimationSequenceDelay) continue;
            if (alreadyTriggered) continue;
            m_animations.Trigger(scene, i, entity.AnimationWait == AnimationWaitMode::Wait);
            m_animationTriggered.insert(i);
        }
    }
}

bool RuntimeApp::StartCutscene(const Cutscene& cutscene, int targetScene) {
    return m_context.Cutscene.Play(cutscene, targetScene, m_context.Device, m_context.Video, m_context.Assets,
                                   m_context.CurrentProject);
}

void RuntimeApp::HandlePortals(Scene& scene) {    if (m_context.Cutscene.Active() || !m_window) return;
    const InputState& input = m_window->Input();
    const Camera& camera = scene.ViewCamera;
    for (const Entity& entity : scene.Entities) {
        if (entity.TargetScene < 0 || entity.TargetScene >= static_cast<int>(m_context.Scenes.Scenes.size())) continue;
        if (entity.TargetScene == m_context.Scenes.ActiveIndex) continue;
        if (entity.Portal == PortalMode::Click) {
            if (!input.MousePressed[0]) continue;
            if (scene.Is2D) {
                if (!HitTest2D(scene, entity, input.MouseX, input.MouseY, m_window->Width(), m_window->Height())) continue;
                if (entity.Cutscene.empty()) {
                    m_context.Scenes.SwitchTo(entity.TargetScene);
                    OnSceneChanged();
                } else if (const Cutscene* cutscene = scene.FindCutscene(entity.Cutscene)) {
                    StartCutscene(*cutscene, entity.TargetScene);
                }
                return;
            }
            const Vec3 origin = camera.Position();
            const Vec3 direction = camera.Forward();
            const Vec3 oc = entity.Position - origin;
            const float tca = Dot(oc, direction);
            if (tca < 0.0f) continue;
            const float radius = std::max({entity.Scale.x, entity.Scale.y, entity.Scale.z}) * 1.15f;
            if (Dot(oc, oc) - tca * tca <= radius * radius) {
                if (entity.Cutscene.empty()) {
                    m_context.Scenes.SwitchTo(entity.TargetScene);
                    OnSceneChanged();
                } else if (const Cutscene* cutscene = scene.FindCutscene(entity.Cutscene)) {
                    StartCutscene(*cutscene, entity.TargetScene);
                }
                return;
            }
            continue;
        }
        if (entity.Cutscene.empty()) continue;
        const float scale = std::max({entity.Scale.x, entity.Scale.y, entity.Scale.z});
        const float radius = std::max(0.2f, entity.TriggerRadius * scale);
        const bool shouldTrigger =
            entity.Portal == PortalMode::Sequence
                ? m_context.Scenes.ActiveTime() >= entity.SequenceDelay
                : Length(camera.Position() - entity.Position) <= radius;
        if (shouldTrigger) {
            if (const Cutscene* cutscene = scene.FindCutscene(entity.Cutscene)) {
                StartCutscene(*cutscene, entity.TargetScene);
            }
            return;
        }
    }
}

void RuntimeApp::Frame() {
    if (!m_running || !m_window || !m_context.IsInitialized()) return;
    if (m_window->IsMinimized()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
        m_timer.Reset();
        return;
    }

    if (m_window->ConsumeResized()) {
        m_context.RecreateSwapchain(m_window->Width(), m_window->Height());
    }

    const double delta = std::min(m_timer.Tick(), 0.1);
    const float deltaSeconds = static_cast<float>(delta);

    Scene& scene = m_context.Scenes.Current();
    bool cutsceneFinished = false;
    if (m_context.Cutscene.Active()) {
        cutsceneFinished = m_context.Cutscene.Update(deltaSeconds, scene.ViewCamera);
    } else {
        UpdateGameCamera(scene, deltaSeconds);
        scene.Update(deltaSeconds);
        HandleSceneInput();
        const int switched =
            m_context.Scenes.Update(deltaSeconds, m_context.Scenes.Current().ViewCamera.Position());
        if (switched >= 0) OnSceneChanged();
        HandlePortals(m_context.Scenes.Current());
        HandleAnimations(m_context.Scenes.Current());
        m_animations.Update(m_context.Scenes.Current(), deltaSeconds);
        m_physics.Update(m_context.Scenes.Current(), deltaSeconds);
    }
    m_context.Video.Update(deltaSeconds);

    if (cutsceneFinished) {
        const int target = m_context.Cutscene.TargetScene();
        if (target >= 0 && target < static_cast<int>(m_context.Scenes.Scenes.size())) {
            m_context.Scenes.SwitchTo(target);
            OnSceneChanged();
        } else {
            m_openCutscenePlayed = true;
        }
    }

    m_fpsAccumulator += delta;
    ++m_fpsFrames;
    if (m_fpsAccumulator >= 1.0) {
        m_fps = static_cast<float>(m_fpsFrames / m_fpsAccumulator);
        m_fpsAccumulator = 0.0;
        m_fpsFrames = 0;
        if (m_window) {
            m_window->SetTitle(std::string("HXEngine 运行时 | ") + m_context.Scenes.Current().Name + " | Vulkan " +
                               ToString(m_context.Config.Vulkan) + " | " +
                               std::to_string(static_cast<int>(m_fps)) + " 帧/秒");
        }
    }

    uint32_t imageIndex = 0;
    VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
    if (!m_context.Device.BeginFrame(m_context.Swapchain, imageIndex, commandBuffer)) {
        m_context.RecreateSwapchain(m_window->Width(), m_window->Height());
        return;
    }

    m_context.RenderFrame(commandBuffer, imageIndex, m_context.Swapchain.Extent());

    const bool wantScreenshot = !m_context.Config.ScreenshotPath.empty() && !m_screenshotDone;
    const int captureFrame = m_context.Config.MaxFrames > 0 ? (m_context.Config.MaxFrames - 1) : 3;
    if (wantScreenshot && m_frames == captureFrame) {
        if (RecordSwapchainScreenshot(m_context.Device, m_context.Swapchain, commandBuffer, imageIndex,
                                      m_screenshotBuffer, m_screenshotExtent)) {
            m_screenshotPending = true;
        }
    }

    const bool presented = m_context.Device.EndFrame(commandBuffer, imageIndex);
    if (!presented) {
        m_context.RecreateSwapchain(m_window->Width(), m_window->Height());
    }

    if (m_screenshotPending) {
        m_context.Device.WaitIdle();
        SaveScreenshotBuffer(m_context.Device, m_screenshotBuffer, m_screenshotExtent,
                             m_context.Swapchain.ColorFormat(), ResolvePath(m_context.Config.ScreenshotPath));
        m_screenshotBuffer.Destroy(m_context.Device);
        m_screenshotPending = false;
        m_screenshotDone = true;
    }

    ++m_frames;
    if (m_context.Config.MaxFrames > 0 && m_frames >= m_context.Config.MaxFrames) {
        m_running = false;
    }
#if HX_PLATFORM_ANDROID
    if (m_window) {
        m_context.Touch.EndFrame(m_window->Input());
        m_window->Input().BeginFrame();
    }
#endif
}

void RuntimeApp::OnTouchDown(int pointerId, float x, float y) {
    if (m_window) m_context.Touch.OnDown(m_window->Input(), pointerId, x, y);
}

void RuntimeApp::OnTouchMove(int pointerId, float x, float y) {
    if (m_window) m_context.Touch.OnMove(m_window->Input(), pointerId, x, y);
}

void RuntimeApp::OnTouchUp(int pointerId, float x, float y) {
    if (m_window) m_context.Touch.OnUp(m_window->Input(), pointerId, x, y);
}

void RuntimeApp::OnTouchCancel() {
    if (m_window) m_context.Touch.Cancel(m_window->Input());
}

void RuntimeApp::Shutdown() {
    if (!m_running && !m_context.IsInitialized()) return;
    m_context.Device.WaitIdle();
    m_screenshotBuffer.Destroy(m_context.Device);
    m_context.Shutdown();
    m_running = false;
    m_window = nullptr;
}

} // namespace hx
