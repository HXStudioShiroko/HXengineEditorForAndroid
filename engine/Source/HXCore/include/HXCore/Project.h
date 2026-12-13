#pragma once

#include <string>
#include <vector>

namespace hx {

// A .hxproj project. The canonical project file is <root>/main.hxproj; opening a
// directory opens that file. All asset paths stored in scenes/assets are
// relative to Root so the project can be moved between machines.
class Project {
public:
    std::string Name = "未命名项目";
    std::string Root;
    std::string File;
    std::string ScenePath = "Config/Scenes.hxscene";
    std::string AssetRoot = "Assets";
    std::string PackPrefix = "main";
    int PackSizeMB = 1024;
    int Version = 1;

    // Android packaging settings (stored in main.hxproj).
    std::string AndroidPackage = "com.hxengine.runtime";
    std::string AndroidAppName;
    std::string AndroidIcon; // project-relative PNG, normally Config/Android/icon.png

    bool IsLoaded() const { return !Root.empty() && !File.empty(); }

    // Accepts a .hxproj file, a project directory, or a path to "main.hxproj".
    bool Load(const std::string& path);
    bool Save() const;

    // Creates <root>/main.hxproj plus Assets/Config directories.
    static bool Create(const std::string& root, const std::string& name, Project& out);

    std::string Resolve(const std::string& relativePath) const;
    std::string Relative(const std::string& absolutePath) const;
    std::string SceneFile() const { return Resolve(ScenePath); }
    std::string AssetsFile() const { return Resolve("Assets/assets.hxassets"); }
    std::string DefaultScenePath() const { return Resolve(ScenePath); }

    // Looks for main.hxproj next to executable and in the current directory.
    static std::string FindDefault();
    static bool IsProjectPath(const std::string& path);
};

} // namespace hx
