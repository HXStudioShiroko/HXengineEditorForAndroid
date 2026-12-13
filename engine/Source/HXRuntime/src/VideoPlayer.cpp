#include "HXRuntime/VideoPlayer.h"

#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"
#include "HXRender/Image.h"

#include <algorithm>
#include <cstdio>

namespace hx {
namespace {

std::string FramePath(const std::string& directory, int frame) {
    char name[64] = {};
    std::snprintf(name, sizeof(name), "frame_%05d.bmp", frame + 1);
    return FileSystem::Join(directory, name);
}

} // namespace

bool VideoPlayer::LoadAsset(VulkanContext& context, const AssetDatabase& assets, const std::string& assetPath) {
    Clear(context);
    const AssetEntry* entry = assets.Find(assetPath);
    if (!entry || entry->Type != AssetType::Video) return false;

    m_context = &context;
    m_name = entry->Name;
    m_frameDirectory = assets.GetProject().Resolve(entry->Path);
    m_framePattern = entry->Path;
    m_fps = std::max(1, std::atoi(entry->MetaValue("fps").c_str()));
    m_frameCount = std::max(0, std::atoi(entry->MetaValue("frames").c_str()));
    if (m_fps <= 0 || m_frameCount <= 0) return false;
    m_time = 0.0f;
    m_frame = 0;
    m_playing = false;
    m_visible = true;
    m_fit = entry->MetaValue("fit") == "stretch" ? VideoFit::Stretch
                                                  : (entry->MetaValue("fit") == "contain" ? VideoFit::Contain : VideoFit::Fill);
    HX_LOG_INFO("视频已加载：%s（%d 帧 @ %d 帧/秒）", m_name.c_str(), m_frameCount, m_fps);
    return true;
}

void VideoPlayer::Clear(VulkanContext& context) {
    Stop();
    m_frames.clear();
    m_name.clear();
    m_frameDirectory.clear();
    m_frameCount = 0;
    m_time = 0.0f;
    m_frame = 0;
    m_visible = false;
    m_context = &context;
}

void VideoPlayer::Play(bool loop) {
    if (m_frameCount <= 0) return;
    m_playing = true;
    m_loop = loop;
    m_visible = true;
    if (m_time >= static_cast<float>(m_frameCount) / static_cast<float>(m_fps)) m_time = 0.0f;
}

void VideoPlayer::Stop() {
    m_playing = false;
}

void VideoPlayer::Update(float deltaSeconds) {
    if (!m_playing || m_frameCount <= 0) return;
    m_time += std::max(0.0f, deltaSeconds);
    const float duration = static_cast<float>(m_frameCount) / static_cast<float>(m_fps);
    if (m_time >= duration) {
        if (m_loop) m_time = 0.0f;
        else {
            m_time = duration;
            m_playing = false;
        }
    }
    m_frame = std::clamp(static_cast<int>(m_time * static_cast<float>(m_fps)), 0, m_frameCount - 1);
}

Texture2D* VideoPlayer::LoadFrame(VulkanContext& context, int frame) {
    const auto found = m_frames.find(frame);
    if (found != m_frames.end()) return found->second.get();

    TexturePixels pixels;
    const std::string path = FramePath(m_frameDirectory, frame);
    if (!LoadBmpFile(path, pixels)) {
        HX_LOG_WARN("视频帧加载失败：%s", path.c_str());
        return nullptr;
    }
    auto texture = std::make_unique<Texture2D>();
    if (!texture->Create(context, pixels)) return nullptr;
    Texture2D* raw = texture.get();
    m_frames.emplace(frame, std::move(texture));
    return raw;
}

Texture2D* VideoPlayer::CurrentTexture(VulkanContext& context) {
    if (!m_context) m_context = &context;
    return LoadFrame(*m_context, m_frame);
}

float VideoPlayer::Progress() const {
    if (m_frameCount <= 0) return 0.0f;
    const float duration = static_cast<float>(m_frameCount) / static_cast<float>(std::max(1, m_fps));
    return duration > 0.0f ? Clamp(m_time / duration, 0.0f, 1.0f) : 0.0f;
}

void VideoPlayer::Draw(SpriteRenderer& sprites, VkCommandBuffer commandBuffer, uint32_t viewportWidth,
                       uint32_t viewportHeight) const {
    if (!m_visible || !m_context || viewportWidth == 0 || viewportHeight == 0 || m_frameCount <= 0) return;
    VideoPlayer* self = const_cast<VideoPlayer*>(this);
    Texture2D* texture = self->CurrentTexture(*m_context);
    if (!texture) return;

    float width = static_cast<float>(viewportWidth);
    float height = static_cast<float>(viewportHeight);
    if (m_fit == VideoFit::Fill) {
        const float videoAspect = static_cast<float>(texture->Width()) / static_cast<float>(texture->Height());
        const float viewAspect = static_cast<float>(viewportWidth) / static_cast<float>(viewportHeight);
        if (videoAspect > viewAspect) {
            width = static_cast<float>(viewportWidth);
            height = width / videoAspect;
        } else {
            height = static_cast<float>(viewportHeight);
            width = height * videoAspect;
        }
    } else if (m_fit == VideoFit::Contain) {
        const float videoAspect = static_cast<float>(texture->Width()) / static_cast<float>(texture->Height());
        const float viewAspect = static_cast<float>(viewportWidth) / static_cast<float>(viewportHeight);
        if (videoAspect > viewAspect) {
            height = static_cast<float>(viewportHeight);
            width = height * videoAspect;
        } else {
            width = static_cast<float>(viewportWidth);
            height = width / videoAspect;
        }
    }

    Sprite sprite;
    sprite.X = (static_cast<float>(viewportWidth) - width) * 0.5f;
    sprite.Y = (static_cast<float>(viewportHeight) - height) * 0.5f;
    sprite.Width = width;
    sprite.Height = height;
    sprite.Texture = texture;
    sprites.Render(commandBuffer, viewportWidth, viewportHeight, {sprite});
}

} // namespace hx
