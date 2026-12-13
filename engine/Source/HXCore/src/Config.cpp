#include "HXCore/Config.h"
#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace hx {
namespace {

std::string Trim(const std::string& value) {
    size_t begin = 0;
    size_t end = value.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(value[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) --end;
    return value.substr(begin, end - begin);
}

std::string ToLower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

bool ParseBool(const std::string& value, bool& out) {
    const std::string lowered = ToLower(Trim(value));
    if (lowered == "1" || lowered == "true" || lowered == "yes" || lowered == "on") {
        out = true;
        return true;
    }
    if (lowered == "0" || lowered == "false" || lowered == "no" || lowered == "off") {
        out = false;
        return true;
    }
    return false;
}

} // namespace

const char* ToString(VulkanVersion version) {
    switch (version) {
        case VulkanVersion::V1_0: return "1.0";
        case VulkanVersion::V1_1: return "1.1";
        case VulkanVersion::V1_2: return "1.2";
        case VulkanVersion::V1_3: return "1.3";
        case VulkanVersion::V1_4: return "1.4";
    }
    return "1.2";
}

bool ParseVulkanVersion(const std::string& text, VulkanVersion& outVersion) {
    const std::string value = Trim(text);
    if (value == "1.0") { outVersion = VulkanVersion::V1_0; return true; }
    if (value == "1.1") { outVersion = VulkanVersion::V1_1; return true; }
    if (value == "1.2") { outVersion = VulkanVersion::V1_2; return true; }
    if (value == "1.3") { outVersion = VulkanVersion::V1_3; return true; }
    if (value == "1.4") { outVersion = VulkanVersion::V1_4; return true; }
    return false;
}

uint32_t ToVulkanApiVersion(VulkanVersion version) {
    switch (version) {
        case VulkanVersion::V1_0: return 4194304u; // VK_MAKE_API_VERSION(0, 1, 0, 0)
        case VulkanVersion::V1_1: return 4198400u;
        case VulkanVersion::V1_2: return 4202496u;
        case VulkanVersion::V1_3: return 4206592u;
        case VulkanVersion::V1_4: return 4210688u;
    }
    return 4202496u;
}

VulkanVersion DefaultVulkanVersion() {
#if HX_DEFAULT_VULKAN_MINOR == 0
    return VulkanVersion::V1_0;
#elif HX_DEFAULT_VULKAN_MINOR == 1
    return VulkanVersion::V1_1;
#elif HX_DEFAULT_VULKAN_MINOR == 2
    return VulkanVersion::V1_2;
#elif HX_DEFAULT_VULKAN_MINOR == 3
    return VulkanVersion::V1_3;
#else
    return VulkanVersion::V1_4;
#endif
}

EngineConfig EngineConfig::Load(const std::string& path) {
    EngineConfig config;
    config.ConfigPath = path;

    const std::string text = FileSystem::ReadText(path);
    if (text.empty()) {
        HX_LOG_INFO("配置文件不存在或为空：%s（使用默认值）", path.c_str());
        return config;
    }

    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) {
        line = Trim(line);
        if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = ToLower(Trim(line.substr(0, eq)));
        const std::string value = Trim(line.substr(eq + 1));

        if (key == "vulkan") {
            VulkanVersion parsed;
            if (ParseVulkanVersion(value, parsed)) config.Vulkan = parsed;
        } else if (key == "validation") {
            ParseBool(value, config.Validation);
        } else if (key == "framesinflight") {
            config.FramesInFlight = static_cast<uint32_t>(std::max(1, std::atoi(value.c_str())));
        } else if (key == "title") {
            config.WindowTitle = value;
        } else if (key == "width") {
            config.Width = static_cast<uint32_t>(std::max(320, std::atoi(value.c_str())));
        } else if (key == "height") {
            config.Height = static_cast<uint32_t>(std::max(240, std::atoi(value.c_str())));
        } else if (key == "fullscreen") {
            ParseBool(value, config.Fullscreen);
        } else if (key == "vsync") {
            ParseBool(value, config.VSync);
        } else if (key == "fov") {
            config.FovYDegrees = static_cast<float>(std::atof(value.c_str()));
        } else if (key == "near") {
            config.NearZ = static_cast<float>(std::atof(value.c_str()));
        } else if (key == "far") {
            config.FarZ = static_cast<float>(std::atof(value.c_str()));
        } else if (key == "hud") {
            ParseBool(value, config.ShowHud);
        } else if (key == "touchenabled") {
            ParseBool(value, config.TouchEnabled);
        } else if (key == "touchjoystickx") {
            config.TouchJoystickX = std::clamp(static_cast<float>(std::atof(value.c_str())), 0.0f, 1.0f);
        } else if (key == "touchjoysticky") {
            config.TouchJoystickY = std::clamp(static_cast<float>(std::atof(value.c_str())), 0.0f, 1.0f);
        } else if (key == "touchjoystickradius") {
            config.TouchJoystickRadius = std::clamp(static_cast<float>(std::atof(value.c_str())), 0.02f, 0.35f);
        } else if (key == "touchopacity") {
            config.TouchOpacity = std::clamp(static_cast<float>(std::atof(value.c_str())), 0.05f, 1.0f);
        } else if (key == "touchlooksensitivity") {
            config.TouchLookSensitivity = std::clamp(static_cast<float>(std::atof(value.c_str())), 0.1f, 5.0f);
        } else if (key == "touchinverty") {
            ParseBool(value, config.TouchInvertY);
        } else if (key == "touchorientation") {
            config.TouchOrientation = std::clamp(std::atoi(value.c_str()), 0, 4);
        }
    }

