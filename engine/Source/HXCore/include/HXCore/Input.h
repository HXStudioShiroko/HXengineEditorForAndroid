#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace hx {

struct InputState {
    std::array<bool, 256> KeyDown{};
    std::array<bool, 256> KeyPressed{};
    std::array<bool, 3> MouseDown{};
    std::array<bool, 3> MousePressed{};
    float MouseX = 0.0f;
    float MouseY = 0.0f;
    float MouseDeltaX = 0.0f;
    float MouseDeltaY = 0.0f;
    float Wheel = 0.0f;

    void BeginFrame() {
        KeyPressed.fill(false);
        MousePressed.fill(false);
        MouseDeltaX = 0.0f;
        MouseDeltaY = 0.0f;
        Wheel = 0.0f;
    }
};

} // namespace hx
