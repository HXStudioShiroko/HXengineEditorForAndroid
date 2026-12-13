#include "HXEditor/AssetImporter.h"
#include "HXEditor/SkeletalImporter.h"
#include "HXEditor/TextureExtractor.h"

#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"
#include "HXCore/Process.h"
#include "HXRender/Image.h"
#include "HXRender/Model.h"
#include "HXRender/SkeletalModel.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <sstream>

namespace hx {
namespace {

std::filesystem::path FsPath(const std::string& path) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(path.data()), path.size()));
}

std::string PathToUtf8(const std::filesystem::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

std::string Stem(const std::string& path) {
    std::filesystem::path p = FsPath(path);
    std::string stem = PathToUtf8(p.stem());
    if (stem.empty()) stem = "asset";
    for (char& c : stem) {
        if (c == ' ' || c == '\t') c = '_';
    }
    return stem;
}

std::string Extension(const std::string& path) {
    std::string ext = PathToUtf8(FsPath(path).extension());
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

bool EnsureDirectory(const std::string& path) {
    std::error_code ec;
    std::filesystem::create_directories(FsPath(path), ec);
    return !ec;
}

std::string UniquePath(const std::string& directory, const std::string& stem, const std::string& extension) {
    std::string candidate = FileSystem::Join(directory, stem + extension);
    int suffix = 1;
    while (FileSystem::Exists(candidate)) {
        candidate = FileSystem::Join(directory, stem + "_" + std::to_string(suffix++) + extension);
    }
    return candidate;
}

int CountFrames(const std::string& directory) {
    int count = 0;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(FsPath(directory), ec)) {
        if (!entry.is_regular_file()) continue;
        std::string ext = PathToUtf8(entry.path().extension());
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext == ".bmp") ++count;
    }
    return count;
}

bool CopyFile(const std::string& from, const std::string& to) {
    std::error_code ec;
    std::filesystem::copy_file(FsPath(from), FsPath(to), std::filesystem::copy_options::overwrite_existing, ec);
    return !ec;
}

bool ScaleObjVertices(const std::string& path, float scale, std::string& error) {
    if (std::abs(scale - 1.0f) < 1e-8f) return true;
    const std::string text = FileSystem::ReadText(path);
    if (text.empty()) {
        error = "OBJ 文件为空";
        return false;
    }
    std::istringstream input(text);
    std::ostringstream output;
    output << std::setprecision(9);
    std::string line;
    while (std::getline(input, line)) {
        if (line.size() > 2 && line[0] == 'v' && line[1] == ' ') {
            std::istringstream values(line.substr(2));
            float x = 0.0f, y = 0.0f, z = 0.0f;
            values >> x >> y >> z;
            output << "v " << x * scale << ' ' << y * scale << ' ' << z * scale << '\n';
        } else {
            output << line << '\n';
        }
    }
    if (!FileSystem::WriteText(path, output.str())) {
        error = "写入缩放后的 OBJ 失败";
        return false;
    }
    return true;
}

ImportResult Failure(const std::string& message) {
    ImportResult result;
    result.Message = message;
    return result;
}

} // namespace

