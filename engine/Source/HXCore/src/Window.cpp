#include "HXCore/Window.h"
#include "HXCore/BuildConfig.h"
#include "HXCore/Log.h"

#include <string>

#if HX_PLATFORM_WINDOWS
#include <windows.h>
#include <windowsx.h>
#elif HX_PLATFORM_ANDROID
#include <android/native_window.h>
#endif

#ifndef IDI_APPICON
#define IDI_APPICON 101
#endif

#if HX_PLATFORM_WINDOWS
namespace hx {
namespace {

Window* g_window = nullptr;
bool g_classRegistered = false;

std::wstring Utf8ToWide(const std::string& text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
    return wide;
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    Window* window = g_window;
    if (window && window->WindowProcHook(hwnd, message, wparam, lparam)) return 0;

    switch (message) {
        case WM_CLOSE:
            if (window) window->RequestClose();
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        case WM_SIZE:
            if (window) {
                if (wparam == SIZE_MINIMIZED) {
                    window->SetMinimized(true);
                } else {
                    window->SetMinimized(false);
                    const uint32_t width = LOWORD(lparam);
                    const uint32_t height = HIWORD(lparam);
                    if (width > 0 && height > 0) window->OnResized(width, height);
                }
            }
            return 0;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (window) window->OnKey(static_cast<uint32_t>(wparam), true, (lparam & 0x40000000) != 0);
            return 0;
        case WM_KEYUP:
        case WM_SYSKEYUP:
            if (window) window->OnKey(static_cast<uint32_t>(wparam), false, false);
            return 0;
        case WM_MOUSEMOVE:
            if (window) window->OnMouseMove(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
            return 0;
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN: {
            if (window) {
                const int button = message == WM_LBUTTONDOWN ? 0 : (message == WM_RBUTTONDOWN ? 1 : 2);
                window->OnMouseButton(button, true);
            }
            SetCapture(hwnd);
            return 0;
        }
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MBUTTONUP: {
            if (window) {
                const int button = message == WM_LBUTTONUP ? 0 : (message == WM_RBUTTONUP ? 1 : 2);
                window->OnMouseButton(button, false);
            }
            ReleaseCapture();
            return 0;
        }
        case WM_MOUSEWHEEL:
            if (window) window->OnMouseWheel(static_cast<float>(GET_WHEEL_DELTA_WPARAM(wparam)) / 120.0f);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

} // namespace
} // namespace hx

#endif // HX_PLATFORM_WINDOWS

namespace hx {

Window::Window() = default;
Window::~Window() { Destroy(); }

bool Window::Create(const WindowDesc& desc) {
    m_title = desc.Title;
    m_width = desc.Width;
    m_height = desc.Height;

#if HX_PLATFORM_WINDOWS
    HINSTANCE instance = GetModuleHandleW(nullptr);
    if (!g_classRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = WindowProc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APPICON));
        if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        wc.hIconSm = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APPICON));
        if (!wc.hIconSm) wc.hIconSm = LoadIconW(nullptr, IDI_APPLICATION);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = L"HXEngineWindowClass";
        if (!RegisterClassExW(&wc)) {
            HX_LOG_ERROR("注册窗口类失败：%lu", GetLastError());
            return false;
        }
        g_classRegistered = true;
    }

    DWORD style = WS_OVERLAPPEDWINDOW;
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    int width = static_cast<int>(desc.Width);
    int height = static_cast<int>(desc.Height);

    if (desc.Fullscreen) {
        style = WS_POPUP | WS_VISIBLE;
        HMONITOR monitor = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        GetMonitorInfoW(monitor, &info);
        x = info.rcMonitor.left;
        y = info.rcMonitor.top;
        width = info.rcMonitor.right - info.rcMonitor.left;
        height = info.rcMonitor.bottom - info.rcMonitor.top;
    } else {
        RECT rect{0, 0, width, height};
        AdjustWindowRectEx(&rect, style, FALSE, 0);
        width = rect.right - rect.left;
        height = rect.bottom - rect.top;
        x = (GetSystemMetrics(SM_CXSCREEN) - width) / 2;
        y = (GetSystemMetrics(SM_CYSCREEN) - height) / 2;
    }

