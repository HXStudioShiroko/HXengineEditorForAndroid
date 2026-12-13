#pragma once

#include "HXCore/Timer.h"
#include "HXRHI/Buffer.h"
#include "HXRuntime/AnimationPlayer.h"
#include "HXRuntime/EngineContext.h"
#include "HXRuntime/PhysicsWorld.h"

#include <unordered_set>

namespace hx {

class RuntimeApp {
public:
    bool Init(Window* window, const EngineConfig& config);
    void Frame();
    void Shutdown();

    // Android glue forwards multitouch here; Windows keeps the normal mouse path.
    void OnTouchDown(int pointerId, float x, float y);
    void OnTouchMove(int pointerId, float x, float y);
    void OnTouchUp(int pointerId, float x, float y);
    void OnTouchCancel();

    bool Running() const { return m_running; }
    void Stop() { m_running = false; }

    Scene& GetScene() { return m_context.Scenes.Current(); }
    EngineContext& Context() { return m_context; }

private:
    void UpdateGameCamera(Scene& scene, float deltaSeconds);
    void HandleSceneInput();
    void HandlePortals(Scene& scene);
    void HandleAnimations(Scene& scene);
    bool StartCutscene(const Cutscene& cutscene, int targetScene);
    void OnSceneChanged();

    EngineContext m_context;
    Window* m_window = nullptr;
    Timer m_timer;
    int m_frames = 0;
    bool m_running = false;
    bool m_screenshotDone = false;
    bool m_screenshotPending = false;
    Buffer m_screenshotBuffer;
    VkExtent2D m_screenshotExtent{};

    double m_fpsAccumulator = 0.0;
    int m_fpsFrames = 0;
    float m_fps = 0.0f;
    bool m_openCutscenePlayed = false;
    Vec3 m_cameraVelocity{};
    bool m_cameraGrounded = true;
    AnimationPlayer m_animations;
    PhysicsWorld m_physics;
    std::unordered_set<int> m_animationInside;
    std::unordered_set<int> m_animationTriggered;
};

} // namespace hx
