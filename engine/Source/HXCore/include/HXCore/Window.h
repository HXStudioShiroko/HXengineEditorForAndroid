#pragma once

#include "HXCore/BuildConfig.h"
#include "HXCore/Input.h"

#include <cstdint>
#include <string>

namespace hx {

struct WindowDesc {
    std::string Title = "HXEngine";
    uint32_t Width = 1600;
    uint32_t Height = 900;
    bool Fullscreen = false;
    // Android: ANativeWindow*. Windows: ignored.
    void* NativeWindow = nullptr;
};

// Native message hook. Return true to consume the message (used by ImGui).
using MessageHook = bool (*)(void* nativeHandle, uint32_t message, uint64_t wparam, int64_t lparam);

class Window {
public:
    Window();
    ~Window();

    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    bool Create(const WindowDesc& desc);
    void Destroy();
    void PollEvents();

    bool ShouldClose() const { return m_shouldClose; }
    void RequestClose() { m_shouldClose = true; }
    bool IsMinimized() const { return m_minimized; }
    bool IsFocused() const;

    void* NativeHandle() const;
    uint32_t Width() const { return m_width; }
    uint32_t Height() const { return m_height; }
    bool ConsumeResized();

    void SetTitle(const std::string& title);
    const std::string& Title() const { return m_title; }

    InputState& Input() { return m_input; }
    const InputState& Input() const { return m_input; }

    void SetMessageHook(MessageHook hook) { m_messageHook = hook; }
    void SetMinimized(bool minimized);

    // Internal: called from the native window procedure / Android glue.
    bool WindowProcHook(void* hwnd, uint32_t message, uint64_t wparam, int64_t lparam);
    void OnResized(uint32_t width, uint32_t height);
    void OnKey(uint32_t key, bool down, bool repeat);
    void OnMouseMove(int x, int y);
    void OnMouseButton(int button, bool down);
    void OnMouseWheel(float delta);

private:
    bool m_shouldClose = false;
    bool m_resized = false;
    bool m_minimized = false;
    uint32_t m_width = 0;
    uint32_t m_height = 0;
    std::string m_title;
    InputState m_input;
    MessageHook m_messageHook = nullptr;
    void* m_nativeWindow = nullptr;

#if HX_PLATFORM_WINDOWS
    void* m_hwnd = nullptr;
#endif
};

} // namespace hx
