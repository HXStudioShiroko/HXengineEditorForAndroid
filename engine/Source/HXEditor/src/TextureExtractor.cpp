#include "HXEditor/TextureExtractor.h"

#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"
#include "HXCore/Process.h"

#include <assimp/material.h>
#include <assimp/scene.h>
#include <assimp/texture.h>
#include <assimp/postprocess.h>

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace hx {
namespace {

using ImportFn = const aiScene* (*)(const char*, unsigned int);
using ReleaseFn = void (*)(const aiScene*);
using ErrorFn = const char* (*)();
using GetTextureFn = aiReturn (*)(const aiMaterial*, aiTextureType, unsigned int, aiString*, aiTextureMapping*,
                                  unsigned int*, ai_real*, aiTextureOp*, aiTextureMapMode*, unsigned int*);

std::string FindAssimpDll() {
    const std::string exeDir = FileSystem::ExecutableDir();
    std::filesystem::path dir = std::filesystem::path(std::u8string(
        reinterpret_cast<const char8_t*>(exeDir.data()), exeDir.size()));
    for (int i = 0; i < 7; ++i) {
        const std::filesystem::path candidate = dir / "Tools" / "assimp" / "Assimp64.dll";
        std::error_code ec;
        if (std::filesystem::exists(candidate, ec)) {
            return std::string(reinterpret_cast<const char*>(candidate.u8string().c_str()));
        }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }
    return {};
}

std::filesystem::path FsPath(const std::string& path) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(path.data()), path.size()));
}

std::string PathToUtf8(const std::filesystem::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

bool WriteBmp32(const std::string& path, uint32_t width, uint32_t height, const aiTexel* pixels) {
    if (!pixels || width == 0 || height == 0) return false;
    const uint32_t rowBytes = width * 4;
    const uint32_t imageSize = rowBytes * height;
    const uint32_t fileSize = 54 + imageSize;
    std::vector<uint8_t> data(fileSize);
    data[0] = 'B';
    data[1] = 'M';
    std::memcpy(data.data() + 2, &fileSize, 4);
    const uint32_t offset = 54;
    std::memcpy(data.data() + 10, &offset, 4);
    const uint32_t headerSize = 40;
    std::memcpy(data.data() + 14, &headerSize, 4);
    std::memcpy(data.data() + 18, &width, 4);
    std::memcpy(data.data() + 22, &height, 4);
    const uint16_t planes = 1;
    const uint16_t bits = 32;
    std::memcpy(data.data() + 26, &planes, 2);
    std::memcpy(data.data() + 28, &bits, 2);
    std::memcpy(data.data() + 34, &imageSize, 4);
    for (uint32_t y = 0; y < height; ++y) {
        const aiTexel* src = pixels + static_cast<size_t>(height - 1 - y) * width;
        uint8_t* dst = data.data() + offset + static_cast<size_t>(y) * rowBytes;
        for (uint32_t x = 0; x < width; ++x) {
            dst[x * 4 + 0] = src[x].b;
            dst[x * 4 + 1] = src[x].g;
            dst[x * 4 + 2] = src[x].r;
            dst[x * 4 + 3] = src[x].a;
        }
    }
    return FileSystem::WriteBinary(path, data.data(), data.size());
}

bool ConvertWithFfmpeg(const std::string& ffmpeg, const std::string& input, const std::string& output,
                       std::string& error) {
    if (ffmpeg.empty() || !FileSystem::Exists(ffmpeg)) {
        error = "未配置 ffmpeg，无法转换嵌入贴图";
        return false;
    }
    uint32_t exitCode = 1;
    std::string outputText;
    const std::string command = QuoteArgument(ffmpeg) + " -y -loglevel error -i " + QuoteArgument(input) +
                                " -frames:v 1 " + QuoteArgument(output);
    if (!RunProcess(command, exitCode, &outputText) || exitCode != 0) {
        error = "ffmpeg 贴图转换失败：" + outputText;
        return false;
    }
    return FileSystem::Exists(output);
}

} // namespace

