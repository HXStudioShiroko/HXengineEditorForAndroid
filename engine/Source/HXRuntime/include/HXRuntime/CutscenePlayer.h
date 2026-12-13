#pragma once

#include "HXCore/AssetDatabase.h"
#include "HXRender/Scene.h"
#include "HXRender/SpriteRenderer.h"
#include "HXRuntime/VideoPlayer.h"

namespace hx {

class VulkanContext;

// Plays a camera-keyframed cutscene with optional video and fade. The runtime
// owns one instance and feeds the interpolated camera into the scene camera.
class CutscenePlayer {
public:
    bool Play(const Cutscene& cutscene, int targetScene, VulkanContext& context, VideoPlayer& video,
              const AssetDatabase& assets, const Project& project);
    void Stop(VideoPlayer& video);
    bool Update(float deltaSeconds, Camera& camera);
    void Draw(SpriteRenderer& sprites, VkCommandBuffer commandBuffer, uint32_t width, uint32_t height) const;

    bool Active() const { return m_active; }
    int TargetScene() const { return m_targetScene; }
    float Time() const { return m_time; }
    float Duration() const { return m_cutscene.Duration; }
    const Cutscene& Current() const { return m_cutscene; }
    bool HasVideo() const { return m_hasVideo; }

private:
    Cutscene m_cutscene;
    int m_targetScene = -1;
    float m_time = 0.0f;
    bool m_active = false;
    bool m_hasVideo = false;
    bool m_videoPlaying = false;
    VideoPlayer* m_video = nullptr;
};

} // namespace hx