ImportResult AssetImporter::ImportImage(Project& project, AssetDatabase& assets, const std::string& source,
                                        const Toolchain& toolchain) {
    if (!project.IsLoaded()) return Failure("请先打开项目");
    const std::string images = project.Resolve("Assets/Images");
    if (!EnsureDirectory(images)) return Failure("无法创建 Assets/Images");

    const std::string stem = Stem(source);
    if (Extension(source) == ".gif") {
        if (toolchain.Ffmpeg.empty() || !FileSystem::Exists(toolchain.Ffmpeg)) {
            return Failure("未配置 ffmpeg，无法导入 GIF");
        }
        const std::string frameDir = UniquePath(images, stem + "_frames", "");
        if (!EnsureDirectory(frameDir)) return Failure("无法创建 GIF 帧目录");
        const std::string pattern = FileSystem::Join(frameDir, "frame_%05d.bmp");
        const std::string command = QuoteArgument(toolchain.Ffmpeg) + " -y -loglevel error -i " +
                                    QuoteArgument(source) + " -vf \"fps=12\" -start_number 1 " +
                                    QuoteArgument(pattern);
        uint32_t exitCode = 0;
        std::string output;
        if (!RunProcess(command, exitCode, &output) || exitCode != 0) {
            return Failure("GIF 抽帧失败：" + output);
        }
        const int frames = CountFrames(frameDir);
        if (frames <= 0) return Failure("GIF 没有可用帧");
        const std::string firstFrame = FileSystem::Join(frameDir, "frame_00001.bmp");
        ImportResult result;
        result.Success = true;
        result.Message = "GIF 已导入：" + std::to_string(frames) + " 帧 @ 12 FPS";
        result.Entry = assets.Add(AssetType::Image, stem, project.Relative(firstFrame),
                                  "frames=" + std::to_string(frames) + ";fps=12;frameDir=" +
                                      project.Relative(frameDir) + ";gif=1");
        assets.Save();
        return result;
    }

    const std::string destination = UniquePath(images, stem, ".bmp");
    if (Extension(source) == ".bmp") {
        if (!CopyFile(source, destination)) return Failure("复制 BMP 失败");
    } else {
        if (toolchain.Ffmpeg.empty() || !FileSystem::Exists(toolchain.Ffmpeg)) {
            return Failure("未配置 ffmpeg，无法把图片转换为 BMP");
        }
        const std::string command = QuoteArgument(toolchain.Ffmpeg) +
                                    " -y -loglevel error -i " + QuoteArgument(source) + " -frames:v 1 " +
                                    QuoteArgument(destination);
        uint32_t exitCode = 0;
        std::string output;
        if (!RunProcess(command, exitCode, &output) || exitCode != 0) {
            return Failure("ffmpeg 图片转换失败：" + output);
        }
    }

    TexturePixels pixels;
    if (!LoadBmpFile(destination, pixels)) return Failure("转换后的 BMP 无法读取");

    ImportResult result;
    result.Success = true;
    result.Message = "图片已导入：" + destination;
    result.Entry = assets.Add(AssetType::Image, stem, project.Relative(destination),
                              "width=" + std::to_string(pixels.Width) + ";height=" + std::to_string(pixels.Height));
    assets.Save();
    return result;
}