bool ExtractAssimpTexture(const std::string& source, const std::string& destinationBmp,
                          const std::string& ffmpeg, std::string& error) {
    error.clear();
    const std::string dllPath = FindAssimpDll();
    if (dllPath.empty()) {
        error = "未找到 Assimp64.dll";
        return false;
    }
    HMODULE module = LoadLibraryW(Utf8ToWide(dllPath).c_str());
    if (!module) {
        error = "Assimp64.dll 加载失败";
        return false;
    }
    ImportFn import = reinterpret_cast<ImportFn>(GetProcAddress(module, "aiImportFile"));
    ReleaseFn release = reinterpret_cast<ReleaseFn>(GetProcAddress(module, "aiReleaseImport"));
    ErrorFn getError = reinterpret_cast<ErrorFn>(GetProcAddress(module, "aiGetErrorString"));
    if (!import || !release) {
        FreeLibrary(module);
        error = "Assimp64.dll 缺少 C API";
        return false;
    }
    GetTextureFn getTexture =
        reinterpret_cast<GetTextureFn>(GetProcAddress(module, "aiGetMaterialTexture"));
    if (!getTexture) {
        FreeLibrary(module);
        error = "Assimp64.dll 缺少 aiGetMaterialTexture";
        return false;
    }
    const aiScene* scene = import(source.c_str(), aiProcess_Triangulate);
    if (!scene) {
        error = std::string("Assimp 读取贴图失败：") + (getError ? getError() : "");
        FreeLibrary(module);
        return false;
    }

    // GLB files often contain several material textures (small placeholders plus
    // the real 1K/2K texture). Choose the largest diffuse texture, not simply
    // the first material.
    int chosenMaterial = -1;
    int chosenTexture = -1;
    std::string chosenExternal;
    uint64_t chosenScore = 0;
    for (unsigned m = 0; m < scene->mNumMaterials; ++m) {
        aiString texturePath;
        if (getTexture(scene->mMaterials[m], aiTextureType_DIFFUSE, 0, &texturePath, nullptr, nullptr, nullptr,
                       nullptr, nullptr, nullptr) != aiReturn_SUCCESS) {
            continue;
        }
        const std::string path = texturePath.C_Str();
        if (path.empty()) continue;
        if (path[0] == '*') {
            const int index = std::atoi(path.c_str() + 1);
            if (index < 0 || index >= static_cast<int>(scene->mNumTextures)) continue;
            const aiTexture* texture = scene->mTextures[index];
            if (!texture || !texture->pcData) continue;
            const uint64_t score =
                texture->mHeight > 0
                    ? static_cast<uint64_t>(texture->mWidth) * texture->mHeight * 4
                    : static_cast<uint64_t>(texture->mWidth);
            if (score > chosenScore) {
                chosenScore = score;
                chosenMaterial = static_cast<int>(m);
                chosenTexture = index;
                chosenExternal.clear();
            }
        } else {
            const std::filesystem::path sourceDir = FsPath(source).parent_path();
            std::filesystem::path textureFile = FsPath(path);
            if (textureFile.is_relative()) textureFile = sourceDir / textureFile;
            std::error_code ec;
            if (!std::filesystem::exists(textureFile, ec)) continue;
            const uint64_t score = static_cast<uint64_t>(std::filesystem::file_size(textureFile, ec));
            if (!ec && score > chosenScore) {
                chosenScore = score;
                chosenMaterial = static_cast<int>(m);
                chosenTexture = -1;
                chosenExternal = PathToUtf8(textureFile);
            }
        }
    }
    if (chosenMaterial < 0) {
        release(scene);
        FreeLibrary(module);
        return false;
    }
    HX_LOG_INFO("模型贴图选择：材质 %d，嵌入纹理 %d，大小 %llu 字节", chosenMaterial, chosenTexture,
                static_cast<unsigned long long>(chosenScore));

    bool extracted = false;
    if (chosenTexture >= 0) {
        const aiTexture* texture = scene->mTextures[chosenTexture];
        if (texture->mHeight > 0 && texture->pcData) {
            extracted = WriteBmp32(destinationBmp, texture->mWidth, texture->mHeight,
                                   reinterpret_cast<const aiTexel*>(texture->pcData));
        } else {
            std::string extension = "png";
            if (texture->CheckFormat("jpg") || texture->CheckFormat("jpeg")) extension = "jpg";
            else if (texture->CheckFormat("bmp")) extension = "bmp";
            else if (texture->CheckFormat("tga")) extension = "tga";
            const std::string temp = destinationBmp + ".source." + extension;
            if (texture->mWidth > 0 && texture->pcData &&
                FileSystem::WriteBinary(temp, reinterpret_cast<const uint8_t*>(texture->pcData), texture->mWidth)) {
                extracted = ConvertWithFfmpeg(ffmpeg, temp, destinationBmp, error);
                std::error_code ec;
                std::filesystem::remove(FsPath(temp), ec);
            }
        }
    } else if (!chosenExternal.empty()) {
        const std::string ext = PathToUtf8(FsPath(chosenExternal).extension());
        if (ext == ".bmp" || ext == ".BMP") {
            std::error_code ec;
            std::filesystem::copy_file(FsPath(chosenExternal), FsPath(destinationBmp),
                                       std::filesystem::copy_options::overwrite_existing, ec);
            extracted = !ec;
        } else {
            extracted = ConvertWithFfmpeg(ffmpeg, chosenExternal, destinationBmp, error);
        }
    }

    release(scene);
    FreeLibrary(module);
    return extracted;
}

} // namespace hx
