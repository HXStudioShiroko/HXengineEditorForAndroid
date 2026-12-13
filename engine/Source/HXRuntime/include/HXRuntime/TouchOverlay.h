#pragma once

#include "HXCore/Config.h"
#include "HXCore/Input.h"
#include "HXRender/SpriteRenderer.h"

#include <vector>

namespace hx {

class Texture2D;

// Screen-space Android touch controls: fixed left joystick + right-side swipe
// look, with a short tap forwarded as a left click. The layout comes from
// EngineConfig so the editor can position/resize it per project.
class TouchOverlay {
public:
    void Configure(const EngineConfig& config);
    void SetViewport(uint32_t width, uint32_t height);

    bool OnDown(InputState& input, int pointerId, float x, float y);
    bool OnMove(InputState& input, int pointerId, float x, float y);
    bool OnUp(InputState& input, int pointerId, float x, float y);
    void Cancel(InputState& input);
    void EndFrame(InputState& input);

    bool Enabled() const { return m_config.TouchEnabled; }
    bool StickActive() const { return m_stickId >= 0; }
    bool LookActive() const { return m_lookId >= 0; }

    void AppendSprites(std::vector<Sprite>& out, uint32_t width, uint32_t height, Texture2D* circle) const;

private:
    void ApplyStick(InputState& input) const;
    void ClearStick(InputState& input) const;
    float MinDimension() const;
    void Center(float& x, float& y) const;
    float Radius() const;

    EngineConfig m_config;
    uint32_t m_width = 1;
    uint32_t m_height = 1;
    int m_stickId = -1;
    int m_lookId = -1;
    float m_stickDx = 0.0f;
    float m_stickDy = 0.0f;
    bool m_stickReleased = false;
    float m_lastX = 0.0f;
    float m_lastY = 0.0f;
    float m_lookDistance = 0.0f;
    uint64_t m_lookStartMs = 0;
};

} // namespace hx