ImportResult AssetImporter::ImportModel(Project& project, AssetDatabase& assets, const std::string& source,
                                        const Toolchain& toolchain, const ModelImportOptions& options) {
    if (!project.IsLoaded()) return Failure("请先打开项目");
    const std::string extension = Extension(source);
    if (extension != ".obj" && extension != ".fbx" && extension != ".gltf" && extension != ".glb" &&
        extension != ".dae" && extension != ".pmx" && extension != ".pmd") {
        return Failure("模型导入支持 OBJ / FBX / glTF / GLB / DAE / PMX / PMD");
    }
    const std::string models = project.Resolve("Assets/Models");
    if (!EnsureDirectory(models)) return Failure("无法创建 Assets/Models");

    if (extension == ".obj") {
        const std::string destination = UniquePath(models, Stem(source), ".obj");
        if (!CopyFile(source, destination)) return Failure("复制 OBJ 失败");
        const float unitScale = ModelUnitScale(options.Unit);
        const float userScale = options.ApplyScale ? std::clamp(options.Scale, 0.0001f, 10000.0f) : 1.0f;
        const float finalScale = unitScale * userScale;
        std::string error;
        if (!ScaleObjVertices(destination, finalScale, error)) return Failure(error);
        ModelData model;
        if (!LoadObj(destination, model, error)) return Failure("OBJ 解析失败：" + error);
        ImportResult result;
        result.Success = true;
        result.Message = "模型已导入：" + destination;
        result.Entry = assets.Add(AssetType::Model, Stem(source), project.Relative(destination),
                                  "vertices=" + std::to_string(model.Vertices.size()) +
                                      ";indices=" + std::to_string(model.Indices.size()) +
                                      ";unit=" + std::to_string(static_cast<int>(options.Unit)) +
                                      ";scale=" + std::to_string(finalScale));
        assets.Save();
        return result;
    }

    const std::string destination = UniquePath(models, Stem(source), ".hxskel");
    std::string error;
    if (!BakeAssimpModel(source, destination, 24.0f, options, error)) return Failure(error);
    SkeletalData skeletal;
    if (!LoadSkeletal(destination, skeletal)) return Failure("烘焙后的骨骼模型无法读取");

    const std::string images = project.Resolve("Assets/Images");
    EnsureDirectory(images);
    std::string textureRelative;
    std::string textureError;
    const std::string textureDestination = UniquePath(images, Stem(source) + "_texture", ".bmp");
    if (ExtractAssimpTexture(source, textureDestination, toolchain.Ffmpeg, textureError)) {
        textureRelative = project.Relative(textureDestination);
        assets.Add(AssetType::Image, Stem(source) + "_贴图", textureRelative, "embedded=1;source=" + Stem(source));
        HX_LOG_INFO("模型贴图已提取：%s", textureRelative.c_str());
    } else if (!textureError.empty()) {
        HX_LOG_WARN("模型贴图未提取：%s", textureError.c_str());
    }

    ImportResult result;
    result.Success = true;
    result.Message = "骨骼模型已导入：" + std::to_string(skeletal.Frames.size()) + " 帧，" +
                     std::to_string(skeletal.Submeshes.size()) + " 子网格" +
                     (textureRelative.empty() ? "" : "，贴图 " + textureRelative);
    std::string meta = "skeletal=1;frames=" + std::to_string(skeletal.Frames.size()) + ";fps=" +
                       std::to_string(skeletal.Fps) + ";submeshes=" +
                       std::to_string(skeletal.Submeshes.size()) + ";unit=" +
                       std::to_string(static_cast<int>(options.Unit)) + ";scale=" +
                       std::to_string(options.ApplyScale ? options.Scale : 1.0f) + ";merged=" +
                       std::to_string(options.MergeMeshes ? 1 : 0);
    if (!textureRelative.empty()) meta += ";texture=" + textureRelative;
    result.Entry = assets.Add(AssetType::Model, Stem(source), project.Relative(destination), meta);
    assets.Save();
    return result;
}

ImportResult AssetImporter::ImportVideo(Project& project, AssetDatabase& assets, const std::string& source,
                                        const Toolchain& toolchain, int fps, int maxWidth) {    if (!project.IsLoaded()) return Failure("请先打开项目");
    if (toolchain.Ffmpeg.empty() || !FileSystem::Exists(toolchain.Ffmpeg)) {
        return Failure("未配置 ffmpeg，无法导入/转码视频");
    }
    const int safeFps = std::clamp(fps, 1, 60);
    const int safeWidth = std::clamp(maxWidth, 320, 1920);
    const std::string stem = Stem(source);
    const std::string directory = UniquePath(project.Resolve("Assets/Videos"), stem, "");
    const std::string framesDirectory = FileSystem::Join(directory, "frames");
    if (!EnsureDirectory(framesDirectory)) return Failure("无法创建视频帧目录");

    // Keep an H.264 copy so the source codec is always recoverable and can be
    // played by an external player if a platform lacks the frame cache.
    const std::string transcoded = FileSystem::Join(directory, "source.mp4");
    std::string output;
    uint32_t exitCode = 0;
    std::string transcode = QuoteArgument(toolchain.Ffmpeg) + " -y -loglevel error -i " + QuoteArgument(source) +
                            " -c:v libx264 -preset veryfast -crf 20 -c:a aac -movflags +faststart " +
                            QuoteArgument(transcoded);
    RunProcess(transcode, exitCode, &output);
    if (exitCode != 0 || !FileSystem::Exists(transcoded)) {
        transcode = QuoteArgument(toolchain.Ffmpeg) + " -y -loglevel error -i " + QuoteArgument(source) +
                    " -c:v libx264 -preset veryfast -crf 20 -an -movflags +faststart " + QuoteArgument(transcoded);
        RunProcess(transcode, exitCode, &output);
    }

    const std::string framePattern = FileSystem::Join(framesDirectory, "frame_%05d.bmp");
    const std::string filter = "fps=" + std::to_string(safeFps) + ",scale=" + std::to_string(safeWidth) + ":-2";
    const std::string command = QuoteArgument(toolchain.Ffmpeg) + " -y -loglevel error -i " +
                                QuoteArgument(source) + " -vf " + QuoteArgument(filter) + " -start_number 1 " +
                                QuoteArgument(framePattern);
    const bool started = RunProcess(command, exitCode, &output);
    const int frameCount = CountFrames(framesDirectory);
    if (!started || exitCode != 0 || frameCount <= 0) {
        return Failure("ffmpeg 视频帧提取失败：" + output);
    }

    ImportResult result;
    result.Success = true;
    result.Message = "视频已导入：" + std::to_string(frameCount) + " 帧 @ " + std::to_string(safeFps) + " 帧/秒";
    const std::string meta = "fps=" + std::to_string(safeFps) + ";frames=" + std::to_string(frameCount) +
                             ";fit=fill;source=" + project.Relative(transcoded);
    result.Entry = assets.Add(AssetType::Video, stem, project.Relative(framesDirectory), meta);
    assets.Save();
    return result;
}

