#pragma once

#include "HXCore/Timer.h"
#include "HXCore/AssetDatabase.h"
#include "HXCore/Project.h"
#include "HXCore/Toolchain.h"
#include "HXEditor/SkeletalImporter.h"
#include "HXRHI/Buffer.h"
#include "HXRHI/OffscreenTarget.h"
#include "HXRuntime/EngineContext.h"

#include <string>
#include <vector>

struct ImFont;

namespace hx {

class EditorApp {
public:
    enum class TransformMode { Translate, Rotate, Scale };

    bool Init(Window* window, const EngineConfig& config);
    void Frame();
    void Shutdown();

    bool Running() const { return m_running; }

private:
    bool InitImGui();
    void SetupStyle();
    void BuildDefaultLayout();
    void DrawDockSpace();
    void DrawMenuBar();
    void DrawScenes();
    void DrawHierarchy();
    void DrawAssets();
    void DrawInspector();
    void DrawViewport();
    void DrawConsole();
    void DrawStats();
    void DrawHelpWindow();
    void DrawAboutModal();
    void DrawPackagingModal();
    void DrawPackagingSettings();
    void DrawModelImportDialog();
    void DrawTouchSettings();
    void DrawProjectSettings();
    void DrawProjectPicker();
    void DrawShaderEditor();
    bool CompileSceneShader(std::string& error);
    void OpenDependencyInstaller();
    void DrawCutsceneEditor();
    void DrawAnimationEditor();
    void DrawToolchainModal();
    void DrawBuildDialog();

    void RecreateViewport(uint32_t width, uint32_t height);
    void RenderSceneToViewport(VkCommandBuffer commandBuffer);
    void HandleWindowResize();

    void SaveScenes();
    void NewGameScene();
    void NewDemoScenes();
    void SwitchScene(int index);
    void AddCube();
    void AddTerrain();
    void CreateTerrain(int resolution, float width, float depth, float heightScale);
    void DrawTerrainDialog();
    void ResetTerrainHeights(Entity& entity);
    bool RaycastTerrain(const Entity& entity, const Vec3& origin, const Vec3& direction, Vec3& hit) const;
    void ApplyTerrainBrush(Entity& entity, const Vec3& hit);
    void HandleTerrainSculpt(float imageX, float imageY, float imageWidth, float imageHeight, bool hovered);
    void DeleteSelected();
    void ResetEditorCamera();
    void SetMouseCapture(bool capture);
    void UpdateMouseCapture();
    bool LoadProject(const std::string& projectFile);
    void CreateProject(const std::string& root, const std::string& name);
    void ImportAsset(int type);
    void ImportAssetFromPath(int type, const std::string& source, bool showDialog,
                             const ModelImportOptions& modelOptions = {});
    void AddAssetToScene(int assetIndex);
    void SetSceneOpenVideo(const std::string& path);

    void DrawGizmoAndPick(float imageX, float imageY, float imageWidth, float imageHeight);
    int PickEntity(float mouseX, float mouseY, float imageX, float imageY, float imageWidth, float imageHeight) const;

    void PackageRuntime(bool release);
    void PackageResourcePacks();
    void PackageAndroid();
    bool BuildRuntimeTestPackage(std::string& outPath);
    std::string FindProjectRoot() const;
    void BeginPackagingLog(const std::string& action);
    void PackagingLog(const std::string& line);
    void EndPackagingLog(bool success, const std::string& summary);
    bool RunPackagingCommand(const std::string& command, const std::string& description, uint32_t& exitCode,
                             const std::string& transcriptPath = {});

