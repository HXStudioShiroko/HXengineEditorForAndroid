#include "HXCore/Platform.h"
#include "HXCore/BuildConfig.h"

#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#if HX_PLATFORM_WINDOWS
#include <windows.h>
#else
#include <dlfcn.h>
#include <unistd.h>
#endif

namespace hx::Platform {
namespace {

#if HX_PLATFORM_WINDOWS
std::string WideToUtf8(const wchar_t* text) {
    if (!text || !*text) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string result(static_cast<size_t>(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), size, nullptr, nullptr);
    return result;
}
#endif

} // namespace

void Init() {}

void Shutdown() {}

std::string ExecutablePath() {
#if HX_PLATFORM_WINDOWS
    std::vector<wchar_t> buffer(1024);
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) return {};
        if (length < buffer.size() - 1) {
            buffer.resize(length + 1);
            return WideToUtf8(buffer.data());
        }
        buffer.resize(buffer.size() * 2);
    }
#else
    char buffer[4096] = {};
    const ssize_t length = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
    return length > 0 ? std::string(buffer, static_cast<size_t>(length)) : std::string();
#endif
}

std::string ExecutableDir() {
    const std::string path = ExecutablePath();
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? std::string(".") : path.substr(0, slash);
}

void SleepMs(uint32_t milliseconds) {
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}

uint64_t Ticks() {
    using Clock = std::chrono::steady_clock;
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count());
}

uint64_t TicksPerSecond() {
    return 1'000'000'000ull;
}

void* LoadLibrary(const char* path) {
#if HX_PLATFORM_WINDOWS
    const int size = MultiByteToWideChar(CP_UTF8, 0, path, -1, nullptr, 0);
    std::wstring wide(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path, -1, wide.data(), size);
    return reinterpret_cast<void*>(::LoadLibraryW(wide.c_str()));
#else
    return dlopen(path, RTLD_NOW | RTLD_LOCAL);
#endif
}

void* GetProcAddress(void* module, const char* name) {
#if HX_PLATFORM_WINDOWS
    return reinterpret_cast<void*>(::GetProcAddress(reinterpret_cast<HMODULE>(module), name));
#else
    return dlsym(module, name);
#endif
}

void FreeLibrary(void* module) {
    if (!module) return;
#if HX_PLATFORM_WINDOWS
    ::FreeLibrary(reinterpret_cast<HMODULE>(module));
#else
    dlclose(module);
#endif
}

bool IsDebuggerPresent() {
#if HX_PLATFORM_WINDOWS
    return ::IsDebuggerPresent() != 0;
#else
    return false;
#endif
}

void DebugBreak() {
#if HX_PLATFORM_WINDOWS
    ::DebugBreak();
#else
    __builtin_trap();
#endif
}

std::string ComputerName() {
#if HX_PLATFORM_WINDOWS
    wchar_t buffer[256] = {};
    DWORD size = 256;
    if (GetComputerNameW(buffer, &size)) return WideToUtf8(buffer);
    return "Windows";
#else
    char buffer[256] = {};
    if (gethostname(buffer, sizeof(buffer)) == 0) return buffer;
    return "Android";
#endif
}

} // namespace hx::Platform