    g_window = this;
    m_hwnd = CreateWindowExW(0, L"HXEngineWindowClass", Utf8ToWide(desc.Title).c_str(), style, x, y, width,
                             height, nullptr, nullptr, instance, nullptr);
    if (!m_hwnd) {
        HX_LOG_ERROR("创建窗口失败：%lu", GetLastError());
        g_window = nullptr;
        return false;
    }

    // Use the real client area size.
    RECT client{};
    GetClientRect(reinterpret_cast<HWND>(m_hwnd), &client);
    m_width = static_cast<uint32_t>(client.right - client.left);
    m_height = static_cast<uint32_t>(client.bottom - client.top);
    ShowWindow(reinterpret_cast<HWND>(m_hwnd), SW_SHOW);
    UpdateWindow(reinterpret_cast<HWND>(m_hwnd));
    SetFocus(reinterpret_cast<HWND>(m_hwnd));
    HX_LOG_INFO("窗口已创建：%ux%u \"%s\"", m_width, m_height, m_title.c_str());
    return true;
#else
    m_nativeWindow = desc.NativeWindow;
    if (m_nativeWindow) {
        m_width = static_cast<uint32_t>(ANativeWindow_getWidth(reinterpret_cast<ANativeWindow*>(m_nativeWindow)));
        m_height = static_cast<uint32_t>(ANativeWindow_getHeight(reinterpret_cast<ANativeWindow*>(m_nativeWindow)));
        HX_LOG_INFO("Android 原生窗口：%ux%u", m_width, m_height);
    }
    return m_nativeWindow != nullptr;
#endif
}

void Window::Destroy() {
#if HX_PLATFORM_WINDOWS
    if (m_hwnd) {
        DestroyWindow(reinterpret_cast<HWND>(m_hwnd));
        m_hwnd = nullptr;
    }
    if (g_window == this) g_window = nullptr;
#else
    m_nativeWindow = nullptr;
#endif
}

void Window::PollEvents() {
    m_input.BeginFrame();
#if HX_PLATFORM_WINDOWS
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT) {
            m_shouldClose = true;
            break;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
#endif
}

void* Window::NativeHandle() const {
#if HX_PLATFORM_WINDOWS
    return m_hwnd;
#else
    return m_nativeWindow;
#endif
}

bool Window::ConsumeResized() {
    const bool resized = m_resized;
    m_resized = false;
    return resized;
}

void Window::SetTitle(const std::string& title) {
    m_title = title;
#if HX_PLATFORM_WINDOWS
    if (m_hwnd) SetWindowTextW(reinterpret_cast<HWND>(m_hwnd), Utf8ToWide(title).c_str());
#endif
}

bool Window::WindowProcHook(void* hwnd, uint32_t message, uint64_t wparam, int64_t lparam) {
    if (!m_messageHook) return false;
    return m_messageHook(hwnd, message, wparam, lparam);
}

void Window::OnResized(uint32_t width, uint32_t height) {
    m_width = width;
    m_height = height;
    m_resized = true;
}

bool Window::IsFocused() const {
#if HX_PLATFORM_WINDOWS
    return m_hwnd && GetForegroundWindow() == reinterpret_cast<HWND>(m_hwnd);
#else
    return true;
#endif
}

void Window::SetMinimized(bool minimized) {
    if (m_minimized == minimized) return;
    m_minimized = minimized;
    HX_LOG_INFO(minimized ? "窗口已最小化，暂停渲染" : "窗口已恢复，重建交换链");
}

void Window::OnKey(uint32_t key, bool down, bool repeat) {
    if (key >= m_input.KeyDown.size()) return;
    if (down && !repeat) m_input.KeyPressed[key] = true;
    m_input.KeyDown[key] = down;
}

void Window::OnMouseMove(int x, int y) {
    m_input.MouseDeltaX += static_cast<float>(x) - m_input.MouseX;
    m_input.MouseDeltaY += static_cast<float>(y) - m_input.MouseY;
    m_input.MouseX = static_cast<float>(x);
    m_input.MouseY = static_cast<float>(y);
}

void Window::OnMouseButton(int button, bool down) {
    if (button < 0 || button >= 3) return;
    if (down && !m_input.MouseDown[button]) m_input.MousePressed[button] = true;
    m_input.MouseDown[button] = down;
}

void Window::OnMouseWheel(float delta) {
    m_input.Wheel += delta;
}

} // namespace hx