    HX_LOG_INFO("已加载配置：%s（Vulkan %s）", path.c_str(), ToString(config.Vulkan));
    return config;
}

void EngineConfig::ApplyCommandLine(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        std::string key = arg;
        std::string value;
        const size_t eq = arg.find('=');
        if (eq != std::string::npos) {
            key = arg.substr(0, eq);
            value = arg.substr(eq + 1);
        }

        auto takeValue = [&]() -> std::string {
            if (!value.empty()) return value;
            if (i + 1 < argc) return argv[++i];
            return {};
        };

        if (key == "--vulkan") {
            VulkanVersion parsed;
            if (ParseVulkanVersion(takeValue(), parsed)) Vulkan = parsed;
        } else if (key == "--width") {
            Width = static_cast<uint32_t>(std::max(320, std::atoi(takeValue().c_str())));
        } else if (key == "--height") {
            Height = static_cast<uint32_t>(std::max(240, std::atoi(takeValue().c_str())));
        } else if (key == "--frames") {
            MaxFrames = std::max(0, std::atoi(takeValue().c_str()));
        } else if (key == "--screenshot") {
            ScreenshotPath = takeValue();
        } else if (key == "--validation") {
            Validation = true;
        } else if (key == "--novsync") {
            VSync = false;
        } else if (key == "--fullscreen") {
            Fullscreen = true;
        } else if (key == "--title") {
            WindowTitle = takeValue();
        } else if (key == "--fov") {
            FovYDegrees = static_cast<float>(std::atof(takeValue().c_str()));
        } else if (key == "--nohud") {
            ShowHud = false;
        } else if (key == "--hud") {
            ShowHud = true;
        } else if (key == "--demo") {
            DemoMode = true;
        } else if (key == "--help") {
            HelpOnStart = true;
        } else if (key == "--package-test") {
            PackageTestOnStart = true;
        } else if (key == "--package-release") {
            PackageReleaseOnStart = true;
        } else if (key == "--scene") {
            StartScene = std::max(0, std::atoi(takeValue().c_str()));
        } else if (key == "--project") {
            ProjectPath = takeValue();
        } else if (key == "--import") {
            ImportSpec = takeValue();
        } else if (key == "--import-unit") {
            ImportUnit = ToLower(takeValue());
        } else if (key == "--import-scale") {
            ImportScale = static_cast<float>(std::atof(takeValue().c_str()));
        } else if (key == "--import-no-scale") {
            ImportApplyScale = false;
        } else if (key == "--import-no-merge") {
            ImportMergeMeshes = false;
        }
    }
}

bool EngineConfig::Save() const {
    if (ConfigPath.empty()) return false;
    std::ostringstream out;
    out << "; HXEngine 1.0.0 configuration\n\n";
    out << "[engine]\n";
    out << "vulkan = " << ToString(Vulkan) << "\n";
    out << "validation = " << (Validation ? "true" : "false") << "\n";
    out << "framesInFlight = " << FramesInFlight << "\n\n";
    out << "[window]\n";
    out << "title = " << WindowTitle << "\n";
    out << "width = " << Width << "\n";
    out << "height = " << Height << "\n";
    out << "fullscreen = " << (Fullscreen ? "true" : "false") << "\n";
    out << "vsync = " << (VSync ? "true" : "false") << "\n\n";
    out << "[render]\n";
    out << "fov = " << FovYDegrees << "\n";
    out << "near = " << NearZ << "\n";
    out << "far = " << FarZ << "\n";
    out << "hud = " << (ShowHud ? "true" : "false") << "\n\n";
    out << "[touch]\n";
    out << "touchEnabled = " << (TouchEnabled ? "true" : "false") << "\n";
    out << "touchJoystickX = " << TouchJoystickX << "\n";
    out << "touchJoystickY = " << TouchJoystickY << "\n";
    out << "touchJoystickRadius = " << TouchJoystickRadius << "\n";
    out << "touchOpacity = " << TouchOpacity << "\n";
    out << "touchLookSensitivity = " << TouchLookSensitivity << "\n";
    out << "touchInvertY = " << (TouchInvertY ? "true" : "false") << "\n";
    out << "touchOrientation = " << TouchOrientation << "\n";
    return FileSystem::WriteText(ConfigPath, out.str());
}

} // namespace hx
