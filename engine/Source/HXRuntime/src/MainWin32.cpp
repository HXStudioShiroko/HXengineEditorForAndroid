#include "HXRuntime/RuntimeApp.h"
#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"
#include "HXCore/Platform.h"
#include "HXCore/Window.h"

#include <windows.h>
#include <shellapi.h>

#include <cstdio>
#include <exception>
#include <string>
#include <vector>

namespace {

std::string WideToUtf8(const wchar_t* text) {
    if (!text) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string result(static_cast<size_t>(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), size, nullptr, nullptr);
    return result;
}

std::string ExceptionText(const char* text) {
    if (!text || !*text) return {};
    int wideLength = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, nullptr, 0);
    UINT codePage = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;
    if (wideLength <= 0) {
        codePage = CP_ACP;
        flags = 0;
        wideLength = MultiByteToWideChar(codePage, flags, text, -1, nullptr, 0);
    }
    if (wideLength <= 0) return text;
    std::wstring wide(static_cast<size_t>(wideLength), L'\0');
    MultiByteToWideChar(codePage, flags, text, -1, wide.data(), wideLength);
    if (!wide.empty() && wide.back() == L'\0') wide.pop_back();
    return WideToUtf8(wide.c_str());
}

} // namespace

int main(int /*argc*/, char** /*argv*/) {
    hx::Platform::Init();
    const std::string executableDir = hx::Platform::ExecutableDir();
    hx::Log::Init(hx::FileSystem::Join(executableDir, "HXEngine.log"), true);

    // Narrow argv on Windows uses the ANSI code page, which corrupts Chinese
    // project paths. Always use the wide command line and convert to UTF-8.
    int wideArgc = 0;
    LPWSTR* wideArgv = CommandLineToArgvW(GetCommandLineW(), &wideArgc);
    std::vector<std::string> argumentStorage;
    std::vector<char*> arguments;
    if (wideArgv) {
        argumentStorage.reserve(static_cast<size_t>(wideArgc));
        for (int i = 0; i < wideArgc; ++i) argumentStorage.push_back(WideToUtf8(wideArgv[i]));
        LocalFree(wideArgv);
        arguments.reserve(argumentStorage.size());
        for (std::string& argument : argumentStorage) arguments.push_back(argument.data());
    }

    hx::EngineConfig config = hx::EngineConfig::Load(hx::FileSystem::Join(executableDir, "Config/HXEngine.ini"));
    config.ApplyCommandLine(static_cast<int>(arguments.size()), arguments.data());
    config.AppName = "HXEngine 运行时";
    if (config.WindowTitle == "HXEngine" || config.WindowTitle.empty()) config.WindowTitle = "HXEngine 运行时";

    HX_LOG_INFO("HXEngine 运行时 %s | Vulkan %s", HX_ENGINE_VERSION, hx::ToString(config.Vulkan));

    int exitCode = 0;
    try {
        hx::Window window;
        hx::WindowDesc desc;
        desc.Title = config.WindowTitle;
        desc.Width = config.Width;
        desc.Height = config.Height;
        desc.Fullscreen = config.Fullscreen;
        if (!window.Create(desc)) {
            HX_LOG_ERROR("创建运行时窗口失败。");
            hx::Log::Shutdown();
            return 1;
        }

        hx::RuntimeApp app;
        if (!app.Init(&window, config)) {
            HX_LOG_ERROR("初始化运行时失败。");
            exitCode = 1;
        } else {
            while (app.Running() && !window.ShouldClose()) {
                window.PollEvents();
                app.Frame();
            }
            app.Shutdown();
        }
    } catch (const std::exception& error) {
        HX_LOG_ERROR("发生致命错误：%s", ExceptionText(error.what()).c_str());
        exitCode = 1;
    }

    hx::Log::Shutdown();
    hx::Platform::Shutdown();
    return exitCode;
}
