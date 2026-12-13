#pragma once

#include "HXCore/BuildConfig.h"

#include <cstdint>
#include <string>

namespace hx {

enum class VulkanVersion { V1_0 = 0, V1_1, V1_2, V1_3, V1_4 };

const char* ToString(VulkanVersion version);
bool ParseVulkanVersion(const std::string& text, VulkanVersion& outVersion);
uint32_t ToVulkanApiVersion(VulkanVersion version);
VulkanVersion DefaultVulkanVersion();

struct EngineConfig {
    std::string AppName = "HXEngine Runtime";
    std::string WindowTitle = "HXEngine";
    uint32_t Width = 1600;
    uint32_t Height = 900;
    bool Fullscreen = false;
    bool VSync = true;
    bool Validation = HX_VALIDATION_DEFAULT != 0;
    VulkanVersion Vulkan = DefaultVulkanVersion();
    uint32_t FramesInFlight = 2;

    float FovYDegrees = 60.0f;
    float NearZ = 0.1f;
    float FarZ = 200.0f;
    bool ShowHud = true;

    // Android touch layout. Joystick center is normalized to the screen;
    // radius is normalized to min(width, height).
    bool TouchEnabled = true;
    float TouchJoystickX = 0.16f;
    float TouchJoystickY = 0.78f;
    float TouchJoystickRadius = 0.11f;
    float TouchOpacity = 0.55f;
    float TouchLookSensitivity = 1.0f;
    bool TouchInvertY = false;
    int TouchOrientation = 1; // 0 auto, 1 landscape, 2 portrait, 3 reverse landscape, 4 reverse portrait

    // Internal modes (not persisted).
    bool EditorMode = false;
    bool DemoMode = false;
    bool HelpOnStart = false;
    bool PackageTestOnStart = false;
    bool PackageReleaseOnStart = false;
    int StartScene = 0;
    std::string ProjectPath;
    std::string ImportSpec;
    std::string ImportUnit = "m";
    float ImportScale = 1.0f;
    bool ImportApplyScale = true;
    bool ImportMergeMeshes = true;

    // Testing / automation (not persisted to the ini file).
    int MaxFrames = -1;
    std::string ScreenshotPath;

    std::string ConfigPath;

    static EngineConfig Load(const std::string& path);
    void ApplyCommandLine(int argc, char** argv);
    bool Save() const;
};

} // namespace hx