    EngineContext m_context;
    Window* m_window = nullptr;
    EngineConfig m_config;
    Project m_project;
    AssetDatabase m_assets;
    Toolchain m_toolchain;
    std::string m_toolchainPath;
    std::string m_projectMessage;
    std::string m_assetMessage;
    std::string m_pendingModelPath;
    bool m_showModelImport = false;
    bool m_showTouchSettings = false;
    bool m_showProjectSettings = false;
    bool m_showShaderEditor = false;
    bool m_showTerrainDialog = false;
    int m_newTerrainResolution = 64;
    float m_newTerrainWidth = 40.0f;
    float m_newTerrainDepth = 40.0f;
    float m_newTerrainHeightScale = 4.0f;
    std::string m_shaderMessage;
    std::vector<char> m_shaderSourceBuffer;
    int m_settingsTab = 0;
    int m_importUnit = 0;
    bool m_importApplyScale = true;
    float m_importScale = 1.0f;
    bool m_importMergeMeshes = true;
    bool m_showProjectPicker = false;
    bool m_showNewProject = false;
    bool m_showToolchain = false;
    bool m_showCutsceneEditor = false;
    bool m_showAnimationEditor = false;
    bool m_showBuildDialog = false;
    bool m_buildAndroid = false;
    std::string m_buildMessage;
    char m_newProjectRoot[512] = {};
    char m_newProjectName[128] = {};
    int m_selectedAsset = -1;
    int m_selectedCutscene = -1;
    int m_selectedAnimation = -1;
    float m_animationTime = 0.0f;

    OffscreenTarget m_viewport;
    VkDescriptorPool m_imguiPool = VK_NULL_HANDLE;
    VkDescriptorSet m_viewportTexture = VK_NULL_HANDLE;
    ImFont* m_font = nullptr;

    std::string m_iniPath;
    std::string m_scenePath;
    uint32_t m_viewportWidth = 0;
    uint32_t m_viewportHeight = 0;

    bool m_running = true;
    bool m_resetLayout = true;
    bool m_showStats = true;
    bool m_showConsole = true;
    bool m_consoleAutoScroll = true;
    bool m_consoleShowTrace = true;
    bool m_consoleShowInfo = true;
    bool m_consoleShowWarn = true;
    bool m_consoleShowError = true;
    char m_consoleFilter[128] = {};
    bool m_showAbout = false;
    bool m_showHelp = false;
    bool m_helpManualTab = false;
    bool m_showPackaging = false;
    bool m_packagingSuccess = false;
    bool m_packagingRunning = false;
    bool m_showPackagingSettings = false;
    std::string m_outputDir;
    std::string m_outputDirConfig;
    std::string m_packagingMessage;
    std::string m_packagingLog;
    std::string m_packagingLogPath;
    std::string m_packagingLogName;
    bool m_playing = true;
    bool m_restartHint = false;
    bool m_sceneDirty = false;
    bool m_mouseCaptured = false;
    bool m_cursorHidden = false;

    int m_selected = -1;
    int m_frames = 0;
    int m_captureFrame = -1;

    Camera m_editorCamera;
    TransformMode m_transformMode = TransformMode::Translate;
    int m_gizmoAxis = -1;
    int m_dragEntity = -1;
    bool m_gizmoDragging = false;
    bool m_terrainSculpt = false;
    bool m_terrainPainting = false;
    int m_terrainBrushMode = 0; // 0 raise, 1 lower, 2 smooth
    float m_terrainBrushRadius = 4.0f;
    float m_terrainBrushStrength = 0.35f;
    float m_dragStartMouseX = 0.0f;
    float m_dragStartMouseY = 0.0f;
    float m_dragAxisDirX = 0.0f;
    float m_dragAxisDirY = 0.0f;
    float m_dragUnitsPerPixel = 1.0f;
    float m_dragGizmoSize = 1.0f;
    Vec3 m_dragStartPosition{};
    Vec3 m_dragStartRotation{};
    Vec3 m_dragStartScale{};

    bool m_screenshotPending = false;
    Buffer m_screenshotBuffer;
    VkExtent2D m_screenshotExtent{};

    Timer m_timer;
    double m_frameTimeMs = 0.0;
};

} // namespace hx
