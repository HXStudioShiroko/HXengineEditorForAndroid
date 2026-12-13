#include "HXCore/Project.h"

#include "HXCore/BuildConfig.h"
#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace hx {
namespace {

std::string Trim(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::string LowerExtension(const std::string& path) {
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos) return {};
    std::string ext = path.substr(dot);
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

std::filesystem::path PathFromUtf8(const std::string& path) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(path.data()), path.size()));
}

std::string PathToUtf8(const std::filesystem::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

} // namespace

bool Project::Load(const std::string& path) {
    std::filesystem::path fsPath = PathFromUtf8(path);
    std::error_code ec;
    if (std::filesystem::is_directory(fsPath, ec)) fsPath /= "main.hxproj";
    std::string text;
    if (std::filesystem::exists(fsPath, ec)) {
        std::ifstream file(fsPath, std::ios::binary);
        if (!file.is_open()) return false;
        std::stringstream stream;
        stream << file.rdbuf();
        text = stream.str();
    } else if (FileSystem::Exists(path)) {
        text = FileSystem::ReadText(path);
        fsPath = PathFromUtf8(path);
    }
    if (text.empty()) {
        HX_LOG_ERROR("项目文件不存在：%s", PathToUtf8(fsPath).c_str());
        return false;
    }

    Name.clear();
    Root = PathToUtf8(fsPath.parent_path());
    if (Root.empty()) Root = ".";
    File = PathToUtf8(fsPath);
    ScenePath = "Config/Scenes.hxscene";
    AssetRoot = "Assets";
    PackPrefix = "main";
    PackSizeMB = 1024;
    Version = 1;
    AndroidPackage = "com.hxengine.runtime";
    AndroidAppName.clear();
    AndroidIcon.clear();

    std::string line;
    std::istringstream stream(text);
    while (std::getline(stream, line)) {
        line = Trim(line);
        if (line.empty() || line[0] == '#' || line[0] == '[' || line[0] == ';') continue;
        const size_t equals = line.find('=');
        if (equals == std::string::npos) continue;
        const std::string key = Trim(line.substr(0, equals));
        const std::string value = Trim(line.substr(equals + 1));
        if (key == "Name") Name = value;
        else if (key == "Version") Version = std::max(1, std::atoi(value.c_str()));
        else if (key == "Scene") ScenePath = value;
        else if (key == "Assets") AssetRoot = value;
        else if (key == "PackPrefix") PackPrefix = value.empty() ? "main" : value;
        else if (key == "PackSizeMB") PackSizeMB = std::max(16, std::atoi(value.c_str()));
        else if (key == "AndroidPackage") AndroidPackage = value;
        else if (key == "AndroidAppName") AndroidAppName = value;
        else if (key == "AndroidIcon") AndroidIcon = value;
    }
    if (Name.empty()) Name = PathToUtf8(fsPath.parent_path().filename());
    if (AndroidPackage.empty()) AndroidPackage = "com.hxengine.runtime";
    if (AndroidAppName.empty()) AndroidAppName = Name;
    if (Root.empty() || File.empty()) return false;

    HX_LOG_INFO("已打开项目：%s | 根目录 %s", Name.c_str(), Root.c_str());
    return true;
}

bool Project::Save() const {
    if (Root.empty()) return false;
    std::ostringstream stream;
    stream << "# HXEngine project\n";
    stream << "Version=" << Version << "\n";
    stream << "Name=" << Name << "\n";
    stream << "Scene=" << ScenePath << "\n";
    stream << "Assets=" << AssetRoot << "\n";
    stream << "PackPrefix=" << PackPrefix << "\n";
    stream << "PackSizeMB=" << PackSizeMB << "\n";
    stream << "AndroidPackage=" << (AndroidPackage.empty() ? "com.hxengine.runtime" : AndroidPackage) << "\n";
    stream << "AndroidAppName=" << (AndroidAppName.empty() ? Name : AndroidAppName) << "\n";
    stream << "AndroidIcon=" << AndroidIcon << "\n";
    const std::string file = File.empty() ? FileSystem::Join(Root, "main.hxproj") : File;
    if (!FileSystem::WriteText(file, stream.str())) return false;
    return true;
}

