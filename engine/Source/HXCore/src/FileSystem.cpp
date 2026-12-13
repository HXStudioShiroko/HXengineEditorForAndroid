#include "HXCore/FileSystem.h"
#include "HXCore/BuildConfig.h"
#include "HXCore/Platform.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#if HX_PLATFORM_ANDROID
#include <android/asset_manager.h>
#endif

namespace hx::FileSystem {
namespace {

#if HX_PLATFORM_ANDROID
AAssetManager* g_assetManager = nullptr;
#endif

std::filesystem::path PathFromUtf8(const std::string& path) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(path.data()), path.size()));
}

std::string PathToUtf8(const std::filesystem::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

#if HX_PLATFORM_ANDROID
bool ReadAsset(const std::string& path, std::vector<uint8_t>& out) {
    if (!g_assetManager) return false;
    AAsset* asset = AAssetManager_open(g_assetManager, path.c_str(), AASSET_MODE_BUFFER);
    if (!asset) return false;
    const off64_t length = AAsset_getLength64(asset);
    out.resize(static_cast<size_t>(length));
    const int read = AAsset_read(asset, out.data(), out.size());
    AAsset_close(asset);
    return read >= 0;
}
#endif

} // namespace

void SetAssetManager(void* assetManager) {
#if HX_PLATFORM_ANDROID
    g_assetManager = reinterpret_cast<AAssetManager*>(assetManager);
#else
    (void)assetManager;
#endif
}

std::string Join(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    const char last = a.back();
    if (last == '/' || last == '\\') return a + b;
    return a + "/" + b;
}

std::string Normalize(const std::string& path) {
    return PathToUtf8(PathFromUtf8(path).lexically_normal());
}

bool Exists(const std::string& path) {
    std::error_code ec;
    if (std::filesystem::exists(PathFromUtf8(path), ec)) return true;
#if HX_PLATFORM_ANDROID
    if (g_assetManager && !path.empty() && path[0] != '/') {
        AAsset* asset = AAssetManager_open(g_assetManager, path.c_str(), AASSET_MODE_UNKNOWN);
        if (asset) {
            AAsset_close(asset);
            return true;
        }
    }
#endif
    return false;
}

std::vector<uint8_t> ReadBinary(const std::string& path) {
    std::ifstream file(PathFromUtf8(path), std::ios::binary | std::ios::ate);
    if (file.is_open()) {
        const std::streamoff size = file.tellg();
        file.seekg(0, std::ios::beg);
        std::vector<uint8_t> data(static_cast<size_t>(size));
        if (size > 0) file.read(reinterpret_cast<char*>(data.data()), size);
        return data;
    }
#if HX_PLATFORM_ANDROID
    std::vector<uint8_t> data;
    if (ReadAsset(path, data)) return data;
#endif
    return {};
}

std::string ReadText(const std::string& path) {
    const std::vector<uint8_t> data = ReadBinary(path);
    return std::string(reinterpret_cast<const char*>(data.data()), data.size());
}

bool WriteBinary(const std::string& path, const void* data, size_t size) {
    const std::filesystem::path fsPath = PathFromUtf8(path);
    std::error_code ec;
    if (fsPath.has_parent_path()) std::filesystem::create_directories(fsPath.parent_path(), ec);
    std::ofstream file(fsPath, std::ios::binary | std::ios::trunc);
    if (!file.is_open()) return false;
    if (size > 0) file.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    return file.good();
}

bool WriteText(const std::string& path, const std::string& text) {
    return WriteBinary(path, text.data(), text.size());
}

std::string ExecutableDir() {
    return Platform::ExecutableDir();
}

} // namespace hx::FileSystem
