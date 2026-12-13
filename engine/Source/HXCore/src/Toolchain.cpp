#include "HXCore/Toolchain.h"

#include "HXCore/FileSystem.h"

#include <sstream>

namespace hx {

Toolchain Toolchain::Detect() {
    Toolchain toolchain;
    const std::string exeDir = FileSystem::ExecutableDir();
    const char* ffmpegCandidates[] = {
        "E:/AB/ffmpeg-9.0.2-full_build/bin/ffmpeg.exe",
        "C:/ffmpeg/bin/ffmpeg.exe",
        "C:/Program Files/ffmpeg/bin/ffmpeg.exe",
    };
    for (const char* path : ffmpegCandidates) {
        if (FileSystem::Exists(path)) {
            toolchain.Ffmpeg = path;
            break;
        }
    }
    if (toolchain.Ffmpeg.empty() && FileSystem::Exists(FileSystem::Join(exeDir, "Tools/ffmpeg/bin/ffmpeg.exe"))) {
        toolchain.Ffmpeg = FileSystem::Join(exeDir, "Tools/ffmpeg/bin/ffmpeg.exe");
    }

    const char* sevenCandidates[] = {
        "C:/Program Files/7-Zip/7z.exe",
        "C:/Program Files (x86)/7-Zip/7z.exe",
    };
    for (const char* path : sevenCandidates) {
        if (FileSystem::Exists(path)) {
            toolchain.SevenZip = path;
            break;
        }
    }
    if (toolchain.SevenZip.empty() && FileSystem::Exists(FileSystem::Join(exeDir, "Tools/7z.exe"))) {
        toolchain.SevenZip = FileSystem::Join(exeDir, "Tools/7z.exe");
    }

    if (FileSystem::Exists("E:/cmake/bin/cmake.exe")) toolchain.CMake = "E:/cmake/bin/cmake.exe";
    else if (FileSystem::Exists("C:/Program Files/CMake/bin/cmake.exe")) toolchain.CMake = "C:/Program Files/CMake/bin/cmake.exe";
    toolchain.VisualStudio = "E:/VisualStudio/2019/Community";
    toolchain.VulkanSdk = "C:/VulkanSDK/1.4.357.0";
    toolchain.Jdk = "C:/Program Files/Eclipse Adoptium/jdk-21.0.11.10-hotspot";
    toolchain.AndroidSdk = "C:/android-sdk";
    toolchain.AndroidNdk = "E:/android-ndk-r27c";
    toolchain.Gradle = "C:/gradle-8.7/gradle-8.7/bin/gradle.bat";
    return toolchain;
}

bool Toolchain::Load(const std::string& path) {
    const std::string text = FileSystem::ReadText(path);
    if (text.empty()) return false;
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t equals = line.find('=');
        if (equals == std::string::npos) continue;
        const std::string key = line.substr(0, equals);
        const std::string value = line.substr(equals + 1);
        if (key == "Ffmpeg") Ffmpeg = value;
        else if (key == "SevenZip") SevenZip = value;
        else if (key == "CMake") CMake = value;
        else if (key == "VisualStudio") VisualStudio = value;
        else if (key == "VulkanSdk") VulkanSdk = value;
        else if (key == "Jdk") Jdk = value;
        else if (key == "AndroidSdk") AndroidSdk = value;
        else if (key == "AndroidNdk") AndroidNdk = value;
        else if (key == "Gradle") Gradle = value;
    }
    return true;
}

bool Toolchain::Save(const std::string& path) const {
    std::ostringstream stream;
    stream << "# HXEngine 工具链路径\n";
    stream << "Ffmpeg=" << Ffmpeg << "\n";
    stream << "SevenZip=" << SevenZip << "\n";
    stream << "CMake=" << CMake << "\n";
    stream << "VisualStudio=" << VisualStudio << "\n";
    stream << "VulkanSdk=" << VulkanSdk << "\n";
    stream << "Jdk=" << Jdk << "\n";
    stream << "AndroidSdk=" << AndroidSdk << "\n";
    stream << "AndroidNdk=" << AndroidNdk << "\n";
    stream << "Gradle=" << Gradle << "\n";
    return FileSystem::WriteText(path, stream.str());
}

} // namespace hx
