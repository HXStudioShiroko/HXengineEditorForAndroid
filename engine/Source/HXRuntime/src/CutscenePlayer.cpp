#include "HXRuntime/CutscenePlayer.h"

#include "HXCore/Log.h"

#include <algorithm>

namespace hx {
namespace {

CutsceneKeyframe SampleKeys(const std::vector<CutsceneKeyframe>& keys, float time) {
    CutsceneKeyframe result;
    if (keys.empty()) return result;
    if (time <= keys.front().Time) return keys.front();
    if (time >= keys.back().Time) return keys.back();

    for (size_t i = 1; i < keys.size(); ++i) {
        if (time > keys[i].Time) continue;
        const CutsceneKeyframe& a = keys[i - 1];
        const CutsceneKeyframe& b = keys[i];
        const float span = std::max(1e-5f, b.Time - a.Time);
        const float t = Clamp((time - a.Time) / span, 0.0f, 1.0f);
        result.Time = time;
        result.Eye = a.Eye + (b.Eye - a.Eye) * t;
        result.Target = a.Target + (b.Target - a.Target) * t;
        result.FovYDegrees = a.FovYDegrees + (b.FovYDegrees - a.FovYDegrees) * t;
        return result;
    }
    return keys.back();
}

} // namespace

bool CutscenePlayer::Play(const Cutscene& cutscene, int targetScene, VulkanContext& context, VideoPlayer& video,
                          const AssetDatabase& assets, const Project& project) {
    (void)project;
    Stop(video);
    if (cutscene.Keys.empty() && cutscene.Video.empty()) return false;
    m_cutscene = cutscene;
    m_targetScene = targetScene;
    m_time = 0.0f;
    m_active = true;
    m_hasVideo = !cutscene.Video.empty();
    m_video = &video;
    if (m_hasVideo) {
        if (video.LoadAsset(context, assets, cutscene.Video)) {
            video.SetFit(cutscene.Fit);
            video.Play(false);
            m_videoPlaying = true;
        } else {
            m_hasVideo = false;
            HX_LOG_WARN("过场视频加载失败：%s", cutscene.Video.c_str());
        }
    }
    HX_LOG_INFO("开始过场：%s（%.1f 秒）", cutscene.Name.c_str(), cutscene.Duration);
    return true;
}

void CutscenePlayer::Stop(VideoPlayer& video) {
    if (m_videoPlaying) {
        video.Stop();
        video.SetVisible(false);
    }
    m_active = false;
    m_hasVideo = false;
    m_videoPlaying = false;
}

bool CutscenePlayer::Update(float deltaSeconds, Camera& camera) {
    if (!m_active) return false;
    m_time += std::max(0.0f, deltaSeconds);
    if (!m_cutscene.Keys.empty()) {
        const CutsceneKeyframe key = SampleKeys(m_cutscene.Keys, m_time);
        camera.Free = true;
        camera.SetFree(key.Eye, key.Target);
        camera.FovYDegrees = key.FovYDegrees;
    }

    bool finished = false;
    if (m_time >= std::max(0.01f, m_cutscene.Duration)) {
        m_active = false;
        finished = true;
        if (m_videoPlaying && m_video) {
            m_video->Stop();
            m_video->SetVisible(false);
        }
        m_videoPlaying = false;
    }
    return finished;
}

void CutscenePlayer::Draw(SpriteRenderer& sprites, VkCommandBuffer commandBuffer, uint32_t width,
                          uint32_t height) const {
    if (!m_active) return;
    if (m_hasVideo && m_video) m_video->Draw(sprites, commandBuffer, width, height);

    if (m_cutscene.Fade) {
        float alpha = 0.0f;
        const float fadeTime = 0.35f;
        if (m_time < fadeTime) alpha = 1.0f - m_time / fadeTime;
        else if (m_time > m_cutscene.Duration - fadeTime) {
            alpha = Clamp((m_time - (m_cutscene.Duration - fadeTime)) / fadeTime, 0.0f, 1.0f);
        }
        if (alpha > 0.001f) {
            Sprite overlay;
            overlay.X = 0.0f;
            overlay.Y = 0.0f;
            overlay.Width = static_cast<float>(width);
            overlay.Height = static_cast<float>(height);
            overlay.Color = {0.0f, 0.0f, 0.0f, alpha};
            sprites.Render(commandBuffer, width, height, {overlay});
        }
    }
}

} // namespace hx
