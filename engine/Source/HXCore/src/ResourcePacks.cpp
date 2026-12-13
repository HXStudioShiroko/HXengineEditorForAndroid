#include "HXCore/ResourcePacks.h"

#include "HXCore/BuildConfig.h"
#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"
#include "HXCore/Process.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>

namespace hx::ResourcePacks {
namespace {

std::filesystem::path PathFromUtf8(const std::string& path) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(path.data()), path.size()));
}

std::string PathToUtf8(const std::filesystem::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

bool IsPackName(const std::string& name) {
    if (name.size() < 9) return false;
    std::string lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower.rfind("main", 0) != 0) return false;
    if (lower.size() < 4 || lower.substr(lower.size() - 4) != ".obb") return false;
    return lower.size() > 8;
}

std::string FindSevenZip(const std::string& executableDir) {
    const std::string candidates[] = {
        FileSystem::Join(executableDir, "7z.exe"),
        FileSystem::Join(executableDir, "Tools/7z.exe"),
        "C:/Program Files/7-Zip/7z.exe",
        "C:/Program Files (x86)/7-Zip/7z.exe",
    };
    for (const std::string& candidate : candidates) {
        if (FileSystem::Exists(candidate)) return candidate;
    }
    return {};
}

bool CacheValid(const std::string& cacheRoot, const std::vector<std::string>& packs) {
    if (!FileSystem::Exists(FileSystem::Join(cacheRoot, "main.hxproj"))) return false;
    std::string stamp;
    for (const std::string& pack : packs) {
        std::error_code ec;
        stamp += pack + ":" + std::to_string(std::filesystem::file_size(PathFromUtf8(pack), ec)) + ";";
    }
    const std::string stampPath = FileSystem::Join(cacheRoot, ".hxpack");
    if (FileSystem::ReadText(stampPath) != stamp) return false;
    return true;
}

} // namespace

std::vector<std::string> FindPacks(const std::string& executableDir) {
    std::vector<std::string> packs;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(PathFromUtf8(executableDir), ec)) {
        if (!entry.is_regular_file()) continue;
        const std::string name = PathToUtf8(entry.path().filename());
        if (IsPackName(name)) packs.push_back(PathToUtf8(entry.path()));
    }
    std::sort(packs.begin(), packs.end());
    return packs;
}

bool Mount(const std::string& executableDir, std::string& projectRoot) {
#if HX_PLATFORM_ANDROID
    (void)executableDir;
    (void)projectRoot;
    return false;
#else
    const std::vector<std::string> packs = FindPacks(executableDir);
    if (packs.empty()) return false;

    const std::string sevenZip = FindSevenZip(executableDir);
    if (sevenZip.empty()) {
        HX_LOG_WARN("发现资源包，但缺少 7z.exe，无法挂载：%s", executableDir.c_str());
        return false;
    }

    const std::string cacheRoot = FileSystem::Join(executableDir, "Cache");
    std::error_code ec;
    std::filesystem::create_directories(PathFromUtf8(cacheRoot), ec);
    if (ec) return false;
    if (CacheValid(cacheRoot, packs)) {
        projectRoot = cacheRoot;
        return true;
    }

    HX_LOG_INFO("正在挂载资源包：%u 个", static_cast<unsigned>(packs.size()));
    for (const std::string& pack : packs) {
        const std::string command = QuoteArgument(sevenZip) + " x -y -o" + QuoteArgument(cacheRoot) + " " +
                                    QuoteArgument(pack);
        uint32_t exitCode = 0;
        std::string output;
        if (!RunProcess(command, exitCode, &output) || exitCode != 0) {
            HX_LOG_ERROR("资源包解压失败：%s", PathToUtf8(PathFromUtf8(pack).filename()).c_str());
            return false;
        }
    }
    if (!FileSystem::Exists(FileSystem::Join(cacheRoot, "main.hxproj"))) {
        HX_LOG_ERROR("资源包中没有 main.hxproj");
        return false;
    }

    std::string stamp;
    for (const std::string& pack : packs) {
        std::error_code sizeError;
        stamp += pack + ":" + std::to_string(std::filesystem::file_size(PathFromUtf8(pack), sizeError)) + ";";
    }
    FileSystem::WriteText(FileSystem::Join(cacheRoot, ".hxpack"), stamp);
    projectRoot = cacheRoot;
    HX_LOG_INFO("资源包已挂载到：%s", cacheRoot.c_str());
    return true;
#endif
}

} // namespace hx::ResourcePacks
