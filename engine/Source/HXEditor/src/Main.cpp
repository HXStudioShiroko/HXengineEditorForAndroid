#include "HXEditor/EditorApp.h"

#include "HXCore/Config.h"
#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"
#include "HXCore/Platform.h"
#include "HXCore/Window.h"

#include "backends/imgui_impl_win32.h"

#include <windows.h>
#include <shellapi.h>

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

// std::filesystem error messages are usually in the Windows ANSI code page;
// convert them to UTF-8 so the log does not become mojibake.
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

int WINAPI wWinMain(HINSTANCE /*instance*/, HINSTANCE /*previous*/, PWSTR /*commandLine*/, int /*show*/) {
    ImGui_ImplWin32_EnableDpiAwareness();
    hx::Platform::Init();

    const std::string executableDir = hx::Platform::ExecutableDir();
    hx::Log::Init(hx::FileSystem::Join(executableDir, "HXEditor.log"), false);
    hx::Log::EnableConsole(L"HXEngine 编辑器实时日志 - 打包/Gradle/编译");

    hx::EngineConfig config = hx::EngineConfig::Load(hx::FileSystem::Join(executableDir, "Config/HXEngine.ini"));

    int argumentCount = 0;
    LPWSTR* wideArguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
    std::vector<std::string> argumentStorage;
    std::vector<char*> arguments;
    if (wideArguments) {
        argumentStorage.reserve(static_cast<size_t>(argumentCount));
        for (int i = 0; i < argumentCount; ++i) argumentStorage.push_back(WideToUtf8(wideArguments[i]));
        LocalFree(wideArguments);
        arguments.reserve(argumentStorage.size());
        for (std::string& argument : argumentStorage) arguments.push_back(argument.data());
        config.ApplyCommandLine(argumentCount, arguments.data());
    }

    config.AppName = "HXEngine 编辑器";
    if (config.WindowTitle == "HXEngine" || config.WindowTitle.empty()) {
        config.WindowTitle = "HXEngine 编辑器 1.0.0";
    }

    HX_LOG_INFO("HXEngine 编辑器 %s 正在启动", HX_ENGINE_VERSION);

    int exitCode = 0;
    try {
        hx::Window window;
        hx::WindowDesc desc;
        desc.Title = config.WindowTitle;
        desc.Width = config.Width;
        desc.Height = config.Height;
        desc.Fullscreen = config.Fullscreen;
        if (!window.Create(desc)) {
            HX_LOG_ERROR("创建编辑器窗口失败。");
            hx::Log::Shutdown();
            return 1;
        }

        hx::EditorApp editor;
        if (!editor.Init(&window, config)) {
            HX_LOG_ERROR("初始化编辑器失败。");
            exitCode = 1;
        } else {
            while (editor.Running() && !window.ShouldClose()) {
                window.PollEvents();
                editor.Frame();
            }
            editor.Shutdown();
        }
    } catch (const std::exception& error) {
        HX_LOG_ERROR("发生致命错误：%s", ExceptionText(error.what()).c_str());
        exitCode = 1;
    }

    hx::Log::Shutdown();
    hx::Platform::Shutdown();
    return exitCode;
}
