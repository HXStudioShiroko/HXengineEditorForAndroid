#pragma once

#include <string>

namespace hx {

// Editor-side toolchain. Paths are intentionally editable: different machines
// keep different SDK locations, and packaging must not silently guess.
struct Toolchain {
    std::string Ffmpeg;
    std::string SevenZip;
    std::string CMake;
    std::string VisualStudio;
    std::string VulkanSdk;
    std::string Jdk;
    std::string AndroidSdk;
    std::string AndroidNdk;
    std::string Gradle;

    static Toolchain Detect();
    bool Load(const std::string& path);
    bool Save(const std::string& path) const;
};

} // namespace hx
