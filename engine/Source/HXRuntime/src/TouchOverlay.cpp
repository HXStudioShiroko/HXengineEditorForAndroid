#include "HXRuntime/TouchOverlay.h"

#include "HXCore/Log.h"
#include "HXRender/SpriteRenderer.h"
#include "HXRHI/Texture2D.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace hx {
namespace {

uint64_t NowMs() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

} // namespace

void TouchOverlay::Configure(const EngineConfig& config) {
    m_config = config;
    m_config.TouchJoystickX = std::clamp(m_config.TouchJoystickX, 0.0f, 1.0f);
    m_config.TouchJoystickY = std::clamp(m_config.TouchJoystickY, 0.0f, 1.0f);
    m_config.TouchJoystickRadius = std::clamp(m_config.TouchJoystickRadius, 0.02f, 0.35f);
    m_config.TouchOpacity = std::clamp(m_config.TouchOpacity, 0.05f, 1.0f);
    m_config.TouchLookSensitivity = std::clamp(m_config.TouchLookSensitivity, 0.1f, 5.0f);
}

void TouchOverlay::SetViewport(uint32_t width, uint32_t height) {
    m_width = std::max(1u, width);
    m_height = std::max(1u, height);
}

float TouchOverlay::MinDimension() const { return static_cast<float>(std::min(m_width, m_height)); }

void TouchOverlay::Center(float& x, float& y) const {
    x = m_config.TouchJoystickX * static_cast<float>(m_width);
    y = m_config.TouchJoystickY * static_cast<float>(m_height);
}

float TouchOverlay::Radius() const { return std::max(1.0f, m_config.TouchJoystickRadius * MinDimension()); }

void TouchOverlay::ClearStick(InputState& input) const {
    input.KeyDown['W'] = false;
    input.KeyDown['A'] = false;
    input.KeyDown['S'] = false;
    input.KeyDown['D'] = false;
}

void TouchOverlay::ApplyStick(InputState& input) const {
    ClearStick(input);
    if (!StickActive()) return;
    const float dy = m_config.TouchInvertY ? -m_stickDy : m_stickDy;
    const float dead = 0.18f;
    if (dy < -dead) input.KeyDown['W'] = true;
    if (dy > dead) input.KeyDown['S'] = true;
    if (m_stickDx < -dead) input.KeyDown['A'] = true;
    if (m_stickDx > dead) input.KeyDown['D'] = true;
}

bool TouchOverlay::OnDown(InputState& input, int pointerId, float x, float y) {
    if (!m_config.TouchEnabled) return false;
    float cx = 0.0f, cy = 0.0f;
    Center(cx, cy);
    const float radius = Radius();
    const float dx = x - cx;
    const float dy = y - cy;
    if (m_stickId < 0 && dx * dx + dy * dy <= radius * radius * 2.25f) {
        m_stickId = pointerId;
        m_stickReleased = false;
        m_stickDx = std::clamp(dx / radius, -1.0f, 1.0f) * 0.5f;
        m_stickDy = std::clamp(dy / radius, -1.0f, 1.0f) * 0.5f;
        ApplyStick(input);
        HX_LOG_INFO("[触控] 摇杆按下 pointer=%d (%.0f, %.0f) 中心=(%.0f, %.0f) 半径=%.0f", pointerId, x, y, cx, cy,
                    radius);
        return true;
    }
    if (m_lookId < 0) {
        m_lookId = pointerId;
        m_lastX = x;
        m_lastY = y;
        m_lookDistance = 0.0f;
        m_lookStartMs = NowMs();
        input.MouseDown[1] = true;
        HX_LOG_INFO("[触控] 视角按下 pointer=%d (%.0f, %.0f)", pointerId, x, y);
        return true;
    }
    return false;
}

bool TouchOverlay::OnMove(InputState& input, int pointerId, float x, float y) {
    if (pointerId == m_stickId) {
        float cx = 0.0f, cy = 0.0f;
        Center(cx, cy);
        const float radius = Radius();
        m_stickDx = std::clamp((x - cx) / radius, -1.0f, 1.0f);
        m_stickDy = std::clamp((y - cy) / radius, -1.0f, 1.0f);
        ApplyStick(input);
        return true;
    }
    if (pointerId == m_lookId) {
        const float dx = x - m_lastX;
        const float dy = y - m_lastY;
        m_lastX = x;
        m_lastY = y;
        m_lookDistance += std::abs(dx) + std::abs(dy);
        input.MouseDown[1] = true;
        input.MouseDeltaX += dx * m_config.TouchLookSensitivity;
        input.MouseDeltaY += dy * m_config.TouchLookSensitivity;
        return true;
    }
    return false;
}

bool TouchOverlay::OnUp(InputState& input, int pointerId, float x, float y) {
    if (pointerId == m_stickId) {
        m_stickId = -1;
        m_stickReleased = true;
        // Keep the last axes until EndFrame so a fast swipe that sends
        // down+move+up in one event batch still moves for one frame.
        HX_LOG_INFO("[触控] 摇杆释放 dx=%.2f dy=%.2f", m_stickDx, m_stickDy);
        return true;
    }
    if (pointerId == m_lookId) {
        const uint64_t held = NowMs() - m_lookStartMs;
        if (held < 280 && m_lookDistance < 24.0f) {
            input.MousePressed[0] = true;
            input.MouseX = x;
            input.MouseY = y;
        }
        input.MouseDown[1] = false;
        m_lookId = -1;
        (void)x;
        (void)y;
        return true;
    }
    return false;
}

void TouchOverlay::Cancel(InputState& input) {
    m_stickId = -1;
    m_lookId = -1;
    m_stickDx = 0.0f;
    m_stickDy = 0.0f;
    m_stickReleased = false;
    ClearStick(input);
    input.MouseDown[1] = false;
}

void TouchOverlay::EndFrame(InputState& input) {
    if (m_stickReleased && m_stickId < 0) {
        ClearStick(input);
        m_stickDx = 0.0f;
        m_stickDy = 0.0f;
        m_stickReleased = false;
    }
}

void TouchOverlay::AppendSprites(std::vector<Sprite>& out, uint32_t width, uint32_t height,
                                 Texture2D* circle) const {
    if (!m_config.TouchEnabled) return;
    float cx = 0.0f, cy = 0.0f;
    Center(cx, cy);
    // SpriteRenderer uses bottom-up NDC; the touch config is top-down.
    cy = static_cast<float>(height) - cy;
    const float radius = Radius();
    const float alpha = m_config.TouchOpacity;
    out.push_back({cx - radius, cy - radius, radius * 2.0f, radius * 2.0f,
                   {0.08f, 0.10f, 0.13f, alpha}, circle});
    if (m_stickId >= 0) {
        const float knob = radius * 0.38f;
        const float kx = cx + m_stickDx * radius * 0.58f;
        const float ky = cy + m_stickDy * radius * 0.58f;
        out.push_back({kx - knob, ky - knob, knob * 2.0f, knob * 2.0f, {0.85f, 0.90f, 1.0f, alpha * 1.3f}, circle});
    }
    const float cross = 8.0f;
    out.push_back({static_cast<float>(width) * 0.5f - cross, static_cast<float>(height) * 0.5f - 1.0f,
                   cross * 2.0f, 2.0f, {1.0f, 1.0f, 1.0f, alpha * 0.65f}, nullptr});
    out.push_back({static_cast<float>(width) * 0.5f - 1.0f, static_cast<float>(height) * 0.5f - cross, 2.0f,
                   cross * 2.0f, {1.0f, 1.0f, 1.0f, alpha * 0.65f}, nullptr});
}

} // namespace hx