bool Project::Create(const std::string& root, const std::string& name, Project& out) {
    if (root.empty()) return false;
    std::error_code ec;
    const std::filesystem::path rootPath = PathFromUtf8(root);
    std::filesystem::create_directories(rootPath, ec);
    if (ec) return false;
    std::filesystem::create_directories(rootPath / "Assets" / "Images", ec);
    std::filesystem::create_directories(rootPath / "Assets" / "Models", ec);
    std::filesystem::create_directories(rootPath / "Assets" / "Videos", ec);
    std::filesystem::create_directories(rootPath / "Config", ec);
    if (ec) return false;

    out = {};
    out.Name = name.empty() ? PathToUtf8(rootPath.filename()) : name;
    out.Root = PathToUtf8(rootPath);
    out.File = PathToUtf8(rootPath / "main.hxproj");
    out.ScenePath = "Config/Scenes.hxscene";
    out.AssetRoot = "Assets";
    out.PackPrefix = "main";
    out.PackSizeMB = 1024;
    out.Version = 1;
    out.AndroidPackage = "com.hxengine.runtime";
    out.AndroidAppName = out.Name;
    out.AndroidIcon.clear();
    if (!out.Save()) return false;

    const std::string manifest = out.AssetsFile();
    if (!FileSystem::Exists(manifest)) {
        FileSystem::WriteText(manifest, "HXASSETS\t1\n");
    }
    HX_LOG_INFO("已新建项目：%s | %s", out.Name.c_str(), out.Root.c_str());
    return true;
}

std::string Project::Resolve(const std::string& relativePath) const {
    if (relativePath.empty()) return Root;
    if (relativePath.size() > 2 && relativePath[1] == ':') return relativePath;
    if (Root == "." || Root.empty()) {
        std::string result = relativePath;
        while (result.rfind("./", 0) == 0) result.erase(0, 2);
        std::replace(result.begin(), result.end(), '\\', '/');
        return result;
    }
    if (!Root.empty() && relativePath.rfind(Root, 0) == 0) return relativePath;
    if (!relativePath.empty() && (relativePath[0] == '/' || relativePath[0] == '\\')) return relativePath;
    return FileSystem::Join(Root, relativePath);
}

std::string Project::Relative(const std::string& absolutePath) const {
    if (Root.empty()) return absolutePath;
    const std::string normalized = FileSystem::Normalize(absolutePath);
    const std::string rootNormalized = FileSystem::Normalize(Root);
    if (normalized.rfind(rootNormalized, 0) == 0) {
        std::string result = normalized.substr(rootNormalized.size());
        while (!result.empty() && (result[0] == '/' || result[0] == '\\')) result.erase(result.begin());
        std::replace(result.begin(), result.end(), '\\', '/');
        return result;
    }
    std::string result = normalized;
    std::replace(result.begin(), result.end(), '\\', '/');
    return result;
}

std::string Project::FindDefault() {
#if HX_PLATFORM_ANDROID
    if (FileSystem::Exists("main.hxproj")) return "main.hxproj";
#endif
    const std::string exeDir = FileSystem::ExecutableDir();
    const std::string candidates[] = {
        FileSystem::Join(exeDir, "main.hxproj"),
        FileSystem::Join(FileSystem::Join(exeDir, ".."), "main.hxproj"),
        FileSystem::Join(FileSystem::Join(FileSystem::Join(exeDir, ".."), ".."), "main.hxproj"),
    };
    for (const std::string& candidate : candidates) {
        if (FileSystem::Exists(candidate)) return candidate;
    }
    if (FileSystem::Exists("main.hxproj")) return "main.hxproj";
    return {};
}

bool Project::IsProjectPath(const std::string& path) {
    return LowerExtension(path) == ".hxproj";
}

} // namespace hx