ImportResult AssetImporter::Import2DAnimation(Project& project, AssetDatabase& assets, const std::string& source,
                                              const Toolchain& toolchain) {
    try {
    if (!project.IsLoaded()) return Failure("请先打开项目");
    const std::string ext = Extension(source);
    if (ext != ".moc3" && ext != ".skel" && ext != ".json") {
        return Failure("2D 动画导入支持 Spine 4.2 (.json/.skel + .atlas) 或 Live2D (.moc3)");
    }
    const std::string stem = Stem(source);
    const std::string root = project.Resolve("Assets/Animations");
    if (!EnsureDirectory(root)) return Failure("无法创建 Assets/Animations");
    HX_LOG_INFO("[2D导入] 根目录=%s", root.c_str());
    const std::string folder = UniquePath(root, stem, "");
    if (!EnsureDirectory(folder)) return Failure("无法创建 2D 动画目录");
    HX_LOG_INFO("[2D导入] 目录=%s", folder.c_str());

    const std::filesystem::path sourcePath = FsPath(source);
    const std::filesystem::path sourceDir = sourcePath.parent_path();
    std::error_code ec;
    std::string atlasName;
    std::string skeletonName;
    for (const auto& entry : std::filesystem::directory_iterator(sourceDir, ec)) {
        if (!entry.is_regular_file()) continue;
        const std::string name = PathToUtf8(entry.path().filename());
        const std::string entryExt = Extension(name);
        if (entryExt == ".atlas" && atlasName.empty()) atlasName = name;
        if ((entryExt == ".skel" || entryExt == ".json") &&
            name == PathToUtf8(sourcePath.filename())) {
            skeletonName = name;
        }
        const bool sameStem = name.rfind(stem, 0) == 0;
        const bool companion = entryExt == ".atlas" || entryExt == ".png" || entryExt == ".jpg" ||
                               entryExt == ".jpeg" || entryExt == ".json" || entryExt == ".skel" ||
                               entryExt == ".moc3";
        if (sameStem && companion) {
            CopyFile(PathToUtf8(entry.path()), FileSystem::Join(folder, name));
        } else if (entryExt == ".atlas" || entryExt == ".png" || entryExt == ".jpg" || entryExt == ".jpeg") {
            // Spine atlases/pages are often named after the character rather than
            // the selected .skel/.json file. Keep all pages in the same folder.
            CopyFile(PathToUtf8(entry.path()), FileSystem::Join(folder, name));
        }
    }

    std::string preview;
    std::string previewSource;
    std::string previewExt;
    uintmax_t previewSize = 0;
    for (const auto& entry : std::filesystem::directory_iterator(FsPath(folder), ec)) {
        if (!entry.is_regular_file()) continue;
        const std::string entryExt = Extension(PathToUtf8(entry.path()));
        if (entryExt != ".png" && entryExt != ".jpg" && entryExt != ".jpeg" && entryExt != ".bmp") continue;
        std::error_code sizeError;
        const uintmax_t fileSize = std::filesystem::file_size(entry.path(), sizeError);
        if (sizeError) continue;
        if (fileSize >= previewSize) {
            previewSource = PathToUtf8(entry.path());
            previewExt = entryExt;
            previewSize = fileSize;
        }
    }
    if (!previewSource.empty()) {
        const std::string imageDir = project.Resolve("Assets/Images");
        EnsureDirectory(imageDir);
        const std::string previewPath = UniquePath(imageDir, stem + "_preview", ".bmp");
        if (previewExt == ".bmp") {
            CopyFile(previewSource, previewPath);
        } else if (!toolchain.Ffmpeg.empty() && FileSystem::Exists(toolchain.Ffmpeg)) {
            uint32_t exitCode = 0;
            std::string output;
            const std::string command = QuoteArgument(toolchain.Ffmpeg) + " -y -loglevel error -i " +
                                        QuoteArgument(previewSource) + " -frames:v 1 " +
                                        QuoteArgument(previewPath);
            RunProcess(command, exitCode, &output);
        }
        if (FileSystem::Exists(previewPath)) {
            preview = project.Relative(previewPath);
            assets.Add(AssetType::Image, stem + "_预览", preview, "animation_preview=1");
        }
    }

    const std::string kind = ext == ".moc3" ? "live2d" : "spine";
    if (preview.empty() && !toolchain.Ffmpeg.empty() && FileSystem::Exists(toolchain.Ffmpeg)) {
        const std::string imageDir = project.Resolve("Assets/Images");
        EnsureDirectory(imageDir);
        const std::string placeholder = UniquePath(imageDir, stem + "_placeholder", ".bmp");
        uint32_t exitCode = 0;
        std::string output;
        const std::string command = QuoteArgument(toolchain.Ffmpeg) +
                                    " -y -loglevel error -f lavfi -i color=c=magenta:s=64x64 -frames:v 1 " +
                                    QuoteArgument(placeholder);
        RunProcess(command, exitCode, &output);
        if (FileSystem::Exists(placeholder)) {
            preview = project.Relative(placeholder);
            assets.Add(AssetType::Image, stem + "_占位图", preview, "animation_preview=1");
        }
    }
    const std::string meta = "animation=" + kind + ";source=" + project.Relative(FileSystem::Join(folder, PathToUtf8(sourcePath.filename()))) +
                             ";folder=" + project.Relative(folder) +
                             (atlasName.empty() ? "" : ";atlas=" + project.Relative(FileSystem::Join(folder, atlasName))) +
                             (skeletonName.empty() ? "" : ";skeleton=" + project.Relative(FileSystem::Join(folder, skeletonName))) +
                             (preview.empty() ? "" : ";preview=" + preview);
    ImportResult result;
    result.Success = true;
    if (kind == "spine") {
        result.Message = "Spine 4.2 动画已导入：" + folder +
                         "\n加入 2D 场景后会使用内置 spine-cpp 播放骨骼动画；可设置层级、缩放和点击场景。";
    } else {
        result.Message = "Live2D MOC3 资产已导入：" + folder +
                         "\n当前使用预览图作为背景/按钮；MOC3 交互播放需要 Cubism Core 运行时。";
    }
    result.Entry = assets.Add(AssetType::Animation2D, stem, preview.empty() ? project.Relative(folder) : preview, meta);
    assets.Save();
    return result;
    } catch (const std::exception& error) {
        HX_LOG_ERROR("[2D导入] 异常：%s", error.what());
        return Failure(std::string("2D 动画导入失败：") + error.what());
    }
}

} // namespace hx
