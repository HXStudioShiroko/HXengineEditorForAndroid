#pragma once

#include "HXCore/AssetDatabase.h"
#include "HXRHI/Texture2D.h"
#include "HXRender/Scene.h"
#include "HXRender/SpriteRenderer.h"

#include <memory>
#include <string>
#include <unordered_map>

namespace hx {

class VulkanContext;

// Plays an imported frame-sequence video. The editor converts video to BMP
// frames with ffmpeg, so playback works on Windows and Android without codec
// libraries at runtime.
class VideoPlayer {
public:
    bool LoadAsset(VulkanContext& context, const AssetDatabase& assets, const std::string& assetPath);
    void Clear(VulkanContext& context);

    void Play(bool loop = false);
    void Stop();
    void Update(float deltaSeconds);
    void Draw(SpriteRenderer& sprites, VkCommandBuffer commandBuffer, uint32_t viewportWidth,
              uint32_t viewportHeight) const;

    bool IsLoaded() const { return m_frameCount > 0; }
    bool IsPlaying() const { return m_playing; }
    bool IsVisible() const { return m_visible; }
    float Progress() const;
    const std::string& Name() const { return m_name; }
    VulkanContext* Context() const { return m_context; }
    void SetContext(VulkanContext* context) { m_context = context; }

    void SetVisible(bool visible) { m_visible = visible; }
    void SetFit(VideoFit fit) { m_fit = fit; }

private:
    Texture2D* CurrentTexture(VulkanContext& context);
    Texture2D* LoadFrame(VulkanContext& context, int frame);

    std::string m_name;
    std::string m_frameDirectory;
    std::string m_framePattern;
    int m_fps = 15;
    int m_frameCount = 0;
    float m_time = 0.0f;
    int m_frame = 0;
    bool m_playing = false;
    bool m_loop = false;
    bool m_visible = false;
    VideoFit m_fit = VideoFit::Fill;
    VulkanContext* m_context = nullptr;
    std::unordered_map<int, std::unique_ptr<Texture2D>> m_frames;
};

} // namespace hx
