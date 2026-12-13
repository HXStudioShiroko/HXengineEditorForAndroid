#include "HXRuntime/RuntimeApp.h"

#include "HXCore/Config.h"
#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"
#include "HXCore/Platform.h"
#include "HXCore/Window.h"

#include <android/asset_manager.h>
#include <android/input.h>
#include <android/native_window.h>
#include <android_native_app_glue.h>

#include <exception>

namespace {

struct AndroidState {
    android_app* app = nullptr;
    hx::Window window;
    hx::RuntimeApp runtime;
    hx::EngineConfig config;
    bool initialized = false;
    bool failed = false;
};

void HandleCommand(android_app* app, int32_t command) {
    auto* state = static_cast<AndroidState*>(app->userData);
    switch (command) {
        case APP_CMD_INIT_WINDOW:
            if (app->window && !state->initialized && !state->failed) {
                hx::WindowDesc desc;
                desc.Title = state->config.WindowTitle;
                desc.NativeWindow = app->window;
                if (!state->window.Create(desc)) {
                    HX_LOG_ERROR("Android：包装原生窗口失败。");
                    state->failed = true;
                    break;
                }
                state->config.Vulkan = hx::DefaultVulkanVersion();
                try {
                    if (!state->runtime.Init(&state->window, state->config)) {
                        HX_LOG_ERROR("Android：运行时初始化失败。");
                        state->failed = true;
                    } else {
                        state->initialized = true;
                    }
                } catch (const std::exception& error) {
                    HX_LOG_ERROR("Android：运行时异常：%s", error.what());
                    state->failed = true;
                }
            }
            break;
        case APP_CMD_TERM_WINDOW:
            if (state->initialized) {
                state->runtime.Shutdown();
                state->window.Destroy();
                state->initialized = false;
            }
            break;
        case APP_CMD_WINDOW_RESIZED:
            if (state->initialized && app->window) {
                state->window.OnResized(static_cast<uint32_t>(ANativeWindow_getWidth(app->window)),
                                        static_cast<uint32_t>(ANativeWindow_getHeight(app->window)));
            }
            break;
        case APP_CMD_GAINED_FOCUS:
            break;
        case APP_CMD_LOST_FOCUS:
            break;
        default:
            break;
    }
}

int32_t HandleInput(android_app* app, AInputEvent* event) {
    auto* state = static_cast<AndroidState*>(app->userData);
    if (!state || !state->initialized || !event) return 0;
    if (AInputEvent_getType(event) != AINPUT_EVENT_TYPE_MOTION) return 0;
    const int32_t action = AMotionEvent_getAction(event);
    const int32_t masked = action & AMOTION_EVENT_ACTION_MASK;
    const int32_t index =
        (action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
    const size_t count = AMotionEvent_getPointerCount(event);
    if (masked == AMOTION_EVENT_ACTION_DOWN || masked == AMOTION_EVENT_ACTION_POINTER_DOWN) {
        if (index < static_cast<int32_t>(count)) {
            state->runtime.OnTouchDown(AMotionEvent_getPointerId(event, index), AMotionEvent_getX(event, index),
                                       AMotionEvent_getY(event, index));
        }
        return 1;
    }
    if (masked == AMOTION_EVENT_ACTION_MOVE) {
        for (size_t i = 0; i < count; ++i) {
            state->runtime.OnTouchMove(AMotionEvent_getPointerId(event, i), AMotionEvent_getX(event, i),
                                       AMotionEvent_getY(event, i));
        }
        return 1;
    }
    if (masked == AMOTION_EVENT_ACTION_UP || masked == AMOTION_EVENT_ACTION_POINTER_UP) {
        if (index < static_cast<int32_t>(count)) {
            state->runtime.OnTouchUp(AMotionEvent_getPointerId(event, index), AMotionEvent_getX(event, index),
                                     AMotionEvent_getY(event, index));
        }
        return 1;
    }
    if (masked == AMOTION_EVENT_ACTION_CANCEL) {
        state->runtime.OnTouchCancel();
        return 1;
    }
    return 0;
}

} // namespace

void android_main(android_app* app) {
    AndroidState state;
    state.app = app;
    app->userData = &state;
    app->onAppCmd = HandleCommand;
    app->onInputEvent = HandleInput;

    hx::Platform::Init();
    hx::FileSystem::SetAssetManager(app->activity->assetManager);
    hx::Log::Init({}, false);

    state.config = hx::EngineConfig::Load("Config/HXEngine.ini");
    state.config.AppName = "HXEngine";
    state.config.WindowTitle = "HXEngine";
    state.config.Vulkan = hx::DefaultVulkanVersion();
    state.config.Validation = false;
    state.config.FramesInFlight = 2;
    if (state.config.Width == 0) state.config.Width = 1280;
    if (state.config.Height == 0) state.config.Height = 720;
    HX_LOG_INFO("Android 触控：%s | 摇杆=(%.2f,%.2f) 半径=%.2f 透明度=%.2f 灵敏度=%.2f 方向=%d",
                state.config.TouchEnabled ? "启用" : "关闭", state.config.TouchJoystickX,
                state.config.TouchJoystickY, state.config.TouchJoystickRadius, state.config.TouchOpacity,
                state.config.TouchLookSensitivity, state.config.TouchOrientation);

    HX_LOG_INFO("HXEngine Android 运行时启动（默认 Vulkan %s）", hx::ToString(state.config.Vulkan));

    while (!app->destroyRequested) {
        int events = 0;
        android_poll_source* source = nullptr;
        while (ALooper_pollOnce(state.initialized ? 0 : -1, nullptr, &events,
                                reinterpret_cast<void**>(&source)) >= 0) {
            if (source) source->process(app, source);
            if (app->destroyRequested) break;
        }

        if (state.initialized && !app->destroyRequested) {
            try {
                state.runtime.Frame();
            } catch (const std::exception& error) {
                HX_LOG_ERROR("Android：帧循环异常：%s", error.what());
                break;
            }
        }
    }

    if (state.initialized) {
        state.runtime.Shutdown();
        state.window.Destroy();
    }
    hx::Log::Shutdown();
    hx::Platform::Shutdown();
}
