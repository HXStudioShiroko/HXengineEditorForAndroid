#include "HXCore/Log.h"
#include "HXCore/BuildConfig.h"

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

#if HX_PLATFORM_WINDOWS
#include <windows.h>
#endif
#if HX_PLATFORM_ANDROID
#include <android/log.h>
#endif

namespace hx {
namespace {

std::mutex g_mutex;
std::deque<LogLine> g_lines;
std::ofstream g_file;
bool g_hasFile = false;
bool g_console = true;

constexpr size_t kMaxBufferedLines = 2000;

std::filesystem::path PathFromUtf8(const std::string& path) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(path.data()), path.size()));
}

std::string Timestamp() {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto seconds = system_clock::to_time_t(now);
    const auto millis = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
    std::tm local{};
#if HX_PLATFORM_WINDOWS
    localtime_s(&local, &seconds);
#else
    localtime_r(&seconds, &local);
#endif
    char buffer[32] = {};
    std::snprintf(buffer, sizeof(buffer), "%02d:%02d:%02d.%03d", local.tm_hour, local.tm_min,
                  local.tm_sec, static_cast<int>(millis));
    return buffer;
}

} // namespace

void Log::Init(const std::string& filePath, bool console) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_console = console;
    g_lines.clear();
    if (g_file.is_open()) g_file.close();
    g_hasFile = false;
    if (!filePath.empty()) {
        g_file.open(PathFromUtf8(filePath), std::ios::out | std::ios::trunc);
        g_hasFile = g_file.is_open();
    }
}

void Log::EnableConsole(const std::wstring& title) {
#if HX_PLATFORM_WINDOWS
    if (!GetConsoleWindow()) {
        AllocConsole();
    }
    SetConsoleTitleW(title.c_str());
    SetConsoleOutputCP(CP_UTF8);
    FILE* stream = nullptr;
    freopen_s(&stream, "CONOUT$", "w", stdout);
    freopen_s(&stream, "CONOUT$", "w", stderr);
    g_console = true;
    std::fputs("HXEngine 实时日志控制台\n", stdout);
    std::fflush(stdout);
#else
    (void)title;
#endif
}

void Log::Shutdown() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file.is_open()) {
        g_file.flush();
        g_file.close();
    }
    g_hasFile = false;
}

const char* Log::LevelName(LogLevel level) {
    switch (level) {
        case LogLevel::Trace: return "跟踪";
        case LogLevel::Info: return "信息";
        case LogLevel::Warn: return "警告";
        case LogLevel::Error: return "错误";
    }
    return "INFO";
}

void Log::Write(LogLevel level, const char* format, ...) {
    char message[4096] = {};
    va_list args;
    va_start(args, format);
    std::vsnprintf(message, sizeof(message), format, args);
    va_end(args);

    const std::string timestamp = Timestamp();
    std::string line;
    line.reserve(std::strlen(message) + 32);
    line += timestamp;
    line += " [";
    line += LevelName(level);
    line += "] ";
    line += message;

    if (g_console) {
        std::fputs(line.c_str(), stdout);
        std::fputc('\n', stdout);
        std::fflush(stdout);
    }
#if HX_PLATFORM_WINDOWS
    OutputDebugStringA(line.c_str());
    OutputDebugStringA("\n");
#elif HX_PLATFORM_ANDROID
    __android_log_print(ANDROID_LOG_INFO, "HXEngine", "%s", line.c_str());
#endif

    std::lock_guard<std::mutex> lock(g_mutex);
    g_lines.push_back({timestamp, level, message});
    if (g_lines.size() > kMaxBufferedLines) g_lines.pop_front();
    if (g_hasFile) {
        g_file << line << '\n';
        g_file.flush();
    }
}

std::vector<LogLine> Log::Snapshot() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return {g_lines.begin(), g_lines.end()};
}

void Log::Clear() {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_lines.clear();
}

} // namespace hx
