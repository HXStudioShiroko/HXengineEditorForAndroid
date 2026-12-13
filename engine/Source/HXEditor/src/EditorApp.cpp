#include "HXEditor/EditorApp.h"
#include "HXEditor/AssetImporter.h"

#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"
#include "HXCore/Platform.h"
#include "HXCore/Process.h"
#include "HXCore/Process.h"
#include "HXRHI/Screenshot.h"
#include "HXRender/RenderUtils.h"

#include "imgui.h"
#include "imgui_internal.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_vulkan.h"

#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <thread>
#include <chrono>
#include <string>
#include <sstream>
#include <system_error>
#include <vector>

// Declared in imgui_impl_win32.cpp; the header intentionally leaves it out.
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace hx {
namespace {

bool EditorMessageHook(void* nativeHandle, uint32_t message, uint64_t wparam, int64_t lparam) {
    return ImGui_ImplWin32_WndProcHandler(reinterpret_cast<HWND>(nativeHandle), message,
                                          static_cast<WPARAM>(wparam), static_cast<LPARAM>(lparam)) != 0;
}

std::filesystem::path FsPath(const std::string& path) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(path.data()), path.size()));
}

std::string FsString(const std::filesystem::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

std::wstring ToWide(const std::string& text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
    return wide;
}

void CopyToBuffer(const std::string& text, char* buffer, size_t size) {
    std::snprintf(buffer, size, "%s", text.c_str());
}

bool ProjectPoint(const Camera& camera, const Vec3& world, float imageX, float imageY, float imageWidth,
                  float imageHeight, ImVec2& out) {
    const Vec4 clip = camera.ViewProjection() * Vec4(world, 1.0f);
    if (clip.w <= 1e-4f) return false;
    const float ndcX = clip.x / clip.w;
    const float ndcY = clip.y / clip.w;
    out = ImVec2(imageX + (ndcX * 0.5f + 0.5f) * imageWidth, imageY + (ndcY * 0.5f + 0.5f) * imageHeight);
    return true;
}

int TerrainVertexIndex(const TerrainData& terrain, int x, int z) {
    const int row = std::max(2, terrain.Resolution) + 1;
    x = std::clamp(x, 0, row - 1);
    z = std::clamp(z, 0, row - 1);
    return z * row + x;
}

float SampleTerrainHeight(const TerrainData& terrain, float localX, float localZ) {
    const int cells = std::max(2, terrain.Resolution);
    const int row = cells + 1;
    if (terrain.Heights.size() != static_cast<size_t>(row) * row) return 0.0f;
    const float halfW = std::max(0.001f, terrain.Width * 0.5f);
    const float halfD = std::max(0.001f, terrain.Depth * 0.5f);
    if (localX < -halfW || localX > halfW || localZ < -halfD || localZ > halfD) return 0.0f;
    const float fx = (localX + halfW) / (halfW * 2.0f) * cells;
    const float fz = (localZ + halfD) / (halfD * 2.0f) * cells;
    const int x0 = std::clamp(static_cast<int>(std::floor(fx)), 0, cells - 1);
    const int z0 = std::clamp(static_cast<int>(std::floor(fz)), 0, cells - 1);
    const int x1 = std::min(cells, x0 + 1);
    const int z1 = std::min(cells, z0 + 1);
    const float tx = fx - x0;
    const float tz = fz - z0;
    const float h00 = terrain.Heights[static_cast<size_t>(z0) * row + x0];
    const float h10 = terrain.Heights[static_cast<size_t>(z0) * row + x1];
    const float h01 = terrain.Heights[static_cast<size_t>(z1) * row + x0];
    const float h11 = terrain.Heights[static_cast<size_t>(z1) * row + x1];
    const float h0 = h00 + (h10 - h00) * tx;
    const float h1 = h01 + (h11 - h01) * tx;
    return (h0 + (h1 - h0) * tz) * terrain.HeightScale;
}

float DistancePointSegment(const ImVec2& point, const ImVec2& a, const ImVec2& b) {
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float lengthSq = dx * dx + dy * dy;
    if (lengthSq < 1e-6f) {
        const float px = point.x - a.x;
        const float py = point.y - a.y;
        return std::sqrt(px * px + py * py);
    }
    float t = ((point.x - a.x) * dx + (point.y - a.y) * dy) / lengthSq;
    t = Clamp(t, 0.0f, 1.0f);
    const float px = point.x - (a.x + t * dx);
    const float py = point.y - (a.y + t * dy);
    return std::sqrt(px * px + py * py);
}

Vec3 AxisVector(int axis) {
    if (axis == 0) return {1.0f, 0.0f, 0.0f};
    if (axis == 1) return {0.0f, 1.0f, 0.0f};
    return {0.0f, 0.0f, 1.0f};
}

float& AxisComponent(Vec3& value, int axis) {
    if (axis == 0) return value.x;
    if (axis == 1) return value.y;
    return value.z;
}

float AxisComponent(const Vec3& value, int axis) {
    if (axis == 0) return value.x;
    if (axis == 1) return value.y;
    return value.z;
}

const char* AxisName(int axis) {
    if (axis == 0) return "X";
    if (axis == 1) return "Y";
    return "Z";
}

const char* ModeName(EditorApp::TransformMode mode) {
    switch (mode) {
        case EditorApp::TransformMode::Translate: return "移动";
        case EditorApp::TransformMode::Rotate: return "旋转";
        case EditorApp::TransformMode::Scale: return "缩放";
    }
    return "移动";
}

void DrawCopyrightBlock() {
    ImGui::Separator();
    ImGui::TextWrapped("© 2026.11.02 HX Studio 保留所有权利 · 中国·北京 · 成立：2026.07.10");
    ImGui::TextWrapped("© 2026.7.10 MianTan High School Studio 保留所有权利 · 中国·北京 · 成立：2026.07.10");
    ImGui::TextWrapped("HX Studio");
    ImGui::TextWrapped("Beijing, China");
    ImGui::TextWrapped("Founded: July 10, 2026");
    ImGui::TextWrapped("Copyright: © November 2, 2026 HX Studio. All rights reserved.");
}

std::string TimestampString() {
    std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_s(&local, &now);
    char buffer[64] = {};
    std::strftime(buffer, sizeof(buffer), "%Y%m%d_%H%M%S", &local);
    return buffer;
}

bool RunProcess(const std::wstring& commandLine, DWORD& exitCode) {
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION process{};
    std::wstring mutableCommand = commandLine;
    if (!CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                        &startup, &process)) {
        return false;
    }
    WaitForSingleObject(process.hProcess, INFINITE);
    GetExitCodeProcess(process.hProcess, &exitCode);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

std::string OpenFileDialog(HWND owner, const wchar_t* filter) {
    wchar_t path[MAX_PATH] = {};
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = owner;
    dialog.lpstrFilter = filter;
    dialog.lpstrFile = path;
    dialog.nMaxFile = MAX_PATH;
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog)) return {};
    return WideToUtf8(path);
}

std::string ChooseFolderDialog(HWND owner, const std::string& initial) {
    BROWSEINFOW browse{};
    browse.hwndOwner = owner;
    browse.lpszTitle = L"选择项目根目录";
    browse.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    (void)initial;
    LPITEMIDLIST item = SHBrowseForFolderW(&browse);
    if (!item) return {};
    wchar_t path[MAX_PATH] = {};
    const bool ok = SHGetPathFromIDListW(item, path) != FALSE;
    CoTaskMemFree(item);
    return ok ? WideToUtf8(path) : initial;
}

void InputTextString(const char* label, std::string& value, size_t capacity = 1024) {
    std::vector<char> buffer(std::max<size_t>(capacity, value.size() + 1), 0);
    std::snprintf(buffer.data(), buffer.size(), "%s", value.c_str());
    if (ImGui::InputText(label, buffer.data(), buffer.size())) value = buffer.data();
}

const char* PortalModeLabel(PortalMode mode) {
    switch (mode) {
        case PortalMode::Enter: return "进入式";
        case PortalMode::Click: return "点击式";
        case PortalMode::Sequence: return "顺序式";
    }
    return "进入式";
}

const char* VideoFitLabel(VideoFit fit) {
    switch (fit) {
        case VideoFit::Fill: return "铺满画布";
        case VideoFit::Stretch: return "自由拉伸";
        case VideoFit::Contain: return "完整显示";
    }
    return "铺满画布";
}

const char* AssetTypeLabel(AssetType type) {
    switch (type) {
        case AssetType::Image: return "图片";
        case AssetType::Model: return "模型";
        case AssetType::Video: return "视频";
        case AssetType::Audio: return "音频";
        case AssetType::Animation2D: return "2D 动画";
        default: return "其他";
    }
}

} // namespace

bool EditorApp::Init(Window* window, const EngineConfig& config) {
    m_window = window;
    m_config = config;
    m_config.EditorMode = true;
    m_config.DemoMode = config.DemoMode;

    if (!m_context.Init(m_config, window)) {
        HX_LOG_ERROR("编辑器：引擎上下文初始化失败。");
        return false;
    }

    m_project = m_context.CurrentProject;
    m_assets = m_context.Assets;
    m_scenePath = m_project.IsLoaded() ? m_project.SceneFile() : m_context.Scenes.DefaultScenePath();
    m_toolchainPath = FileSystem::Join(FileSystem::ExecutableDir(), "Config/editor_toolchain.ini");
    m_toolchain = Toolchain::Detect();
    m_toolchain.Load(m_toolchainPath);
    m_toolchain.Save(m_toolchainPath);

    m_outputDirConfig = FileSystem::Join(FileSystem::ExecutableDir(), "Config/editor_packaging.ini");
    const std::string engineRoot = FindProjectRoot();
    m_outputDir = FileSystem::Join(engineRoot.empty() ? FileSystem::ExecutableDir() : engineRoot, "Dist");
    const std::string outputConfig = FileSystem::ReadText(m_outputDirConfig);
    const size_t outputEquals = outputConfig.find("OutputDir=");
    if (outputEquals != std::string::npos) {
        const size_t start = outputEquals + 10;
        const size_t end = outputConfig.find_first_of("\r\n", start);
        m_outputDir = outputConfig.substr(start, end == std::string::npos ? std::string::npos : end - start);
    }
    m_showProjectPicker = !m_project.IsLoaded();
    std::snprintf(m_newProjectRoot, sizeof(m_newProjectRoot), "%s",
                  FileSystem::Join(FileSystem::ExecutableDir(), "Projects/新项目").c_str());
    std::snprintf(m_newProjectName, sizeof(m_newProjectName), "%s", "新项目");
    m_iniPath = FileSystem::Join(FileSystem::ExecutableDir(), "Config/editor_layout.ini");
    m_resetLayout = !FileSystem::Exists(m_iniPath);
    m_sceneDirty = false;
    m_selected = -1;
    ResetEditorCamera();

    if (!InitImGui()) return false;

    m_context.Device.WaitIdle();
    if (!m_viewport.Init(m_context.Device, 1280, 720, m_context.Swapchain.ColorFormat(),
                         m_context.Swapchain.DepthFormat())) {
        HX_LOG_ERROR("编辑器：视口渲染目标创建失败。");
        return false;
    }
    m_viewportWidth = m_viewport.Extent().width;
    m_viewportHeight = m_viewport.Extent().height;
    m_viewportTexture = ImGui_ImplVulkan_AddTexture(m_viewport.Sampler(), m_viewport.ColorView(),
                                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    m_captureFrame = m_config.MaxFrames > 0 ? m_config.MaxFrames - 1 : -1;
    m_timer.Reset();
    if (!m_context.Scenes.Current().Entities.empty()) m_selected = 0;
    if (m_config.HelpOnStart) {
        m_showHelp = true;
        m_helpManualTab = true;
    }
    if (m_config.PackageTestOnStart) PackageRuntime(false);
    if (m_config.PackageReleaseOnStart) PackageRuntime(true);
    if (!m_config.ImportSpec.empty() && m_project.IsLoaded()) {
        const size_t colon = m_config.ImportSpec.find(':');
        if (colon != std::string::npos) {
            const std::string kind = m_config.ImportSpec.substr(0, colon);
            const std::string path = m_config.ImportSpec.substr(colon + 1);
            const int type = kind == "image" ? 0 : (kind == "model" ? 1 : (kind == "animation2d" ? 3 : 2));
            ModelImportOptions options;
            if (m_config.ImportUnit == "cm" || m_config.ImportUnit == "centimeter") {
                options.Unit = ModelUnit::Centimeter;
            } else if (m_config.ImportUnit == "inch" || m_config.ImportUnit == "in") {
                options.Unit = ModelUnit::Inch;
            } else if (m_config.ImportUnit == "mm" || m_config.ImportUnit == "millimeter") {
                options.Unit = ModelUnit::Millimeter;
            }
            options.ApplyScale = m_config.ImportApplyScale;
            options.Scale = m_config.ImportScale;
            options.MergeMeshes = m_config.ImportMergeMeshes;
            ImportAssetFromPath(type, path, false, options);
        }
    }
    HX_LOG_INFO("编辑器已启动：%s | 项目 %s | 场景 %u 个 | 视口 %ux%u", m_context.Device.DeviceName().c_str(),
                m_project.IsLoaded() ? m_project.Name.c_str() : "（未选择）",
                static_cast<unsigned>(m_context.Scenes.Scenes.size()), m_viewportWidth, m_viewportHeight);
    return true;
}

bool EditorApp::InitImGui() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    io.IniFilename = m_iniPath.c_str();

    SetupStyle();

    const char* fontCandidates[] = {
        "C:/Windows/Fonts/msyh.ttc",
        "C:/Windows/Fonts/msyhbd.ttc",
        "C:/Windows/Fonts/simhei.ttf",
        "C:/Windows/Fonts/simsun.ttc",
    };
    for (const char* path : fontCandidates) {
        std::error_code ec;
        if (!std::filesystem::exists(path, ec)) continue;
        m_font = io.Fonts->AddFontFromFileTTF(path, 17.0f, nullptr, io.Fonts->GetGlyphRangesChineseFull());
        if (m_font) {
            HX_LOG_INFO("编辑器字体：%s", path);
            break;
        }
    }
    if (!m_font) {
        io.Fonts->AddFontDefault();
        HX_LOG_WARN("未找到中文字体，界面中文可能显示异常。");
    }

    if (!ImGui_ImplWin32_Init(m_window->NativeHandle())) {
        HX_LOG_ERROR("编辑器：ImGui Win32 后端初始化失败。");
        return false;
    }

    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSize.descriptorCount = 16;

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    poolInfo.maxSets = 16;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;
    HX_VK_CHECK(vkCreateDescriptorPool(m_context.Device.Device, &poolInfo, nullptr, &m_imguiPool));

    ImGui_ImplVulkan_InitInfo info{};
    info.ApiVersion = m_context.Device.ApiVersion();
    info.Instance = m_context.Device.Instance;
    info.PhysicalDevice = m_context.Device.PhysicalDevice;
    info.Device = m_context.Device.Device;
    info.QueueFamily = m_context.Device.GraphicsQueueFamily;
    info.Queue = m_context.Device.GraphicsQueue;
    info.DescriptorPool = m_imguiPool;
    info.RenderPass = m_context.Swapchain.UiRenderPass();
    info.Subpass = 0;
    info.MinImageCount = m_context.Swapchain.ImageCount();
    info.ImageCount = m_context.Swapchain.ImageCount();
    info.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    info.UseDynamicRendering = false;
    if (!ImGui_ImplVulkan_Init(&info)) {
        HX_LOG_ERROR("编辑器：ImGui Vulkan 后端初始化失败。");
        return false;
    }

    m_window->SetMessageHook(&EditorMessageHook);
    return true;
}

void EditorApp::SetupStyle() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 5.0f;
    style.ChildRounding = 4.0f;
    style.FrameRounding = 4.0f;
    style.PopupRounding = 4.0f;
    style.ScrollbarRounding = 4.0f;
    style.GrabRounding = 4.0f;
    style.TabRounding = 4.0f;
    style.WindowPadding = ImVec2(10.0f, 10.0f);
    style.FramePadding = ImVec2(8.0f, 4.0f);
    style.ItemSpacing = ImVec2(8.0f, 6.0f);
    style.WindowBorderSize = 1.0f;

    const ImVec4 accent(0.95f, 0.55f, 0.20f, 1.00f);
    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.075f, 0.080f, 0.095f, 1.00f);
    style.Colors[ImGuiCol_ChildBg] = ImVec4(0.065f, 0.070f, 0.085f, 1.00f);
    style.Colors[ImGuiCol_PopupBg] = ImVec4(0.090f, 0.095f, 0.110f, 0.98f);
    style.Colors[ImGuiCol_Border] = ImVec4(0.20f, 0.21f, 0.24f, 1.00f);
    style.Colors[ImGuiCol_FrameBg] = ImVec4(0.14f, 0.15f, 0.18f, 1.00f);
    style.Colors[ImGuiCol_FrameBgHovered] = ImVec4(0.20f, 0.21f, 0.25f, 1.00f);
    style.Colors[ImGuiCol_TitleBg] = ImVec4(0.06f, 0.065f, 0.075f, 1.00f);
    style.Colors[ImGuiCol_TitleBgActive] = ImVec4(0.10f, 0.105f, 0.120f, 1.00f);
    style.Colors[ImGuiCol_MenuBarBg] = ImVec4(0.08f, 0.085f, 0.10f, 1.00f);
    style.Colors[ImGuiCol_Header] = ImVec4(accent.x, accent.y, accent.z, 0.30f);
    style.Colors[ImGuiCol_HeaderHovered] = ImVec4(accent.x, accent.y, accent.z, 0.55f);
    style.Colors[ImGuiCol_HeaderActive] = ImVec4(accent.x, accent.y, accent.z, 0.80f);
    style.Colors[ImGuiCol_Button] = ImVec4(0.22f, 0.20f, 0.18f, 1.00f);
    style.Colors[ImGuiCol_ButtonHovered] = ImVec4(accent.x, accent.y, accent.z, 0.60f);
    style.Colors[ImGuiCol_ButtonActive] = accent;
    style.Colors[ImGuiCol_Tab] = ImVec4(0.10f, 0.105f, 0.12f, 1.00f);
    style.Colors[ImGuiCol_TabHovered] = ImVec4(accent.x, accent.y, accent.z, 0.45f);
    style.Colors[ImGuiCol_TabSelected] = ImVec4(0.16f, 0.15f, 0.14f, 1.00f);
    style.Colors[ImGuiCol_TabSelectedOverline] = accent;
}

void EditorApp::BuildDefaultLayout() {
    ImGuiID dockId = ImGui::GetID("HXDockSpace");
    ImGui::DockBuilderRemoveNode(dockId);
    ImGui::DockBuilderAddNode(dockId, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockId, ImGui::GetMainViewport()->WorkSize);

    ImGuiID center = dockId;
    ImGuiID left = 0;
    ImGuiID right = 0;
    ImGuiID bottom = 0;
    ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.21f, &left, &center);
    ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.27f, &right, &center);
    ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.30f, &bottom, &center);

    ImGuiID leftTop = 0;
    ImGuiID leftBottom = 0;
    ImGui::DockBuilderSplitNode(left, ImGuiDir_Up, 0.48f, &leftTop, &leftBottom);

    ImGui::DockBuilderDockWindow("场景", leftTop);
    ImGui::DockBuilderDockWindow("层级", leftBottom);
    ImGui::DockBuilderDockWindow("资源", leftBottom);
    ImGui::DockBuilderDockWindow("检查器", right);
    ImGui::DockBuilderDockWindow("统计", right);
    ImGui::DockBuilderDockWindow("控制台", bottom);
    ImGui::DockBuilderDockWindow("视口", center);
    ImGui::DockBuilderFinish(dockId);
}

void EditorApp::DrawDockSpace() {
    if (m_resetLayout) {
        BuildDefaultLayout();
        m_resetLayout = false;
    }
    ImGui::DockSpaceOverViewport(ImGui::GetID("HXDockSpace"), ImGui::GetMainViewport(),
                                 ImGuiDockNodeFlags_PassthruCentralNode);
}

void EditorApp::DrawMenuBar() {
    if (!ImGui::BeginMainMenuBar()) return;

    if (ImGui::BeginMenu("文件")) {
        if (ImGui::MenuItem("新建游戏场景（仅摄像机）")) NewGameScene();
        if (ImGui::MenuItem("新建演示场景")) NewDemoScenes();
        ImGui::Separator();
        if (ImGui::MenuItem("保存场景", "Ctrl+S")) SaveScenes();
        if (ImGui::MenuItem("重新加载场景")) {
            m_context.Scenes.LoadOrCreate(true);
            m_selected = -1;
            ResetEditorCamera();
            HX_LOG_INFO("场景已重新加载。");
        }
        ImGui::Separator();
        if (ImGui::MenuItem("退出", "Alt+F4")) m_window->RequestClose();
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("项目")) {
        if (ImGui::MenuItem("打开项目...")) {
            const std::string path = OpenFileDialog(reinterpret_cast<HWND>(m_window->NativeHandle()),
                                                    L"HXEngine 项目 (*.hxproj)\0*.hxproj\0所有文件\0*.*\0");
            if (!path.empty()) LoadProject(path);
        }
        if (ImGui::MenuItem("打开项目根目录...")) {
            const std::string folder = ChooseFolderDialog(reinterpret_cast<HWND>(m_window->NativeHandle()), {});
            if (!folder.empty()) LoadProject(FileSystem::Join(folder, "main.hxproj"));
        }
        if (ImGui::MenuItem("新建项目...")) {
            m_showProjectPicker = true;
            m_showNewProject = true;
        }
        ImGui::Separator();
        if (ImGui::MenuItem("项目设置...")) {
            m_showProjectSettings = true;
            m_settingsTab = 0;
        }
        if (ImGui::MenuItem("过场动画编辑器")) m_showCutsceneEditor = true;
        if (ImGui::MenuItem("属性动画编辑器")) m_showAnimationEditor = true;
        if (ImGui::MenuItem("GLSL 着色器编辑器")) m_showShaderEditor = true;
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("编辑")) {
        if (ImGui::MenuItem("添加方块")) AddCube();
        if (ImGui::MenuItem("添加地形")) AddTerrain();
        if (ImGui::MenuItem("添加传送门")) {
            Scene& scene = m_context.Scenes.Current();
            Vec3 spawn = m_editorCamera.LookTarget() + m_editorCamera.Forward() * 3.0f;
            spawn.y = 0.5f;
            const int index = scene.AddCube("传送门", spawn);
            Entity& entity = scene.Entities[index];
            entity.TargetScene = (m_context.Scenes.ActiveIndex + 1) % static_cast<int>(m_context.Scenes.Scenes.size());
            entity.TriggerRadius = 1.2f;
            entity.Color = {0.15f, 0.85f, 0.95f, 1.0f};
            entity.AutoRotate = true;
            m_selected = index;
            m_sceneDirty = true;
        }
        if (ImGui::MenuItem("删除选中", "Delete", false, m_selected >= 0)) DeleteSelected();
        ImGui::Separator();
        if (ImGui::MenuItem("移动模式", "W", m_transformMode == TransformMode::Translate)) {
            m_transformMode = TransformMode::Translate;
        }
        if (ImGui::MenuItem("旋转模式", "E", m_transformMode == TransformMode::Rotate)) {
            m_transformMode = TransformMode::Rotate;
        }
        if (ImGui::MenuItem("缩放模式", "R", m_transformMode == TransformMode::Scale)) {
            m_transformMode = TransformMode::Scale;
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("视图")) {
        ImGui::MenuItem("统计信息", nullptr, &m_showStats);
        ImGui::MenuItem("控制台", nullptr, &m_showConsole);
        bool captureMouse = m_mouseCaptured;
        if (ImGui::MenuItem("鼠标捕获", "ESC 释放", &captureMouse)) SetMouseCapture(captureMouse);
        if (ImGui::MenuItem("重置布局")) m_resetLayout = true;
        if (ImGui::MenuItem("重置编辑器视角")) ResetEditorCamera();
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("引擎")) {
        if (ImGui::BeginMenu("Vulkan 接口版本")) {
            for (int value = 0; value <= 4; ++value) {
                const auto version = static_cast<VulkanVersion>(value);
                const bool selected = m_context.Config.Vulkan == version;
                char label[32] = {};
                std::snprintf(label, sizeof(label), "Vulkan %s", ToString(version));
                if (ImGui::MenuItem(label, nullptr, selected)) {
                    m_context.Config.Vulkan = version;
                    m_context.Config.Save();
                    m_restartHint = true;
                    HX_LOG_INFO("编辑器：Vulkan 目标版本改为 %s，重启后生效。", ToString(version));
                }
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        ImGui::TextDisabled("显卡：%s", m_context.Device.DeviceName().c_str());
        ImGui::TextDisabled("当前接口：Vulkan %s", ApiVersionString(m_context.Device.ApiVersion()).c_str());
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("打包")) {
        if (ImGui::MenuItem("输出目录设置...")) {
            m_showProjectSettings = true;
            m_settingsTab = 3;
        }
        ImGui::Separator();
        if (ImGui::MenuItem("测试打包（时间戳文件夹）")) PackageRuntime(false);
        if (ImGui::MenuItem("发行打包（安装程序）")) PackageRuntime(true);
        ImGui::Separator();
        if (ImGui::MenuItem("构建资源包（main*.obb）")) PackageResourcePacks();
        if (ImGui::MenuItem("Android APK 打包")) PackageAndroid();
        ImGui::Separator();
        if (ImGui::MenuItem("构建 Windows...")) {
            m_buildAndroid = false;
            m_showBuildDialog = true;
        }
        if (ImGui::MenuItem("构建 Android...")) {
            m_buildAndroid = true;
            m_showBuildDialog = true;
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("帮助")) {
        if (ImGui::MenuItem("引擎介绍")) {
            m_showHelp = true;
            m_helpManualTab = false;
        }
        if (ImGui::MenuItem("使用说明书")) {
            m_showHelp = true;
            m_helpManualTab = true;
        }
        ImGui::Separator();
        if (ImGui::MenuItem("依赖安装向导（浏览器）")) OpenDependencyInstaller();
        if (ImGui::MenuItem("关于 HXEngine")) m_showAbout = true;
        ImGui::EndMenu();
    }

    const ImGuiIO& io = ImGui::GetIO();
    char status[192] = {};
    std::snprintf(status, sizeof(status), "%s | %.1f 帧/秒 | Vulkan %s", HX_ENGINE_NAME, io.Framerate,
                  ApiVersionString(m_context.Device.ApiVersion()).c_str());
    const float statusWidth = ImGui::CalcTextSize(status).x;
    ImGui::SameLine(ImGui::GetWindowWidth() - statusWidth - 16.0f);
    ImGui::TextDisabled("%s", status);
    ImGui::EndMainMenuBar();
}

void EditorApp::DrawScenes() {
    ImGui::Begin("场景");
    SceneManager& scenes = m_context.Scenes;

    if (ImGui::Button("+ 新场景")) {
        const int index = scenes.AddScene("新场景");
        SwitchScene(index);
        m_sceneDirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("删除场景") && scenes.Scenes.size() > 1) {
        scenes.RemoveScene(scenes.ActiveIndex);
        m_selected = -1;
        ResetEditorCamera();
        m_sceneDirty = true;
    }

    ImGui::Separator();
    for (int i = 0; i < static_cast<int>(scenes.Scenes.size()); ++i) {
        ImGui::PushID(i);
        char label[256] = {};
        std::snprintf(label, sizeof(label), "%02d  %s", i + 1, scenes.Scenes[i].Name.c_str());
        if (ImGui::Selectable(label, i == scenes.ActiveIndex)) {
            if (i != scenes.ActiveIndex) SwitchScene(i);
        }
        ImGui::SameLine();
        ImGui::TextDisabled("（%d 个对象）", static_cast<int>(scenes.Scenes[i].Entities.size()));
        ImGui::PopID();
    }

    ImGui::SeparatorText("当前场景");
    Scene& scene = scenes.Current();
    char nameBuffer[128] = {};
    CopyToBuffer(scene.Name, nameBuffer, sizeof(nameBuffer));
    if (ImGui::InputText("场景名称", nameBuffer, sizeof(nameBuffer))) {
        scene.Name = nameBuffer;
        m_sceneDirty = true;
    }

    if (ImGui::Checkbox("摄像机自由移动", &scene.CameraControlled)) m_sceneDirty = true;
    int cameraMode = scene.CameraPhysics ? 1 : 0;
    if (ImGui::Combo("摄像机模式", &cameraMode, "旁观视角（自由飞行）\0受重力/碰撞（跳跃）\0")) {
        scene.CameraPhysics = cameraMode == 1;
        m_sceneDirty = true;
    }
    if (scene.CameraPhysics) {
        if (ImGui::DragFloat("摄像机重力", &scene.CameraGravity, 0.05f, -50.0f, 50.0f)) m_sceneDirty = true;
        if (ImGui::DragFloat("跳跃速度", &scene.CameraJumpSpeed, 0.05f, 0.0f, 30.0f)) m_sceneDirty = true;
        if (ImGui::DragFloat("摄像机身高", &scene.CameraHeight, 0.01f, 0.3f, 5.0f)) m_sceneDirty = true;
        if (ImGui::DragFloat("摄像机半径", &scene.CameraRadius, 0.01f, 0.05f, 2.0f)) m_sceneDirty = true;
        ImGui::TextDisabled("空格跳跃；只与启用了碰撞箱的静态对象碰撞");
    }
    if (ImGui::DragFloat("移动速度", &scene.CameraMoveSpeed, 0.05f, 0.1f, 50.0f)) m_sceneDirty = true;
    if (ImGui::DragFloat("视角灵敏度", &scene.CameraLookSensitivity, 0.005f, 0.01f, 1.0f)) m_sceneDirty = true;
    if (ImGui::DragFloat("自动切换（秒）", &scene.AutoAdvanceSeconds, 0.1f, 0.0f, 600.0f)) {
        m_sceneDirty = true;
    }

    int triggerCount = 0;
    for (const Entity& entity : scene.Entities) {
        if (entity.IsTrigger()) ++triggerCount;
    }
    ImGui::TextDisabled("触发器数量：%d", triggerCount);
    ImGui::TextDisabled("进入触发器或按 Tab 可切换场景");

    ImGui::End();
}

void EditorApp::DrawHierarchy() {
    Scene& scene = m_context.Scenes.Current();
    ImGui::Begin("层级");

    if (ImGui::Button("+ 方块")) AddCube();
    ImGui::SameLine();
    if (ImGui::Button("+ 地形")) AddTerrain();
    ImGui::SameLine();
    if (ImGui::Button("+ 传送门")) {
        Vec3 spawn = m_editorCamera.LookTarget() + m_editorCamera.Forward() * 3.0f;
        spawn.y = 0.5f;
        const int index = scene.AddCube("传送门", spawn);
        Entity& entity = scene.Entities[index];
        entity.TargetScene = (m_context.Scenes.ActiveIndex + 1) % static_cast<int>(m_context.Scenes.Scenes.size());
        entity.TriggerRadius = 1.2f;
        entity.Color = {0.15f, 0.85f, 0.95f, 1.0f};
        entity.AutoRotate = true;
        m_selected = index;
        m_sceneDirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("删除") && m_selected >= 0 &&
        m_selected < static_cast<int>(scene.Entities.size())) {
        DeleteSelected();
    }
    ImGui::Separator();

    for (int i = 0; i < static_cast<int>(scene.Entities.size()); ++i) {
        ImGui::PushID(i);
        const Entity& entity = scene.Entities[i];
        char label[256] = {};
        if (entity.IsTrigger()) {
            std::snprintf(label, sizeof(label), "传送门  %s  →  %s", entity.Name.c_str(),
                          entity.TargetScene >= 0 && entity.TargetScene < static_cast<int>(m_context.Scenes.Scenes.size())
                              ? m_context.Scenes.Scenes[entity.TargetScene].Name.c_str()
                              : "无");
        } else {
            std::snprintf(label, sizeof(label), "方块  %s", entity.Name.c_str());
        }
        if (ImGui::Selectable(label, i == m_selected)) m_selected = i;
        ImGui::PopID();
    }
    if (scene.Entities.empty()) {
        ImGui::TextDisabled("场景为空");
        ImGui::TextDisabled("点击“+ 方块”创建第一个方块");
    }
    ImGui::End();
}

void EditorApp::DrawAssets() {
    ImGui::Begin("资源");
    if (!m_project.IsLoaded()) {
        ImGui::TextDisabled("尚未打开项目");
        if (ImGui::Button("打开项目...")) {
            const std::string path = OpenFileDialog(reinterpret_cast<HWND>(m_window->NativeHandle()),
                                                    L"HXEngine 项目 (*.hxproj)\0*.hxproj\0所有文件\0*.*\0");
            if (!path.empty()) LoadProject(path);
        }
        ImGui::End();
        return;
    }

    if (ImGui::Button("导入图片")) ImportAsset(0);
    ImGui::SameLine();
    if (ImGui::Button("导入模型")) ImportAsset(1);
    ImGui::SameLine();
    if (ImGui::Button("导入视频")) ImportAsset(2);
    ImGui::SameLine();
    if (ImGui::Button("导入 2D 动画")) ImportAsset(3);
    ImGui::TextDisabled("图片/GIF 可加入场景；Spine/MOC3 先导入为背景/按钮预览资产");

    ImGui::Separator();
    for (int i = 0; i < static_cast<int>(m_assets.Entries().size()); ++i) {
        const AssetEntry& entry = m_assets.Entries()[i];
        ImGui::PushID(i);
        char label[320] = {};
        std::snprintf(label, sizeof(label), "[%s] %s", AssetTypeLabel(entry.Type), entry.Name.c_str());
        if (ImGui::Selectable(label, m_selectedAsset == i)) m_selectedAsset = i;
        ImGui::PopID();
    }
    if (m_assets.Entries().empty()) ImGui::TextDisabled("资源为空，点击上方按钮导入");

    if (m_selectedAsset >= 0 && m_selectedAsset < static_cast<int>(m_assets.Entries().size())) {
        AssetEntry& entry = m_assets.Entries()[m_selectedAsset];
        ImGui::SeparatorText("资源信息");
        ImGui::Text("名称：%s", entry.Name.c_str());
        ImGui::Text("类型：%s", AssetTypeLabel(entry.Type));
        ImGui::TextWrapped("路径：%s", entry.Path.c_str());
        if (!entry.Meta.empty()) ImGui::TextWrapped("参数：%s", entry.Meta.c_str());

        if (entry.Type == AssetType::Image || entry.Type == AssetType::Model ||
            entry.Type == AssetType::Animation2D) {
            if (ImGui::Button("加入当前场景")) AddAssetToScene(m_selectedAsset);
        } else if (entry.Type == AssetType::Video) {
            if (ImGui::Button("设为当前场景开场视频")) AddAssetToScene(m_selectedAsset);
            ImGui::SameLine();
            if (ImGui::Button("设为过场视频")) {
                m_showCutsceneEditor = true;
                if (m_selectedCutscene >= 0) {
                    Scene& scene = m_context.Scenes.Current();
                    if (m_selectedCutscene < static_cast<int>(scene.Cutscenes.size())) {
                        scene.Cutscenes[m_selectedCutscene].Video = entry.Path;
                        m_sceneDirty = true;
                    }
                }
            }
        }
        if (ImGui::Button("从清单移除")) {
            m_assets.Remove(entry.Path);
            m_context.Assets = m_assets;
            m_context.Assets.Save();
            m_selectedAsset = -1;
        }
    }
    if (!m_assetMessage.empty()) ImGui::TextWrapped("%s", m_assetMessage.c_str());
    ImGui::End();
}

void EditorApp::DrawCutsceneEditor() {
    if (!m_showCutsceneEditor) return;
    ImGui::SetNextWindowSize(ImVec2(560.0f, 580.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("过场动画", &m_showCutsceneEditor)) {
        ImGui::End();
        return;
    }
    Scene& scene = m_context.Scenes.Current();
    if (!m_project.IsLoaded()) {
        ImGui::TextDisabled("请先打开项目");
        ImGui::End();
        return;
    }

    if (ImGui::Button("+ 新建过场")) {
        Cutscene cutscene;
        cutscene.Name = "过场 " + std::to_string(scene.Cutscenes.size() + 1);
        CutsceneKeyframe first;
        first.Time = 0.0f;
        first.Eye = m_editorCamera.Position();
        first.Target = m_editorCamera.LookTarget();
        first.FovYDegrees = m_editorCamera.FovYDegrees;
        CutsceneKeyframe last = first;
        last.Time = cutscene.Duration;
        cutscene.Keys = {first, last};
        scene.Cutscenes.push_back(cutscene);
        m_selectedCutscene = static_cast<int>(scene.Cutscenes.size()) - 1;
        m_sceneDirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("删除过场") && m_selectedCutscene >= 0 &&
        m_selectedCutscene < static_cast<int>(scene.Cutscenes.size())) {
        scene.Cutscenes.erase(scene.Cutscenes.begin() + m_selectedCutscene);
        m_selectedCutscene = -1;
        m_sceneDirty = true;
    }

    for (int i = 0; i < static_cast<int>(scene.Cutscenes.size()); ++i) {
        ImGui::PushID(i);
        char label[256] = {};
        std::snprintf(label, sizeof(label), "%02d  %s", i + 1, scene.Cutscenes[i].Name.c_str());
        if (ImGui::Selectable(label, m_selectedCutscene == i)) m_selectedCutscene = i;
        ImGui::PopID();
    }
    if (m_selectedCutscene < 0 || m_selectedCutscene >= static_cast<int>(scene.Cutscenes.size())) {
        ImGui::TextDisabled("选择或新建一个过场动画");
        ImGui::End();
        return;
    }

    Cutscene& cutscene = scene.Cutscenes[m_selectedCutscene];
    ImGui::SeparatorText("过场设置");
    InputTextString("名称", cutscene.Name, 128);
    if (ImGui::DragFloat("时长（秒）", &cutscene.Duration, 0.05f, 0.1f, 120.0f)) m_sceneDirty = true;
    if (ImGui::Checkbox("淡入淡出", &cutscene.Fade)) m_sceneDirty = true;

    const char* videoLabel = cutscene.Video.empty() ? "无" : cutscene.Video.c_str();
    if (ImGui::BeginCombo("视频", videoLabel)) {
        if (ImGui::Selectable("无", cutscene.Video.empty())) {
            cutscene.Video.clear();
            m_sceneDirty = true;
        }
        for (const AssetEntry& entry : m_assets.Entries()) {
            if (entry.Type != AssetType::Video) continue;
            if (ImGui::Selectable(entry.Name.c_str(), cutscene.Video == entry.Path)) {
                cutscene.Video = entry.Path;
                m_sceneDirty = true;
            }
        }
        ImGui::EndCombo();
    }
    int fit = static_cast<int>(cutscene.Fit);
    if (ImGui::Combo("视频布局", &fit, "铺满画布\0自由拉伸\0完整显示\0")) {
        cutscene.Fit = static_cast<VideoFit>(fit);
        m_sceneDirty = true;
    }

    ImGui::SeparatorText("摄像机关键帧");
    if (ImGui::Button("从当前编辑器视角添加关键帧")) {
        CutsceneKeyframe key;
        key.Time = cutscene.Keys.empty() ? 0.0f : cutscene.Keys.back().Time + 1.0f;
        key.Eye = m_editorCamera.Position();
        key.Target = m_editorCamera.LookTarget();
        key.FovYDegrees = m_editorCamera.FovYDegrees;
        cutscene.Keys.push_back(key);
        if (cutscene.Duration < key.Time) cutscene.Duration = key.Time + 0.5f;
        m_sceneDirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("删除最后关键帧") && !cutscene.Keys.empty()) {
        cutscene.Keys.pop_back();
        m_sceneDirty = true;
    }

    for (int i = 0; i < static_cast<int>(cutscene.Keys.size()); ++i) {
        ImGui::PushID(1000 + i);
        CutsceneKeyframe& key = cutscene.Keys[i];
        ImGui::Text("关键帧 %d", i + 1);
        ImGui::SameLine();
        if (ImGui::SmallButton("删除")) {
            cutscene.Keys.erase(cutscene.Keys.begin() + i);
            ImGui::PopID();
            m_sceneDirty = true;
            break;
        }
        ImGui::DragFloat("时间", &key.Time, 0.02f, 0.0f, 120.0f);
        ImGui::DragFloat3("相机位置", &key.Eye.x, 0.05f);
        ImGui::DragFloat3("观察目标", &key.Target.x, 0.05f);
        ImGui::DragFloat("视野", &key.FovYDegrees, 0.5f, 20.0f, 120.0f);
        ImGui::PopID();
    }

    ImGui::Separator();
    if (ImGui::Button("设为当前场景开场过场")) {
        scene.OpenCutscene = cutscene.Name;
        scene.PlayOpenCutscene = true;
        m_sceneDirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("取消开场过场")) {
        scene.PlayOpenCutscene = false;
        m_sceneDirty = true;
    }
    ImGui::End();
}

void EditorApp::DrawAnimationEditor() {
    if (!m_showAnimationEditor) return;
    ImGui::SetNextWindowSize(ImVec2(620.0f, 620.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("属性动画编辑器", &m_showAnimationEditor)) {
        ImGui::End();
        return;
    }
    Scene& scene = m_context.Scenes.Current();
    if (!m_project.IsLoaded()) {
        ImGui::TextDisabled("请先打开项目");
        ImGui::End();
        return;
    }
    if (ImGui::Button("+ 新建动画")) {
        AnimationClip clip;
        clip.Name = "动画 " + std::to_string(scene.Animations.size() + 1);
        clip.Tracks.resize(3);
        clip.Tracks[0].Target = AnimationTarget::Position;
        clip.Tracks[1].Target = AnimationTarget::Rotation;
        clip.Tracks[2].Target = AnimationTarget::Scale;
        scene.Animations.push_back(clip);
        m_selectedAnimation = static_cast<int>(scene.Animations.size()) - 1;
        m_sceneDirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("删除动画") && m_selectedAnimation >= 0 &&
        m_selectedAnimation < static_cast<int>(scene.Animations.size())) {
        scene.Animations.erase(scene.Animations.begin() + m_selectedAnimation);
        m_selectedAnimation = -1;
        m_sceneDirty = true;
    }
    for (int i = 0; i < static_cast<int>(scene.Animations.size()); ++i) {
        ImGui::PushID(i);
        if (ImGui::Selectable(scene.Animations[i].Name.c_str(), m_selectedAnimation == i)) m_selectedAnimation = i;
        ImGui::PopID();
    }
    if (m_selectedAnimation < 0 || m_selectedAnimation >= static_cast<int>(scene.Animations.size())) {
        ImGui::TextDisabled("选择或新建一个属性动画");
        ImGui::End();
        return;
    }

    AnimationClip& clip = scene.Animations[m_selectedAnimation];
    ImGui::SeparatorText("动画设置");
    InputTextString("名称", clip.Name, 128);
    if (ImGui::DragFloat("时长（秒）", &clip.Duration, 0.02f, 0.1f, 120.0f)) m_sceneDirty = true;
    if (ImGui::Checkbox("循环", &clip.Loop)) m_sceneDirty = true;
    ImGui::SliderFloat("编辑时间", &m_animationTime, 0.0f, std::max(0.1f, clip.Duration), "%.2f 秒");

    if (m_selected >= 0 && m_selected < static_cast<int>(scene.Entities.size())) {
        Entity& entity = scene.Entities[m_selected];
        ImGui::SameLine();
        if (ImGui::Button("把此动画挂到选中对象")) {
            entity.AnimationClip = clip.Name;
            entity.AnimationTrigger = PortalMode::Click;
            m_sceneDirty = true;
        }
        ImGui::SeparatorText("从选中对象当前变换添加关键帧");
        const char* labels[3] = {"位置", "旋转", "缩放"};
        const Vec3 values[3] = {entity.Position, entity.RotationDegrees, entity.Scale};
        for (int target = 0; target < 3; ++target) {
            if (ImGui::Button(labels[target])) {
                AnimationTrack* track = nullptr;
                for (AnimationTrack& candidate : clip.Tracks) {
                    if (static_cast<int>(candidate.Target) == target) track = &candidate;
                }
                if (!track) {
                    clip.Tracks.push_back({static_cast<AnimationTarget>(target), {}});
                    track = &clip.Tracks.back();
                }
                AnimationKey key;
                key.Time = m_animationTime;
                key.Value = values[target];
                track->Keys.push_back(key);
                std::sort(track->Keys.begin(), track->Keys.end(),
                          [](const AnimationKey& a, const AnimationKey& b) { return a.Time < b.Time; });
                m_sceneDirty = true;
            }
            if (target < 2) ImGui::SameLine();
        }
    } else {
        ImGui::TextDisabled("在层级中选择一个对象，才能采集当前变换");
    }

    ImGui::SeparatorText("关键帧");
    for (AnimationTrack& track : clip.Tracks) {
        const char* label = track.Target == AnimationTarget::Position
                                ? "位置"
                                : (track.Target == AnimationTarget::Rotation ? "旋转" : "缩放");
        if (!ImGui::TreeNode(label)) continue;
        for (int k = 0; k < static_cast<int>(track.Keys.size()); ++k) {
            ImGui::PushID(k + 1000);
            AnimationKey& key = track.Keys[k];
            ImGui::DragFloat("时间", &key.Time, 0.01f, 0.0f, 120.0f);
            ImGui::SameLine();
            ImGui::DragFloat3("值", &key.Value.x, 0.02f);
            ImGui::SameLine();
            if (ImGui::SmallButton("删除")) {
                track.Keys.erase(track.Keys.begin() + k);
                ImGui::PopID();
                m_sceneDirty = true;
                break;
            }
            ImGui::PopID();
        }
        ImGui::TreePop();
    }
    ImGui::TextDisabled("触发方式、等待/打断在检查器的“动画触发”中设置。");
    ImGui::End();
}

namespace {
const char* kDefaultSceneFragmentShader = R"(#version 450

layout(set = 0, binding = 0) uniform FrameUniforms {
    mat4 viewProjection;
    vec4 lightDirection;
    vec4 cameraPosition;
} frame;

layout(set = 1, binding = 0) uniform sampler2D albedo;

layout(location = 0) in vec3 vNormal;
layout(location = 1) in vec3 vWorldPosition;
layout(location = 2) in vec4 vColor;
layout(location = 3) in vec2 vUV;
layout(location = 0) out vec4 outColor;

void main() {
    vec3 normal = normalize(vNormal);
    vec3 light = normalize(-frame.lightDirection.xyz);
    float direct = max(dot(normal, light), 0.0);
    vec4 texel = texture(albedo, vUV);
    vec3 base = vColor.rgb * texel.rgb;
    vec3 color = base * (0.24 + 0.76 * direct);
    vec3 viewDirection = normalize(frame.cameraPosition.xyz - vWorldPosition);
    color += pow(1.0 - max(dot(normal, viewDirection), 0.0), 3.0) * 0.10 * base;
    outColor = vec4(color, vColor.a * texel.a);
}
)";
}

bool EditorApp::CompileSceneShader(std::string& error) {
    if (!m_project.IsLoaded()) {
        error = "请先打开项目";
        return false;
    }
    if (m_shaderSourceBuffer.empty()) {
        error = "着色器源码为空";
        return false;
    }
    Scene& scene = m_context.Scenes.Current();
    const std::string shaderDir = m_project.Resolve("Assets/Shaders");
    const std::string baseName = "scene_" + std::to_string(m_context.Scenes.ActiveIndex);
    const std::string sourcePath = FileSystem::Join(shaderDir, baseName + ".frag");
    const std::string spvPath = FileSystem::Join(shaderDir, baseName + ".spv");
    std::string sourceText = m_shaderSourceBuffer.data();
    if (sourceText.size() >= 3 && static_cast<unsigned char>(sourceText[0]) == 0xEF &&
        static_cast<unsigned char>(sourceText[1]) == 0xBB && static_cast<unsigned char>(sourceText[2]) == 0xBF) {
        sourceText.erase(0, 3);
    }
    if (!FileSystem::WriteText(sourcePath, sourceText)) {
        error = "无法写入着色器源码：" + sourcePath;
        return false;
    }
    std::string glslc = FileSystem::Join(m_toolchain.VulkanSdk, "Bin/glslc.exe");
    if (!FileSystem::Exists(glslc)) {
        const char* sdk = std::getenv("VULKAN_SDK");
        if (sdk) glslc = FileSystem::Join(sdk, "Bin/glslc.exe");
    }
    if (!FileSystem::Exists(glslc)) {
        error = "未找到 glslc.exe，请设置工具链 Vulkan SDK";
        return false;
    }
    const std::string command = QuoteArgument(glslc) + " -fshader-stage=frag -o " + QuoteArgument(spvPath) +
                                " " + QuoteArgument(sourcePath);
    uint32_t exitCode = 0;
    std::string output;
    if (!RunProcess(command, exitCode, &output) || exitCode != 0) {
        error = "glslc 编译失败：\n" + output;
        return false;
    }
    scene.CustomShaderSource = m_project.Relative(sourcePath);
    scene.CustomShaderSpv = m_project.Relative(spvPath);
    ++scene.CustomShaderRevision;
    m_sceneDirty = true;
    m_shaderMessage = "GLSL 编译成功，已应用到当前场景：\n" + scene.CustomShaderSpv;
    HX_LOG_INFO("[着色器] 预编译成功：%s", spvPath.c_str());
    return true;
}

void EditorApp::DrawShaderEditor() {
    if (!m_showShaderEditor) return;
    if (!ImGui::Begin("GLSL 着色器编辑器", &m_showShaderEditor)) {
        ImGui::End();
        return;
    }
    if (m_shaderSourceBuffer.empty()) {
        m_shaderSourceBuffer.assign(kDefaultSceneFragmentShader,
                                    kDefaultSceneFragmentShader + std::strlen(kDefaultSceneFragmentShader));
        m_shaderSourceBuffer.push_back('\0');
    }
    Scene& scene = m_context.Scenes.Current();
    ImGui::Text("场景：%s", scene.Name.c_str());
    ImGui::TextDisabled("内置 Shader 已在 CMake 构建时预编译为 SPIR-V；这里保存 .frag 后用 glslc 预编译为 .spv，运行时只读取 SPV。");
    if (!scene.CustomShaderSpv.empty()) {
        ImGui::TextDisabled("当前场景：%s", scene.CustomShaderSpv.c_str());
    }
    if (ImGui::Button("导入 .frag/.glsl")) {
        const std::string path = OpenFileDialog(reinterpret_cast<HWND>(m_window->NativeHandle()),
                                                L"GLSL 片元着色器 (*.frag;*.glsl)\0*.frag;*.glsl\0所有文件\0*.*\0");
        if (!path.empty()) {
            const std::string text = FileSystem::ReadText(path);
            if (!text.empty()) {
                m_shaderSourceBuffer.assign(text.begin(), text.end());
                m_shaderSourceBuffer.push_back('\0');
                m_shaderMessage = "已导入：" + path;
            }
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("恢复模板")) {
        m_shaderSourceBuffer.assign(kDefaultSceneFragmentShader,
                                    kDefaultSceneFragmentShader + std::strlen(kDefaultSceneFragmentShader));
        m_shaderSourceBuffer.push_back('\0');
    }
    ImGui::SameLine();
    if (ImGui::Button("编译并应用到当前场景")) {
        std::string error;
        if (!CompileSceneShader(error)) m_shaderMessage = error;
    }
    ImGui::SameLine();
    if (ImGui::Button("清除当前场景着色器")) {
        scene.CustomShaderSpv.clear();
        scene.CustomShaderSource.clear();
        ++scene.CustomShaderRevision;
        m_sceneDirty = true;
        m_shaderMessage = "已恢复内置着色器";
    }
    ImGui::InputTextMultiline("##glsl_source", m_shaderSourceBuffer.data(), m_shaderSourceBuffer.size(),
                              ImVec2(-1.0f, 440.0f));
    if (!m_shaderMessage.empty()) ImGui::TextWrapped("%s", m_shaderMessage.c_str());
    ImGui::TextDisabled("接口：set 0 FrameUniforms；set 1 sampler2D albedo；"
                        "输入 vNormal/vWorldPosition/vColor/vUV；输出 outColor。");
    ImGui::End();
}

void EditorApp::DrawProjectPicker() {
    if (!m_showProjectPicker) return;
    if (!ImGui::IsPopupOpen("项目选择")) ImGui::OpenPopup("项目选择");
    ImGui::SetNextWindowSize(ImVec2(620.0f, 0.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("项目选择", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

    ImGui::TextWrapped("HXEngine 需要先打开一个 .hxproj 项目，或新建项目并选择项目根目录。");
    ImGui::Separator();
    if (!m_projectMessage.empty()) ImGui::TextWrapped("%s", m_projectMessage.c_str());

    if (ImGui::Button("打开项目（*.hxproj）...")) {
        const std::string path = OpenFileDialog(reinterpret_cast<HWND>(m_window->NativeHandle()),
                                                L"HXEngine 项目 (*.hxproj)\0*.hxproj\0所有文件\0*.*\0");
        if (!path.empty()) LoadProject(path);
    }
    ImGui::SameLine();
    if (ImGui::Button("打开项目根目录...")) {
        const std::string folder = ChooseFolderDialog(reinterpret_cast<HWND>(m_window->NativeHandle()), {});
        if (!folder.empty()) LoadProject(FileSystem::Join(folder, "main.hxproj"));
    }
    ImGui::SameLine();
    if (ImGui::Button("新建项目")) m_showNewProject = !m_showNewProject;
    ImGui::SameLine();
    if (ImGui::Button("使用默认场景")) m_showProjectPicker = false;

    if (m_showNewProject) {
        ImGui::SeparatorText("新建项目");
        ImGui::InputText("项目根目录", m_newProjectRoot, sizeof(m_newProjectRoot));
        ImGui::SameLine();
        if (ImGui::Button("浏览...")) {
            const std::string folder = ChooseFolderDialog(reinterpret_cast<HWND>(m_window->NativeHandle()),
                                                          m_newProjectRoot);
            if (!folder.empty()) std::snprintf(m_newProjectRoot, sizeof(m_newProjectRoot), "%s", folder.c_str());
        }
        ImGui::InputText("项目名称", m_newProjectName, sizeof(m_newProjectName));
        if (ImGui::Button("创建项目")) {
            CreateProject(m_newProjectRoot, m_newProjectName);
        }
    }

    ImGui::Separator();
    ImGui::TextDisabled("项目根目录中的 main.hxproj 是默认项目文件。");
    ImGui::EndPopup();
}

void EditorApp::DrawToolchainModal() {
    if (!m_showToolchain) return;
    if (!ImGui::IsPopupOpen("工具链设置")) ImGui::OpenPopup("工具链设置");
    if (!ImGui::BeginPopupModal("工具链设置", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextWrapped("所有路径均可手动修改，不会自动安装工具。");
    InputTextString("ffmpeg.exe", m_toolchain.Ffmpeg);
    InputTextString("7z.exe", m_toolchain.SevenZip);
    InputTextString("CMake", m_toolchain.CMake);
    InputTextString("Visual Studio", m_toolchain.VisualStudio);
    InputTextString("Vulkan SDK", m_toolchain.VulkanSdk);
    InputTextString("JDK 21", m_toolchain.Jdk);
    InputTextString("Android SDK", m_toolchain.AndroidSdk);
    InputTextString("Android NDK", m_toolchain.AndroidNdk);
    InputTextString("Gradle", m_toolchain.Gradle);
    ImGui::Separator();
    if (ImGui::Button("保存")) {
        m_toolchain.Save(m_toolchainPath);
        m_projectMessage = "工具链已保存";
        m_showToolchain = false;
    }
    ImGui::SameLine();
    if (ImGui::Button("关闭")) m_showToolchain = false;
    ImGui::EndPopup();
}

void EditorApp::DrawBuildDialog() {
    if (!m_showBuildDialog) return;
    if (!ImGui::IsPopupOpen("构建目标")) ImGui::OpenPopup("构建目标");
    if (!ImGui::BeginPopupModal("构建目标", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextWrapped("目标平台和工具链由你手动选择；构建调用 Tools 下的脚本。");
    int target = m_buildAndroid ? 1 : 0;
    ImGui::RadioButton("Windows x64", &target, 0);
    ImGui::SameLine();
    ImGui::RadioButton("Android", &target, 1);
    m_buildAndroid = target == 1;
    InputTextString("CMake", m_toolchain.CMake);
    InputTextString("Visual Studio", m_toolchain.VisualStudio);
    InputTextString("Vulkan SDK", m_toolchain.VulkanSdk);
    InputTextString("ffmpeg", m_toolchain.Ffmpeg);
    InputTextString("7z", m_toolchain.SevenZip);
    InputTextString("JDK", m_toolchain.Jdk);
    InputTextString("Android SDK", m_toolchain.AndroidSdk);
    InputTextString("Android NDK", m_toolchain.AndroidNdk);
    InputTextString("Gradle", m_toolchain.Gradle);
    if (ImGui::Button("保存工具链")) m_toolchain.Save(m_toolchainPath);
    ImGui::SameLine();
    if (ImGui::Button("开始构建")) {
        BeginPackagingLog(m_buildAndroid ? "构建 Android" : "构建 Windows");
        const std::string root = FindProjectRoot();
        if (root.empty()) {
            m_buildMessage = "未找到工程根目录";
            PackagingLog(m_buildMessage);
            EndPackagingLog(false, m_buildMessage);
        } else {
            SetEnvironmentVariableW(L"JAVA_HOME", ToWide(m_toolchain.Jdk).c_str());
            SetEnvironmentVariableW(L"ANDROID_HOME", ToWide(m_toolchain.AndroidSdk).c_str());
            SetEnvironmentVariableW(L"ANDROID_SDK_ROOT", ToWide(m_toolchain.AndroidSdk).c_str());
            SetEnvironmentVariableW(L"ANDROID_NDK_ROOT", ToWide(m_toolchain.AndroidNdk).c_str());
            SetEnvironmentVariableW(L"VULKAN_SDK", ToWide(m_toolchain.VulkanSdk).c_str());
            const std::string script =
                FileSystem::Join(root, m_buildAndroid ? "Tools/BuildAndroid.ps1" : "Tools/BuildWindows.ps1");
            std::string arguments;
            if (m_buildAndroid) {
                arguments = " -Jdk \"" + m_toolchain.Jdk + "\" -AndroidSdk \"" + m_toolchain.AndroidSdk +
                            "\" -AndroidNdk \"" + m_toolchain.AndroidNdk + "\" -GradlePath \"" +
                            m_toolchain.Gradle + "\" -ProjectRoot \"" + m_project.Root + "\"";
                arguments += " -Ffmpeg \"" + m_toolchain.Ffmpeg + "\"";
                arguments += " -LogPath \"" + FileSystem::Join(m_outputDir, "Logs/AndroidBuild.log") + "\"";
            } else {
                arguments = " -CMakePath \"" + m_toolchain.CMake + "\" -VulkanSdk \"" + m_toolchain.VulkanSdk + "\"";
                if (m_toolchain.VisualStudio.find("2019") != std::string::npos) arguments += " -Vs2019";
            }
            const std::wstring command = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -File \"" +
                                         ToWide(script) + L"\" " + ToWide(arguments);
            uint32_t exitCode = 0;
            const std::string buildLog = FileSystem::Join(m_outputDir, "Logs/AndroidBuild.log");
            if (RunPackagingCommand(WideToUtf8(command), m_buildAndroid ? "Android 构建脚本" : "Windows 构建脚本",
                                    exitCode, m_buildAndroid ? buildLog : std::string())) {
                m_buildMessage = "构建成功";
            } else {
                m_buildMessage = "构建失败，退出码 " + std::to_string(exitCode);
            }
            PackagingLog(m_buildMessage);
            EndPackagingLog(exitCode == 0, m_buildMessage);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("关闭")) m_showBuildDialog = false;
    if (!m_buildMessage.empty()) ImGui::TextWrapped("%s", m_buildMessage.c_str());
    ImGui::EndPopup();
}

void EditorApp::DrawInspector() {
    ImGui::Begin("检查器");
    Scene& scene = m_context.Scenes.Current();

    if (m_selected >= 0 && m_selected < static_cast<int>(scene.Entities.size())) {
        Entity& entity = scene.Entities[m_selected];

        char nameBuffer[128] = {};
        CopyToBuffer(entity.Name, nameBuffer, sizeof(nameBuffer));
        if (ImGui::InputText("名称", nameBuffer, sizeof(nameBuffer))) {
            entity.Name = nameBuffer;
            m_sceneDirty = true;
        }

        ImGui::SeparatorText("变换");
        if (ImGui::DragFloat3("位置", &entity.Position.x, 0.02f)) m_sceneDirty = true;
        if (ImGui::DragFloat3("旋转", &entity.RotationDegrees.x, 0.5f)) m_sceneDirty = true;
        if (ImGui::DragFloat3("缩放", &entity.Scale.x, 0.01f, 0.05f, 100.0f)) m_sceneDirty = true;
        ImGui::TextDisabled("视口内：W 移动 / E 旋转 / R 缩放，拖拽彩色轴");

        ImGui::SeparatorText("材质");
        if (ImGui::ColorEdit4("颜色", &entity.Color.x)) m_sceneDirty = true;
        if (ImGui::Checkbox("自动旋转", &entity.AutoRotate)) m_sceneDirty = true;
        InputTextString("模型资源", entity.ModelAsset);
        InputTextString("贴图资源", entity.TextureAsset);
        if (scene.Is2D) {
            if (ImGui::DragInt("遮挡层级（Layer）", &entity.Layer, 1.0f, -1000, 1000)) m_sceneDirty = true;
            ImGui::TextDisabled("Layer 越小越靠后；图片按钮可设置目标场景和点击过场。");
        }
        if (entity.FrameCount > 0) {
            ImGui::Text("序列帧：%d 帧 @ %.1f FPS", entity.FrameCount, entity.FrameFps);
            ImGui::TextDisabled("目录：%s", entity.FrameDirectory.c_str());
        }
        if (ImGui::TreeNode("Spine 4.2 动画")) {
            InputTextString("动画目录", entity.SpineAsset);
            InputTextString("动画名称（可空）", entity.SpineAnimation);
            if (ImGui::DragFloat("播放速度", &entity.SpineSpeed, 0.01f, 0.0f, 10.0f)) m_sceneDirty = true;
            if (ImGui::Checkbox("播放", &entity.SpinePlaying)) m_sceneDirty = true;
            if (ImGui::Button("从头播放")) {
                entity.SpineTime = 0.0f;
                m_sceneDirty = true;
            }
            ImGui::SameLine();
            ImGui::TextDisabled("目录需含 .atlas + .skel/.json");
            ImGui::TreePop();
        }
        if (ImGui::TreeNode("地形 Heightmap")) {
            bool terrainEnabled = entity.Terrain.Enabled;
            if (ImGui::Checkbox("启用地形", &terrainEnabled)) {
                entity.Terrain.Enabled = terrainEnabled;
                if (terrainEnabled && entity.Terrain.Heights.empty()) ResetTerrainHeights(entity);
                m_sceneDirty = true;
            }
            if (entity.Terrain.Enabled) {
                int resolution = entity.Terrain.Resolution;
                if (ImGui::SliderInt("分辨率（单元）", &resolution, 8, 256)) {
                    entity.Terrain.Resolution = resolution;
                    ResetTerrainHeights(entity);
                }
                if (ImGui::DragFloat("宽度", &entity.Terrain.Width, 0.5f, 1.0f, 500.0f)) {
                    ++entity.Terrain.Revision;
                    m_sceneDirty = true;
                }
                if (ImGui::DragFloat("深度", &entity.Terrain.Depth, 0.5f, 1.0f, 500.0f)) {
                    ++entity.Terrain.Revision;
                    m_sceneDirty = true;
                }
                if (ImGui::DragFloat("高度缩放", &entity.Terrain.HeightScale, 0.05f, 0.1f, 100.0f)) {
                    ++entity.Terrain.Revision;
                    m_sceneDirty = true;
                }
                ImGui::SeparatorText("地形笔刷");
                ImGui::Checkbox("启用地形笔刷", &m_terrainSculpt);
                ImGui::Combo("笔刷模式", &m_terrainBrushMode, "抬高\0压低\0平滑\0");
                ImGui::DragFloat("笔刷半径", &m_terrainBrushRadius, 0.1f, 0.5f, 100.0f);
                ImGui::DragFloat("笔刷强度", &m_terrainBrushStrength, 0.01f, 0.01f, 2.0f);
                if (ImGui::Button("重置高度")) ResetTerrainHeights(entity);
                ImGui::SameLine();
                ImGui::TextDisabled("按住左键在视口中绘制");
                ImGui::TextDisabled("顶点：%d x %d，当前高度范围 %.2f ~ %.2f", entity.Terrain.Resolution + 1,
                                    entity.Terrain.Resolution + 1,
                                    entity.Terrain.Heights.empty()
                                        ? 0.0f
                                        : *std::min_element(entity.Terrain.Heights.begin(), entity.Terrain.Heights.end()),
                                    entity.Terrain.Heights.empty()
                                        ? 0.0f
                                        : *std::max_element(entity.Terrain.Heights.begin(), entity.Terrain.Heights.end()));
            }
            ImGui::TreePop();
        }
        ImGui::SeparatorText("物理");
        if (ImGui::Checkbox("物理效果（动态）", &entity.Physics)) m_sceneDirty = true;
        if (ImGui::Checkbox("使用重力", &entity.UseGravity)) m_sceneDirty = true;
        if (ImGui::Checkbox("碰撞箱", &entity.Collision)) m_sceneDirty = true;
        if (ImGui::DragFloat3("碰撞箱尺寸", &entity.ColliderSize.x, 0.02f, 0.05f, 100.0f)) m_sceneDirty = true;
        ImGui::TextDisabled("未开物理但开碰撞：作为静态碰撞体；未开碰撞：不参与碰撞");
        if (entity.ModelAsset.size() > 7 && entity.ModelAsset.substr(entity.ModelAsset.size() - 7) == ".hxskel") {
            if (ImGui::Checkbox("骨骼动画播放", &entity.SkeletalPlaying)) m_sceneDirty = true;
            ImGui::SameLine();
            if (ImGui::Button("重置骨骼时间")) {
                entity.SkeletalTime = 0.0f;
                m_sceneDirty = true;
            }
            if (ImGui::DragFloat("骨骼播放速度", &entity.SkeletalSpeed, 0.01f, 0.0f, 8.0f)) m_sceneDirty = true;
            ImGui::DragFloat("骨骼时间", &entity.SkeletalTime, 0.01f, 0.0f, 3600.0f);
        }
        if (m_selectedAsset >= 0 && m_selectedAsset < static_cast<int>(m_assets.Entries().size())) {
            const AssetEntry& selectedAsset = m_assets.Entries()[m_selectedAsset];
            if (ImGui::Button("把选中的图片/模型应用到对象")) {
                if (selectedAsset.Type == AssetType::Image) entity.TextureAsset = selectedAsset.Path;
                if (selectedAsset.Type == AssetType::Model) entity.ModelAsset = selectedAsset.Path;
                m_sceneDirty = true;
            }
        }

        ImGui::SeparatorText("场景切换");
        const char* currentTarget = "无";
        if (entity.TargetScene >= 0 && entity.TargetScene < static_cast<int>(m_context.Scenes.Scenes.size())) {
            currentTarget = m_context.Scenes.Scenes[entity.TargetScene].Name.c_str();
        }
        if (ImGui::BeginCombo("目标场景", currentTarget)) {
            if (ImGui::Selectable("无", entity.TargetScene < 0)) {
                entity.TargetScene = -1;
                m_sceneDirty = true;
            }
            for (int i = 0; i < static_cast<int>(m_context.Scenes.Scenes.size()); ++i) {
                char label[192] = {};
                std::snprintf(label, sizeof(label), "%02d  %s", i + 1, m_context.Scenes.Scenes[i].Name.c_str());
                if (ImGui::Selectable(label, entity.TargetScene == i)) {
                    entity.TargetScene = i;
                    m_sceneDirty = true;
                }
            }
            ImGui::EndCombo();
        }
        if (entity.TargetScene >= 0) {
            int portal = static_cast<int>(entity.Portal);
            if (ImGui::Combo("传送方式", &portal, "进入式\0点击式\0顺序式\0")) {
                entity.Portal = static_cast<PortalMode>(portal);
                m_sceneDirty = true;
            }
            if (entity.Portal == PortalMode::Sequence) {
                if (ImGui::DragFloat("顺序触发时间（秒）", &entity.SequenceDelay, 0.05f, 0.0f, 120.0f)) {
                    m_sceneDirty = true;
                }
            } else {
                if (ImGui::DragFloat("触发半径", &entity.TriggerRadius, 0.02f, 0.2f, 20.0f)) m_sceneDirty = true;
            }
            if (ImGui::Checkbox("只触发一次", &entity.Once)) m_sceneDirty = true;
            const char* cutsceneLabel = entity.Cutscene.empty() ? "无" : entity.Cutscene.c_str();
            if (ImGui::BeginCombo("过场动画", cutsceneLabel)) {
                if (ImGui::Selectable("无", entity.Cutscene.empty())) {
                    entity.Cutscene.clear();
                    m_sceneDirty = true;
                }
                for (const Cutscene& cutscene : scene.Cutscenes) {
                    if (ImGui::Selectable(cutscene.Name.c_str(), entity.Cutscene == cutscene.Name)) {
                        entity.Cutscene = cutscene.Name;
                        m_sceneDirty = true;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::TextDisabled("进入式：摄像机进入半径；点击式：准星点击；顺序式：到时必定执行");
        }

        ImGui::SeparatorText("动画触发");
        const char* animationLabel = entity.AnimationClip.empty() ? "无" : entity.AnimationClip.c_str();
        if (ImGui::BeginCombo("动画", animationLabel)) {
            if (ImGui::Selectable("无", entity.AnimationClip.empty())) {
                entity.AnimationClip.clear();
                m_sceneDirty = true;
            }
            for (const AnimationClip& clip : scene.Animations) {
                if (ImGui::Selectable(clip.Name.c_str(), entity.AnimationClip == clip.Name)) {
                    entity.AnimationClip = clip.Name;
                    m_sceneDirty = true;
                }
            }
            ImGui::EndCombo();
        }
        if (!entity.AnimationClip.empty()) {
            const char* targetName = entity.AnimationTargetName.empty() ? "自身" : entity.AnimationTargetName.c_str();
            if (ImGui::BeginCombo("挂载目标", targetName)) {
                if (ImGui::Selectable("自身", entity.AnimationTargetName.empty())) {
                    entity.AnimationTargetName.clear();
                    m_sceneDirty = true;
                }
                for (const Entity& targetEntity : scene.Entities) {
                    if (ImGui::Selectable(targetEntity.Name.c_str(), entity.AnimationTargetName == targetEntity.Name)) {
                        entity.AnimationTargetName = targetEntity.Name;
                        m_sceneDirty = true;
                    }
                }
                ImGui::EndCombo();
            }
            int animationTrigger = static_cast<int>(entity.AnimationTrigger);
            if (ImGui::Combo("触发方式", &animationTrigger, "点击式\0进入式\0顺序式\0")) {
                entity.AnimationTrigger = static_cast<PortalMode>(animationTrigger);
                m_sceneDirty = true;
            }
            int waitMode = static_cast<int>(entity.AnimationWait);
            if (ImGui::Combo("播放冲突", &waitMode, "等待播放完\0直接打断\0")) {
                entity.AnimationWait = static_cast<AnimationWaitMode>(waitMode);
                m_sceneDirty = true;
            }
            if (entity.AnimationTrigger == PortalMode::Sequence) {
                if (ImGui::DragFloat("顺序触发时间", &entity.AnimationSequenceDelay, 0.05f, 0.0f, 120.0f)) {
                    m_sceneDirty = true;
                }
            } else if (entity.AnimationTrigger == PortalMode::Enter) {
                if (ImGui::DragFloat("触发半径", &entity.AnimationTriggerRadius, 0.02f, 0.1f, 20.0f)) {
                    m_sceneDirty = true;
                }
            }
            if (ImGui::Checkbox("只触发一次", &entity.AnimationOnce)) m_sceneDirty = true;
            ImGui::SameLine();
            if (ImGui::Button("动画编辑器")) m_showAnimationEditor = true;
        }
    } else {
        ImGui::TextDisabled("未选中对象");
        ImGui::TextWrapped("在场景层级中选择对象，或点击“+ 方块”；也可以在视口中左键点击对象。");
    }

    ImGui::SeparatorText("场景设置");
    char sceneName[128] = {};
    CopyToBuffer(scene.Name, sceneName, sizeof(sceneName));
    if (ImGui::InputText("场景名", sceneName, sizeof(sceneName))) {
        scene.Name = sceneName;
        m_sceneDirty = true;
    }
    if (ImGui::DragFloat3("光照方向", &scene.LightDirection.x, 0.02f, -1.0f, 1.0f)) m_sceneDirty = true;
    if (ImGui::SliderFloat("环境光", &scene.Ambient, 0.0f, 1.0f)) m_sceneDirty = true;
    if (ImGui::SliderFloat("网格透明度", &scene.GridAlpha, 0.0f, 1.0f)) m_sceneDirty = true;

    ImGui::SeparatorText("场景类型");
    bool is2D = scene.Is2D;
    if (ImGui::Checkbox("2D 场景（正交画布）", &is2D)) {
        scene.Set2DMode(is2D);
        m_sceneDirty = true;
    }
    if (scene.Is2D) {
        if (ImGui::DragFloat("2D 画布高度", &scene.OrthoHeight, 0.1f, 1.0f, 200.0f)) {
            scene.OrthoHeight = std::max(0.5f, scene.OrthoHeight);
            m_sceneDirty = true;
        }
    }
    ImGui::TextDisabled("2D：图片按 Layer 从小到大遮挡；3D：保留透视、模型和骨骼。");

    ImGui::SeparatorText("物理 / 重力");
    if (ImGui::Checkbox("启用物理", &scene.PhysicsEnabled)) m_sceneDirty = true;
    if (ImGui::Checkbox("启用重力", &scene.GravityEnabled)) m_sceneDirty = true;
    if (ImGui::DragFloat3("重力", &scene.Gravity.x, 0.05f, -100.0f, 100.0f)) m_sceneDirty = true;
    ImGui::TextDisabled("默认重力 (0, -9.81, 0)，可在每个对象上关闭重力");

    ImGui::SeparatorText("场景开场");
    if (ImGui::Checkbox("打开场景时播放过场", &scene.PlayOpenCutscene)) m_sceneDirty = true;
    const char* openCutsceneLabel = scene.OpenCutscene.empty() ? "无" : scene.OpenCutscene.c_str();
    if (ImGui::BeginCombo("开场过场", openCutsceneLabel)) {
        if (ImGui::Selectable("无", scene.OpenCutscene.empty())) {
            scene.OpenCutscene.clear();
            m_sceneDirty = true;
        }
        for (const Cutscene& cutscene : scene.Cutscenes) {
            if (ImGui::Selectable(cutscene.Name.c_str(), scene.OpenCutscene == cutscene.Name)) {
                scene.OpenCutscene = cutscene.Name;
                m_sceneDirty = true;
            }
        }
        ImGui::EndCombo();
    }
    if (ImGui::Checkbox("打开场景时播放视频", &scene.OpenVideo.Visible)) m_sceneDirty = true;
    const char* openVideoLabel = scene.OpenVideo.Path.empty() ? "无" : scene.OpenVideo.Path.c_str();
    if (ImGui::BeginCombo("开场视频", openVideoLabel)) {
        if (ImGui::Selectable("无", scene.OpenVideo.Path.empty())) {
            scene.OpenVideo.Path.clear();
            m_sceneDirty = true;
        }
        for (const AssetEntry& entry : m_assets.Entries()) {
            if (entry.Type != AssetType::Video) continue;
            if (ImGui::Selectable(entry.Name.c_str(), scene.OpenVideo.Path == entry.Path)) {
                scene.OpenVideo.Path = entry.Path;
                m_sceneDirty = true;
            }
        }
        ImGui::EndCombo();
    }
    int openFit = static_cast<int>(scene.OpenVideo.Fit);
    if (ImGui::Combo("开场视频布局", &openFit, "铺满画布\0自由拉伸\0完整显示\0")) {
        scene.OpenVideo.Fit = static_cast<VideoFit>(openFit);
        m_sceneDirty = true;
    }
    if (ImGui::Checkbox("循环播放开场视频", &scene.OpenVideo.Loop)) m_sceneDirty = true;
    if (ImGui::Button("打开过场动画编辑器")) m_showCutsceneEditor = true;

    ImGui::SeparatorText("游戏摄像机");
    Camera& camera = scene.ViewCamera;
    if (ImGui::Checkbox("自由摄像机", &camera.Free)) {
        if (camera.Free) {
            camera.SetFree(camera.Position(), camera.LookTarget());
        } else {
            const Vec3 eye = camera.Position();
            const Vec3 target = camera.LookTarget();
            camera.Target = target;
            camera.Distance = Length(target - eye);
            const Vec3 direction = Normalize(eye - target);
            camera.YawDegrees = Degrees(std::atan2(direction.x, direction.z));
            camera.PitchDegrees = Degrees(std::asin(Clamp(direction.y, -1.0f, 1.0f)));
        }
        m_sceneDirty = true;
    }
    if (camera.Free) {
        if (ImGui::DragFloat3("摄像机位置", &camera.FreeEye.x, 0.05f)) m_sceneDirty = true;
        if (ImGui::DragFloat3("观察目标", &camera.FreeTarget.x, 0.05f)) m_sceneDirty = true;
    } else {
        if (ImGui::DragFloat3("观察目标", &camera.Target.x, 0.05f)) m_sceneDirty = true;
        if (ImGui::DragFloat("距离", &camera.Distance, 0.05f, 0.1f, 200.0f)) m_sceneDirty = true;
        if (ImGui::DragFloat("水平角", &camera.YawDegrees, 0.5f)) m_sceneDirty = true;
        if (ImGui::DragFloat("俯仰角", &camera.PitchDegrees, 0.5f, -89.0f, 89.0f)) m_sceneDirty = true;
    }
    if (ImGui::DragFloat("视野", &camera.FovYDegrees, 0.5f, 20.0f, 120.0f)) m_sceneDirty = true;
    if (ImGui::Button("将编辑器视角同步到游戏摄像机")) {
        camera.SetFree(m_editorCamera.Position(), m_editorCamera.LookTarget());
        m_sceneDirty = true;
    }
    if (ImGui::Button("重置编辑器视角")) ResetEditorCamera();

    ImGui::End();
}

void EditorApp::DrawViewport() {
    ImGui::Begin("视口");

    if (ImGui::Button(m_playing ? "暂停" : "播放")) m_playing = !m_playing;
    ImGui::SameLine();

    SceneManager& scenes = m_context.Scenes;
    ImGui::SetNextItemWidth(220.0f);
    if (ImGui::BeginCombo("##场景切换", scenes.Current().Name.c_str())) {
        for (int i = 0; i < static_cast<int>(scenes.Scenes.size()); ++i) {
            char label[192] = {};
            std::snprintf(label, sizeof(label), "%02d  %s", i + 1, scenes.Scenes[i].Name.c_str());
            if (ImGui::Selectable(label, i == scenes.ActiveIndex) && i != scenes.ActiveIndex) {
                SwitchScene(i);
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("上一个场景")) {
        if (scenes.Scenes.size() > 1) {
            SwitchScene((scenes.ActiveIndex + static_cast<int>(scenes.Scenes.size()) - 1) %
                        static_cast<int>(scenes.Scenes.size()));
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("下一个场景")) {
        if (scenes.Scenes.size() > 1) {
            SwitchScene((scenes.ActiveIndex + 1) % static_cast<int>(scenes.Scenes.size()));
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("+ 方块")) AddCube();
    ImGui::SameLine();
    if (ImGui::Button("+ 地形")) AddTerrain();
    ImGui::SameLine();
    if (m_selected >= 0 && m_selected < static_cast<int>(scenes.Current().Entities.size()) &&
        scenes.Current().Entities[static_cast<size_t>(m_selected)].Terrain.Enabled) {
        ImGui::Checkbox("地形笔刷", &m_terrainSculpt);
    }

    ImGui::Separator();
    const ImVec4 activeColor(0.95f, 0.55f, 0.20f, 1.0f);
    for (int i = 0; i < 3; ++i) {
        const auto mode = static_cast<TransformMode>(i);
        const bool active = (m_transformMode == mode);
        if (active) ImGui::PushStyleColor(ImGuiCol_Button, activeColor);
        if (ImGui::Button(ModeName(mode))) m_transformMode = mode;
        if (active) ImGui::PopStyleColor();
        if (i < 2) ImGui::SameLine();
    }
    ImGui::SameLine();
    if (ImGui::Button("重置编辑器视角")) ResetEditorCamera();
    ImGui::SameLine();
    if (m_mouseCaptured) ImGui::PushStyleColor(ImGuiCol_Button, activeColor);
    if (ImGui::Button(m_mouseCaptured ? "鼠标捕获中（ESC 释放）" : "鼠标捕获")) {
        SetMouseCapture(!m_mouseCaptured);
    }
    if (m_mouseCaptured) ImGui::PopStyleColor();
    ImGui::SameLine();
    ImGui::TextDisabled("Vulkan %s | %.0f 帧/秒 | %ux%u", ApiVersionString(m_context.Device.ApiVersion()).c_str(),
                        ImGui::GetIO().Framerate, m_viewportWidth, m_viewportHeight);
    if (m_restartHint) {
        ImGui::SameLine();
        ImGui::TextColored(activeColor, "重启后生效");
    }

    const ImVec2 available = ImGui::GetContentRegionAvail();
    const uint32_t width = static_cast<uint32_t>(std::max(16.0f, available.x));
    const uint32_t height = static_cast<uint32_t>(std::max(16.0f, available.y));
    if (width + 2 < m_viewportWidth || width > m_viewportWidth + 2 || height + 2 < m_viewportHeight ||
        height > m_viewportHeight + 2) {
        RecreateViewport(width, height);
    }

    if (m_viewportTexture && m_viewport.IsValid()) {
        const ImVec2 imagePosition = ImGui::GetCursorScreenPos();
        ImGui::Image((ImTextureID)(intptr_t)m_viewportTexture,
                     ImVec2(static_cast<float>(m_viewportWidth), static_cast<float>(m_viewportHeight)));
        const bool hovered = ImGui::IsItemHovered();

        m_editorCamera.Aspect = static_cast<float>(m_viewportWidth) / static_cast<float>(m_viewportHeight);
        Scene& viewportScene = m_context.Scenes.Current();
        m_editorCamera.Orthographic = viewportScene.Is2D;
        if (viewportScene.Is2D) {
            m_editorCamera.OrthoHeight = std::max(0.5f, viewportScene.OrthoHeight);
            if (!m_editorCamera.Free) m_editorCamera.SetFree({0.0f, 0.0f, 10.0f}, {0.0f, 0.0f, 0.0f});
        }
        HandleTerrainSculpt(imagePosition.x, imagePosition.y, static_cast<float>(m_viewportWidth),
                            static_cast<float>(m_viewportHeight), hovered);
        const bool sculptingSelectedTerrain =
            m_terrainSculpt && m_selected >= 0 && m_selected < static_cast<int>(viewportScene.Entities.size()) &&
            viewportScene.Entities[static_cast<size_t>(m_selected)].Terrain.Enabled;
        if (!sculptingSelectedTerrain) {
            DrawGizmoAndPick(imagePosition.x, imagePosition.y, static_cast<float>(m_viewportWidth),
                             static_cast<float>(m_viewportHeight));
        }

        const ImGuiIO& io = ImGui::GetIO();
        if (hovered && !m_gizmoDragging && !m_terrainPainting) {
            if (m_mouseCaptured) {
                if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) {
                    if (viewportScene.Is2D) m_editorCamera.Pan(io.MouseDelta.x, io.MouseDelta.y);
                    else m_editorCamera.Orbit(io.MouseDelta.x, io.MouseDelta.y);
                }
                if (io.MouseWheel != 0.0f) {
                    if (viewportScene.Is2D) m_editorCamera.OrthoHeight = std::clamp(m_editorCamera.OrthoHeight * (1.0f - io.MouseWheel * 0.12f), 0.5f, 200.0f);
                    else m_editorCamera.Zoom(io.MouseWheel);
                }
            } else {
                if (ImGui::IsMouseDragging(ImGuiMouseButton_Right)) {
                    if (viewportScene.Is2D) m_editorCamera.Pan(io.MouseDelta.x, io.MouseDelta.y);
                    else m_editorCamera.Orbit(io.MouseDelta.x, io.MouseDelta.y);
                }
                if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) {
                    m_editorCamera.Pan(io.MouseDelta.x, io.MouseDelta.y);
                }
                if (io.MouseWheel != 0.0f) {
                    if (viewportScene.Is2D) m_editorCamera.OrthoHeight = std::clamp(m_editorCamera.OrthoHeight * (1.0f - io.MouseWheel * 0.12f), 0.5f, 200.0f);
                    else m_editorCamera.Zoom(io.MouseWheel);
                }
            }

            if (!io.WantTextInput) {
                if (ImGui::IsKeyPressed(ImGuiKey_W)) m_transformMode = TransformMode::Translate;
                if (ImGui::IsKeyPressed(ImGuiKey_E)) m_transformMode = TransformMode::Rotate;
                if (ImGui::IsKeyPressed(ImGuiKey_R)) m_transformMode = TransformMode::Scale;
                if (ImGui::IsKeyPressed(ImGuiKey_Delete)) DeleteSelected();
            }
        }
    } else {
        ImGui::TextDisabled("视口不可用");
    }
    ImGui::End();
}

int EditorApp::PickEntity(float mouseX, float mouseY, float imageX, float imageY, float imageWidth,
                          float imageHeight) const {
    if (imageWidth <= 0.0f || imageHeight <= 0.0f) return -1;
    const Scene& scene = m_context.Scenes.Current();
    if (scene.Is2D) {
        const float localX = mouseX - imageX;
        const float localY = mouseY - imageY;
        const float viewHeight = std::max(0.5f, m_editorCamera.OrthoHeight);
        const float viewWidth = viewHeight * imageWidth / imageHeight;
        const float worldX = -viewWidth * 0.5f + (localX / imageWidth) * viewWidth;
        const float worldY = viewHeight * 0.5f - (localY / imageHeight) * viewHeight;
        int best = -1;
        int bestLayer = -100000;
        for (int i = 0; i < static_cast<int>(scene.Entities.size()); ++i) {
            const Entity& entity = scene.Entities[static_cast<size_t>(i)];
            if (entity.ModelAsset.size() > 0) continue;
            const float halfW = std::abs(entity.Scale.x) * 0.5f;
            const float halfH = std::abs(entity.Scale.y) * 0.5f;
            if (worldX >= entity.Position.x - halfW && worldX <= entity.Position.x + halfW &&
                worldY >= entity.Position.y - halfH && worldY <= entity.Position.y + halfH &&
                entity.Layer >= bestLayer) {
                best = i;
                bestLayer = entity.Layer;
            }
        }
        return best;
    }
    const Camera& camera = m_editorCamera;
    const Vec3 origin = camera.Position();
    const Vec3 forward = camera.Forward();
    Vec3 right = Normalize(Cross(forward, Vec3{0.0f, 1.0f, 0.0f}));
    if (Length(right) < 1e-5f) right = Vec3{1.0f, 0.0f, 0.0f};
    const Vec3 up = Cross(right, forward);

    const float ndcX = ((mouseX - imageX) / imageWidth) * 2.0f - 1.0f;
    const float ndcY = ((mouseY - imageY) / imageHeight) * 2.0f - 1.0f;
    const float tanHalf = std::tan(Radians(camera.FovYDegrees) * 0.5f);
    const Vec3 direction =
        Normalize(forward + right * (ndcX * tanHalf * camera.Aspect) - up * (ndcY * tanHalf));

    float bestT = 1e30f;
    int bestIndex = -1;
    for (int i = 0; i < static_cast<int>(scene.Entities.size()); ++i) {
        const Entity& entity = scene.Entities[i];
        if (entity.Terrain.Enabled) {
            Vec3 hit{};
            if (RaycastTerrain(entity, origin, direction, hit)) {
                const float t = Length(hit - origin);
                if (t < bestT) {
                    bestT = t;
                    bestIndex = i;
                }
            }
            continue;
        }
        const Vec3 oc = entity.Position - origin;
        const float tca = Dot(oc, direction);
        if (tca < 0.0f) continue;
        const float radius = std::max({entity.Scale.x, entity.Scale.y, entity.Scale.z}) * 1.15f;
        const float d2 = Dot(oc, oc) - tca * tca;
        if (d2 > radius * radius) continue;
        const float t = tca - std::sqrt(std::max(0.0f, radius * radius - d2));
        if (t < bestT) {
            bestT = t;
            bestIndex = i;
        }
    }
    return bestIndex;
}

void EditorApp::DrawGizmoAndPick(float imageX, float imageY, float imageWidth, float imageHeight) {
    Scene& scene = m_context.Scenes.Current();
    if (m_selected < 0 || m_selected >= static_cast<int>(scene.Entities.size())) {
        m_gizmoDragging = false;
        return;
    }

    Entity& entity = scene.Entities[m_selected];
    Camera& camera = m_editorCamera;
    const ImVec2 mouse = ImGui::GetIO().MousePos;

    const float gizmoSize = Clamp(Length(camera.Position() - entity.Position) * 0.14f, 0.3f, 6.0f);
    ImVec2 origin{};
    if (!ProjectPoint(camera, entity.Position, imageX, imageY, imageWidth, imageHeight, origin)) return;

    ImVec2 axisEnds[3]{};
    bool axisValid[3] = {false, false, false};
    for (int axis = 0; axis < 3; ++axis) {
        axisValid[axis] = ProjectPoint(camera, entity.Position + AxisVector(axis) * gizmoSize, imageX, imageY,
                                       imageWidth, imageHeight, axisEnds[axis]);
    }

    int hoveredAxis = -1;
    float bestDistance = 12.0f;
    if (m_transformMode != TransformMode::Rotate) {
        for (int axis = 0; axis < 3; ++axis) {
            if (!axisValid[axis]) continue;
            const float distance = DistancePointSegment(mouse, origin, axisEnds[axis]);
            if (distance < bestDistance) {
                bestDistance = distance;
                hoveredAxis = axis;
            }
        }
    } else {
        for (int axis = 0; axis < 3; ++axis) {
            Vec3 u;
            Vec3 v;
            if (axis == 0) { u = {0, 1, 0}; v = {0, 0, 1}; }
            if (axis == 1) { u = {1, 0, 0}; v = {0, 0, 1}; }
            if (axis == 2) { u = {1, 0, 0}; v = {0, 1, 0}; }
            ImVec2 previous{};
            bool previousValid = false;
            for (int i = 0; i <= 48; ++i) {
                const float angle = (static_cast<float>(i) / 48.0f) * kPi * 2.0f;
                const Vec3 point = entity.Position +
                                   (u * std::cos(angle) + v * std::sin(angle)) * (gizmoSize * 0.9f);
                ImVec2 projected{};
                const bool valid = ProjectPoint(camera, point, imageX, imageY, imageWidth, imageHeight, projected);
                if (valid && previousValid) {
                    const float distance = DistancePointSegment(mouse, previous, projected);
                    if (distance < bestDistance) {
                        bestDistance = distance;
                        hoveredAxis = axis;
                    }
                }
                previous = projected;
                previousValid = valid;
            }
        }
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(ImVec2(imageX, imageY), ImVec2(imageX + imageWidth, imageY + imageHeight), true);
    const ImU32 colors[3] = {IM_COL32(235, 90, 90, 255), IM_COL32(100, 205, 100, 255), IM_COL32(90, 145, 245, 255)};
    const ImU32 highlight = IM_COL32(255, 220, 90, 255);
    const int activeAxis = m_gizmoDragging ? m_gizmoAxis : hoveredAxis;

    if (m_transformMode == TransformMode::Rotate) {
        for (int axis = 0; axis < 3; ++axis) {
            Vec3 u;
            Vec3 v;
            if (axis == 0) { u = {0, 1, 0}; v = {0, 0, 1}; }
            if (axis == 1) { u = {1, 0, 0}; v = {0, 0, 1}; }
            if (axis == 2) { u = {1, 0, 0}; v = {0, 1, 0}; }
            const ImU32 color = axis == activeAxis ? highlight : colors[axis];
            const float thickness = axis == activeAxis ? 3.5f : 2.0f;
            ImVec2 previous{};
            bool previousValid = false;
            for (int i = 0; i <= 48; ++i) {
                const float angle = (static_cast<float>(i) / 48.0f) * kPi * 2.0f;
                const Vec3 point = entity.Position +
                                   (u * std::cos(angle) + v * std::sin(angle)) * (gizmoSize * 0.9f);
                ImVec2 projected{};
                const bool valid = ProjectPoint(camera, point, imageX, imageY, imageWidth, imageHeight, projected);
                if (valid && previousValid) draw->AddLine(previous, projected, color, thickness);
                previous = projected;
                previousValid = valid;
            }
            if (axisValid[axis]) {
                draw->AddText(ImVec2(axisEnds[axis].x + 4.0f, axisEnds[axis].y - 7.0f), color, AxisName(axis));
            }
        }
    } else {
        for (int axis = 0; axis < 3; ++axis) {
            if (!axisValid[axis]) continue;
            const ImU32 color = axis == activeAxis ? highlight : colors[axis];
            const float thickness = axis == activeAxis ? 4.0f : 2.5f;
            draw->AddLine(origin, axisEnds[axis], color, thickness);
            if (m_transformMode == TransformMode::Translate) {
                draw->AddCircleFilled(axisEnds[axis], axis == activeAxis ? 6.0f : 4.5f, color);
            } else {
                draw->AddRectFilled(ImVec2(axisEnds[axis].x - 4.0f, axisEnds[axis].y - 4.0f),
                                    ImVec2(axisEnds[axis].x + 4.0f, axisEnds[axis].y + 4.0f), color);
            }
            draw->AddText(ImVec2(axisEnds[axis].x + 5.0f, axisEnds[axis].y - 8.0f), color, AxisName(axis));
        }
    }

    if (entity.Collision) {
        const Vec3 half{std::abs(entity.ColliderSize.x * entity.Scale.x) * 0.5f,
                        std::abs(entity.ColliderSize.y * entity.Scale.y) * 0.5f,
                        std::abs(entity.ColliderSize.z * entity.Scale.z) * 0.5f};
        const Vec3 corners[8] = {
            entity.Position + Vec3{-half.x, -half.y, -half.z}, entity.Position + Vec3{half.x, -half.y, -half.z},
            entity.Position + Vec3{half.x, half.y, -half.z},   entity.Position + Vec3{-half.x, half.y, -half.z},
            entity.Position + Vec3{-half.x, -half.y, half.z},  entity.Position + Vec3{half.x, -half.y, half.z},
            entity.Position + Vec3{half.x, half.y, half.z},    entity.Position + Vec3{-half.x, half.y, half.z},
        };
        ImVec2 projected[8]{};
        bool valid[8]{};
        for (int i = 0; i < 8; ++i) {
            valid[i] = ProjectPoint(camera, corners[i], imageX, imageY, imageWidth, imageHeight, projected[i]);
        }
        const int edges[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
                                  {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
        const ImU32 colliderColor = entity.Physics ? IM_COL32(255, 190, 60, 220) : IM_COL32(150, 190, 255, 180);
        for (const auto& edge : edges) {
            if (valid[edge[0]] && valid[edge[1]]) {
                draw->AddLine(projected[edge[0]], projected[edge[1]], colliderColor, 1.5f);
            }
        }
    }

    draw->PopClipRect();

    const bool hovered = ImGui::IsItemHovered();
    if (!m_gizmoDragging && hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        if (hoveredAxis >= 0) {
            m_gizmoDragging = true;
            m_gizmoAxis = hoveredAxis;
            m_dragEntity = m_selected;
            m_dragStartMouseX = mouse.x;
            m_dragStartMouseY = mouse.y;
            m_dragStartPosition = entity.Position;
            m_dragStartRotation = entity.RotationDegrees;
            m_dragStartScale = entity.Scale;
            m_dragGizmoSize = gizmoSize;
            if (m_transformMode != TransformMode::Rotate && axisValid[hoveredAxis]) {
                const float dx = axisEnds[hoveredAxis].x - origin.x;
                const float dy = axisEnds[hoveredAxis].y - origin.y;
                const float length = std::sqrt(dx * dx + dy * dy);
                if (length > 1e-3f) {
                    m_dragAxisDirX = dx / length;
                    m_dragAxisDirY = dy / length;
                    m_dragUnitsPerPixel = gizmoSize / length;
                } else {
                    m_dragAxisDirX = 0.0f;
                    m_dragAxisDirY = 0.0f;
                    m_dragUnitsPerPixel = 0.0f;
                }
            }
        } else {
            m_selected = PickEntity(mouse.x, mouse.y, imageX, imageY, imageWidth, imageHeight);
        }
    }

    if (m_gizmoDragging) {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) || m_dragEntity != m_selected ||
            m_selected < 0 || m_selected >= static_cast<int>(scene.Entities.size())) {
            if (m_dragEntity >= 0 && m_dragEntity < static_cast<int>(scene.Entities.size())) {
                const Entity& finished = scene.Entities[m_dragEntity];
                HX_LOG_INFO("对象变换完成：位置 (%.2f, %.2f, %.2f) 旋转 (%.1f, %.1f, %.1f) 缩放 (%.2f, %.2f, %.2f)",
                            finished.Position.x, finished.Position.y, finished.Position.z,
                            finished.RotationDegrees.x, finished.RotationDegrees.y, finished.RotationDegrees.z,
                            finished.Scale.x, finished.Scale.y, finished.Scale.z);
            }
            m_gizmoDragging = false;
            m_gizmoAxis = -1;
            m_dragEntity = -1;
            return;
        }

        Entity& dragged = scene.Entities[m_dragEntity];
        const float dx = mouse.x - m_dragStartMouseX;
        const float dy = mouse.y - m_dragStartMouseY;
        if (m_transformMode == TransformMode::Rotate) {
            const float angle = (dx - dy) * 0.45f;
            AxisComponent(dragged.RotationDegrees, m_gizmoAxis) = AxisComponent(m_dragStartRotation, m_gizmoAxis) + angle;
        } else {
            const float along = (dx * m_dragAxisDirX + dy * m_dragAxisDirY) * m_dragUnitsPerPixel;
            if (m_transformMode == TransformMode::Translate) {
                dragged.Position = m_dragStartPosition;
                AxisComponent(dragged.Position, m_gizmoAxis) += along;
            } else {
                dragged.Scale = m_dragStartScale;
                float& component = AxisComponent(dragged.Scale, m_gizmoAxis);
                component = Clamp(AxisComponent(m_dragStartScale, m_gizmoAxis) + along, 0.05f, 100.0f);
            }
        }
        m_sceneDirty = true;
    }
}

void EditorApp::DrawConsole() {
    if (!m_showConsole) return;
    ImGui::Begin("控制台", nullptr, ImGuiWindowFlags_NoCollapse);
    if (ImGui::Button("清空")) Log::Clear();
    ImGui::SameLine();
    if (ImGui::Button("复制全部")) {
        const auto lines = Log::Snapshot();
        std::string text;
        for (const LogLine& line : lines) text += "[" + line.time + "] [" + Log::LevelName(line.level) + "] " + line.text + "\n";
        ImGui::SetClipboardText(text.c_str());
    }
    ImGui::SameLine();
    ImGui::Checkbox("自动滚动", &m_consoleAutoScroll);
    ImGui::SameLine();
    ImGui::Checkbox("跟踪", &m_consoleShowTrace);
    ImGui::SameLine();
    ImGui::Checkbox("信息", &m_consoleShowInfo);
    ImGui::SameLine();
    ImGui::Checkbox("警告", &m_consoleShowWarn);
    ImGui::SameLine();
    ImGui::Checkbox("错误", &m_consoleShowError);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(260.0f);
    ImGui::InputTextWithHint("##consolefilter", "过滤日志...", m_consoleFilter, sizeof(m_consoleFilter));

    const auto lines = Log::Snapshot();
    ImGui::TextDisabled("%d 条日志", static_cast<int>(lines.size()));
    ImGui::Separator();
    ImGui::BeginChild("##console", ImVec2(0, 0), true, ImGuiWindowFlags_HorizontalScrollbar);
    for (const LogLine& line : lines) {
        if (line.level == LogLevel::Trace && !m_consoleShowTrace) continue;
        if (line.level == LogLevel::Info && !m_consoleShowInfo) continue;
        if (line.level == LogLevel::Warn && !m_consoleShowWarn) continue;
        if (line.level == LogLevel::Error && !m_consoleShowError) continue;
        if (m_consoleFilter[0] != 0 && line.text.find(m_consoleFilter) == std::string::npos) continue;
        ImVec4 color(0.82f, 0.84f, 0.88f, 1.0f);
        if (line.level == LogLevel::Warn) color = ImVec4(0.95f, 0.70f, 0.25f, 1.0f);
        if (line.level == LogLevel::Error) color = ImVec4(0.95f, 0.35f, 0.32f, 1.0f);
        ImGui::TextColored(color, "[%s] [%s] %s", line.time.c_str(), Log::LevelName(line.level), line.text.c_str());
    }
    if (m_consoleAutoScroll && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f) ImGui::SetScrollHereY(1.0f);
    ImGui::EndChild();
    ImGui::End();
}

void EditorApp::DrawStats() {
    ImGui::Begin("统计");
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::Text("帧率：%.1f 帧/秒", io.Framerate);
    ImGui::Text("帧时间：%.2f 毫秒", m_frameTimeMs);
    ImGui::Text("帧序号：%d", m_frames);
    ImGui::Separator();
    ImGui::Text("显卡：%s", m_context.Device.DeviceName().c_str());
    ImGui::Text("Vulkan：%s", ApiVersionString(m_context.Device.ApiVersion()).c_str());
    ImGui::Text("目标版本：Vulkan %s", ToString(m_context.Config.Vulkan));
    ImGui::Text("交换链：%ux%u / %u 张", m_context.Swapchain.Extent().width,
                m_context.Swapchain.Extent().height, m_context.Swapchain.ImageCount());
    ImGui::Text("视口：%ux%u", m_viewportWidth, m_viewportHeight);
    ImGui::Text("场景：%s | 对象：%d | 共 %u 个场景", m_context.Scenes.Current().Name.c_str(),
                static_cast<int>(m_context.Scenes.Current().Entities.size()),
                static_cast<unsigned>(m_context.Scenes.Scenes.size()));
    ImGui::Text("绘制调用：%u", m_context.Renderer.LastDrawCalls());
    ImGui::Text("每帧飞行：%u", m_context.Device.FramesInFlight());
    ImGui::Text("变换模式：%s", ModeName(m_transformMode));
    ImGui::End();
}

void EditorApp::RecreateViewport(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0) return;
    width = std::max(16u, width);
    height = std::max(16u, height);
    if (width == m_viewportWidth && height == m_viewportHeight && m_viewport.IsValid()) return;

    m_context.Device.WaitIdle();
    if (m_viewportTexture) {
        ImGui_ImplVulkan_RemoveTexture(m_viewportTexture);
        m_viewportTexture = VK_NULL_HANDLE;
    }

    bool resized = false;
    if (!m_viewport.IsValid()) {
        resized = m_viewport.Init(m_context.Device, width, height, m_context.Swapchain.ColorFormat(),
                                  m_context.Swapchain.DepthFormat());
    } else {
        resized = m_viewport.Resize(m_context.Device, width, height);
    }
    if (!resized) {
        HX_LOG_ERROR("编辑器：视口缩放失败（%ux%u）。", width, height);
        return;
    }

    m_viewportWidth = m_viewport.Extent().width;
    m_viewportHeight = m_viewport.Extent().height;
    m_viewportTexture = ImGui_ImplVulkan_AddTexture(m_viewport.Sampler(), m_viewport.ColorView(),
                                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

void EditorApp::RenderSceneToViewport(VkCommandBuffer commandBuffer) {
    const VkExtent2D extent = m_viewport.Extent();
    if (extent.width == 0 || extent.height == 0) return;

    m_editorCamera.Aspect = static_cast<float>(extent.width) / static_cast<float>(extent.height);
    Scene& scene = m_context.Scenes.Current();
    const Vec4 clearColor{0.055f, 0.062f, 0.078f, 1.0f};
    BeginSceneRenderPass(commandBuffer, m_viewport.RenderPass(), m_viewport.Framebuffer(), extent, clearColor);
    m_context.Renderer.UpdateFrame(m_context.Device, m_context.Device.FrameIndex(), m_editorCamera, scene);
    m_context.Renderer.RenderScene(commandBuffer, scene, extent, m_context.Device.FrameIndex());
    vkCmdEndRenderPass(commandBuffer);
}

void EditorApp::HandleWindowResize() {
    if (!m_window->ConsumeResized()) return;
    if (m_window->Width() == 0 || m_window->Height() == 0) return;
    m_context.RecreateSwapchain(m_window->Width(), m_window->Height());
}

void EditorApp::AddCube() {
    Scene& scene = m_context.Scenes.Current();
    Vec3 position = m_editorCamera.LookTarget() + m_editorCamera.Forward() * 3.0f;
    position.y = std::max(position.y, 0.5f);
    m_selected = scene.AddCube("方块", position);
    m_sceneDirty = true;
    HX_LOG_INFO("已在场景“%s”中添加方块。", scene.Name.c_str());
}

void EditorApp::ResetTerrainHeights(Entity& entity) {
    entity.Terrain.Resolution = std::clamp(entity.Terrain.Resolution, 2, 256);
    const int row = entity.Terrain.Resolution + 1;
    entity.Terrain.Heights.assign(static_cast<size_t>(row) * row, 0.0f);
    ++entity.Terrain.Revision;
    m_sceneDirty = true;
}

void EditorApp::AddTerrain() {
    m_showTerrainDialog = true;
}

void EditorApp::CreateTerrain(int resolution, float width, float depth, float heightScale) {
    Scene& scene = m_context.Scenes.Current();
    Entity terrain;
    terrain.Name = "地形";
    terrain.Position = {0.0f, 0.0f, 0.0f};
    terrain.Color = {0.42f, 0.46f, 0.38f, 1.0f};
    terrain.Terrain.Enabled = true;
    terrain.Terrain.Resolution = std::clamp(resolution, 8, 256);
    terrain.Terrain.Width = std::clamp(width, 1.0f, 500.0f);
    terrain.Terrain.Depth = std::clamp(depth, 1.0f, 500.0f);
    terrain.Terrain.HeightScale = std::clamp(heightScale, 0.1f, 100.0f);
    const int row = terrain.Terrain.Resolution + 1;
    terrain.Terrain.Heights.assign(static_cast<size_t>(row) * row, 0.0f);
    terrain.Terrain.Revision = static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    scene.Entities.push_back(std::move(terrain));
    m_selected = static_cast<int>(scene.Entities.size()) - 1;
    m_terrainSculpt = true;
    m_sceneDirty = true;
    HX_LOG_INFO("已添加地形：%d x %d 单元，%.1f x %.1f，高度 %.2f", row, row,
                scene.Entities[static_cast<size_t>(m_selected)].Terrain.Width,
                scene.Entities[static_cast<size_t>(m_selected)].Terrain.Depth,
                scene.Entities[static_cast<size_t>(m_selected)].Terrain.HeightScale);
}

void EditorApp::DrawTerrainDialog() {
    if (!m_showTerrainDialog) return;
    if (!ImGui::IsPopupOpen("新建地形")) ImGui::OpenPopup("新建地形");
    if (ImGui::BeginPopupModal("新建地形", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("设置地形尺寸后再生成：");
        ImGui::InputInt("分辨率（单元）", &m_newTerrainResolution);
        ImGui::DragFloat("宽度", &m_newTerrainWidth, 0.5f, 1.0f, 500.0f);
        ImGui::DragFloat("深度", &m_newTerrainDepth, 0.5f, 1.0f, 500.0f);
        ImGui::DragFloat("高度缩放", &m_newTerrainHeightScale, 0.05f, 0.1f, 100.0f);
        ImGui::TextDisabled("分辨率范围 8–256；单元越多，笔刷越细，性能开销越高。");
        if (ImGui::Button("生成地形")) {
            m_newTerrainResolution = std::clamp(m_newTerrainResolution, 8, 256);
            CreateTerrain(m_newTerrainResolution, m_newTerrainWidth, m_newTerrainDepth, m_newTerrainHeightScale);
            m_showTerrainDialog = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("取消")) {
            m_showTerrainDialog = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

bool EditorApp::RaycastTerrain(const Entity& entity, const Vec3& origin, const Vec3& direction,
                               Vec3& hit) const {
    if (!entity.Terrain.Enabled || entity.Terrain.Heights.empty()) return false;
    const float scaleX = std::abs(entity.Scale.x) < 1e-4f ? 1.0f : entity.Scale.x;
    const float scaleY = std::abs(entity.Scale.y) < 1e-4f ? 1.0f : entity.Scale.y;
    const float scaleZ = std::abs(entity.Scale.z) < 1e-4f ? 1.0f : entity.Scale.z;
    const float halfW = entity.Terrain.Width * 0.5f * std::abs(scaleX);
    const float halfD = entity.Terrain.Depth * 0.5f * std::abs(scaleZ);
    const float minY = entity.Position.y - entity.Terrain.HeightScale * 2.0f;
    const float maxY = entity.Position.y + entity.Terrain.HeightScale * 2.0f;
    const float step = 0.08f;
    for (float t = 0.1f; t < 300.0f; t += step) {
        const Vec3 p = origin + direction * t;
        if (p.x < entity.Position.x - halfW || p.x > entity.Position.x + halfW ||
            p.z < entity.Position.z - halfD || p.z > entity.Position.z + halfD ||
            p.y < minY || p.y > maxY) {
            continue;
        }
        const float localX = (p.x - entity.Position.x) / scaleX;
        const float localZ = (p.z - entity.Position.z) / scaleZ;
        const float terrainY = entity.Position.y + SampleTerrainHeight(entity.Terrain, localX, localZ) * scaleY;
        if (p.y <= terrainY) {
            hit = {p.x, terrainY, p.z};
            return true;
        }
    }
    return false;
}

void EditorApp::ApplyTerrainBrush(Entity& entity, const Vec3& hit) {
    TerrainData& terrain = entity.Terrain;
    const int cells = std::max(2, terrain.Resolution);
    const int row = cells + 1;
    if (terrain.Heights.size() != static_cast<size_t>(row) * row) return;
    const float scaleX = std::abs(entity.Scale.x) < 1e-4f ? 1.0f : entity.Scale.x;
    const float scaleZ = std::abs(entity.Scale.z) < 1e-4f ? 1.0f : entity.Scale.z;
    const float localX = (hit.x - entity.Position.x) / scaleX;
    const float localZ = (hit.z - entity.Position.z) / scaleZ;
    const float radius = std::max(0.1f, m_terrainBrushRadius);
    const float cellW = terrain.Width / static_cast<float>(cells);
    const float cellD = terrain.Depth / static_cast<float>(cells);
    const int minX = std::clamp(static_cast<int>(std::floor((localX - radius) / cellW + cells * 0.5f)), 0, cells);
    const int maxX = std::clamp(static_cast<int>(std::ceil((localX + radius) / cellW + cells * 0.5f)), 0, cells);
    const int minZ = std::clamp(static_cast<int>(std::floor((localZ - radius) / cellD + cells * 0.5f)), 0, cells);
    const int maxZ = std::clamp(static_cast<int>(std::ceil((localZ + radius) / cellD + cells * 0.5f)), 0, cells);
    for (int z = minZ; z <= maxZ; ++z) {
        for (int x = minX; x <= maxX; ++x) {
            const float wx = (static_cast<float>(x) - cells * 0.5f) * cellW;
            const float wz = (static_cast<float>(z) - cells * 0.5f) * cellD;
            const float distance = std::sqrt((wx - localX) * (wx - localX) + (wz - localZ) * (wz - localZ));
            if (distance > radius) continue;
            const float falloff = 1.0f - distance / radius;
            const float weight = falloff * falloff;
            const int index = z * row + x;
            if (m_terrainBrushMode == 0) {
                terrain.Heights[index] += m_terrainBrushStrength * 0.02f * weight;
            } else if (m_terrainBrushMode == 1) {
                terrain.Heights[index] -= m_terrainBrushStrength * 0.02f * weight;
            } else {
                float sum = 0.0f;
                int count = 0;
                for (int dz = -1; dz <= 1; ++dz) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        sum += terrain.Heights[TerrainVertexIndex(terrain, x + dx, z + dz)];
                        ++count;
                    }
                }
                terrain.Heights[index] += ((sum / count) - terrain.Heights[index]) * m_terrainBrushStrength * weight;
            }
            terrain.Heights[index] = std::clamp(terrain.Heights[index], -2.0f, 2.0f);
        }
    }
    ++terrain.Revision;
    m_sceneDirty = true;
}

void EditorApp::HandleTerrainSculpt(float imageX, float imageY, float imageWidth, float imageHeight, bool hovered) {
    m_terrainPainting = false;
    if (!m_terrainSculpt || m_selected < 0 || !hovered) return;
    Scene& scene = m_context.Scenes.Current();
    if (m_selected >= static_cast<int>(scene.Entities.size())) return;
    Entity& entity = scene.Entities[static_cast<size_t>(m_selected)];
    if (!entity.Terrain.Enabled) return;
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) return;
    const float localX = mouse.x - imageX;
    const float localY = mouse.y - imageY;
    if (localX < 0.0f || localY < 0.0f || localX > imageWidth || localY > imageHeight) return;
    const float ndcX = (localX / imageWidth) * 2.0f - 1.0f;
    const float ndcY = (localY / imageHeight) * 2.0f - 1.0f;
    const Vec3 origin = m_editorCamera.Position();
    const Vec3 forward = m_editorCamera.Forward();
    Vec3 right = Normalize(Cross(forward, Vec3{0.0f, 1.0f, 0.0f}));
    if (Length(right) < 1e-5f) right = Vec3{1.0f, 0.0f, 0.0f};
    const Vec3 up = Cross(right, forward);
    const float tanHalf = std::tan(Radians(m_editorCamera.FovYDegrees) * 0.5f);
    const Vec3 direction = Normalize(forward + right * (ndcX * tanHalf * m_editorCamera.Aspect) -
                                     up * (ndcY * tanHalf));
    Vec3 hit;
    if (RaycastTerrain(entity, origin, direction, hit)) {
        ApplyTerrainBrush(entity, hit);
        m_terrainPainting = true;
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
}

void EditorApp::DeleteSelected() {
    Scene& scene = m_context.Scenes.Current();
    if (m_selected < 0 || m_selected >= static_cast<int>(scene.Entities.size())) return;
    scene.Remove(m_selected);
    m_selected = -1;
    m_sceneDirty = true;
    HX_LOG_INFO("已删除选中对象。");
}

void EditorApp::SaveScenes() {
    if (m_context.Scenes.SaveToFile(m_scenePath)) {
        m_sceneDirty = false;
    }
}

bool EditorApp::LoadProject(const std::string& projectFile) {
    if (projectFile.empty()) return false;
    if (!m_context.LoadProject(projectFile)) {
        m_projectMessage = "项目打开失败：" + projectFile;
        return false;
    }
    m_project = m_context.CurrentProject;
    m_assets = m_context.Assets;
    m_scenePath = m_project.SceneFile();
    const EngineConfig projectConfig = EngineConfig::Load(m_project.Resolve("Config/HXEngine.ini"));
    m_config.TouchEnabled = projectConfig.TouchEnabled;
    m_config.TouchJoystickX = projectConfig.TouchJoystickX;
    m_config.TouchJoystickY = projectConfig.TouchJoystickY;
    m_config.TouchJoystickRadius = projectConfig.TouchJoystickRadius;
    m_config.TouchOpacity = projectConfig.TouchOpacity;
    m_config.TouchLookSensitivity = projectConfig.TouchLookSensitivity;
    m_config.TouchInvertY = projectConfig.TouchInvertY;
    m_config.TouchOrientation = projectConfig.TouchOrientation;
    m_context.Renderer.ClearAssetCaches();
    m_context.Renderer.SetAssetRoot(m_project.Root);
    m_selected = -1;
    m_selectedAsset = -1;
    m_selectedCutscene = -1;
    m_showProjectPicker = false;
    m_showNewProject = false;
    m_sceneDirty = false;
    ResetEditorCamera();
    m_window->SetTitle("HXEngine 编辑器 | " + m_project.Name);
    m_projectMessage = "已打开项目：" + m_project.Name;
    HX_LOG_INFO("编辑器打开项目：%s", m_project.File.c_str());
    return true;
}

void EditorApp::CreateProject(const std::string& root, const std::string& name) {
    if (root.empty()) {
        m_projectMessage = "请选择项目根目录";
        return;
    }
    Project project;
    if (!Project::Create(root, name, project)) {
        m_projectMessage = "新建项目失败：" + root;
        return;
    }
    if (!LoadProject(project.File)) return;
    m_context.Scenes.CreateGameDefault();
    m_context.Scenes.SetProjectRoot(m_project.Root);
    m_scenePath = m_project.SceneFile();
    SaveScenes();
    m_projectMessage = "已新建项目：" + m_project.Name;
}

void EditorApp::ImportAsset(int type) {
    HWND owner = reinterpret_cast<HWND>(m_window->NativeHandle());
    const wchar_t* filter = L"图片 (*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.webp;*.tga)\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.webp;*.tga\0所有文件\0*.*\0";
    if (type == 1) filter = L"模型 (*.obj;*.fbx;*.gltf;*.glb;*.dae;*.pmx;*.pmd)\0*.obj;*.fbx;*.gltf;*.glb;*.dae;*.pmx;*.pmd\0所有文件\0*.*\0";
    if (type == 2) filter = L"视频 (*.mp4;*.mov;*.avi;*.mkv;*.webm)\0*.mp4;*.mov;*.avi;*.mkv;*.webm\0所有文件\0*.*\0";
    if (type == 3) filter = L"2D 动画 (*.json;*.skel;*.moc3;*.atlas)\0*.json;*.skel;*.moc3;*.atlas\0所有文件\0*.*\0";
    const std::string source = OpenFileDialog(owner, filter);
    if (source.empty()) return;
    if (type == 1) {
        m_pendingModelPath = source;
        m_showModelImport = true;
        return;
    }
    ImportAssetFromPath(type, source, false);
}

void EditorApp::ImportAssetFromPath(int type, const std::string& source, bool showDialog,
                                    const ModelImportOptions& modelOptions) {
    if (!m_project.IsLoaded()) {
        m_assetMessage = "请先打开或新建项目";
        return;
    }
    if (source.empty()) return;

    ImportResult result;
    if (type == 0) result = AssetImporter::ImportImage(m_project, m_assets, source, m_toolchain);
    else if (type == 1) result = AssetImporter::ImportModel(m_project, m_assets, source, m_toolchain, modelOptions);
    else if (type == 3) result = AssetImporter::Import2DAnimation(m_project, m_assets, source, m_toolchain);
    else result = AssetImporter::ImportVideo(m_project, m_assets, source, m_toolchain);
    m_assetMessage = result.Message;
    if (result.Success) {
        m_context.Assets = m_assets;
        m_context.Assets.Save();
        m_context.Renderer.SetAssetRoot(m_project.Root);
        m_selectedAsset = static_cast<int>(m_assets.Entries().size()) - 1;
        HX_LOG_INFO("%s", result.Message.c_str());
        if (showDialog) {
            MessageBoxW(reinterpret_cast<HWND>(m_window->NativeHandle()), L"资源导入成功", L"HXEngine",
                        MB_OK | MB_ICONINFORMATION);
        }
    } else {
        HX_LOG_WARN("%s", result.Message.c_str());
        if (showDialog) {
            MessageBoxW(reinterpret_cast<HWND>(m_window->NativeHandle()), L"资源导入失败", L"HXEngine",
                        MB_OK | MB_ICONWARNING);
        }
    }
}

void EditorApp::AddAssetToScene(int assetIndex) {
    if (assetIndex < 0 || assetIndex >= static_cast<int>(m_assets.Entries().size())) return;
    const AssetEntry& entry = m_assets.Entries()[assetIndex];
    Scene& scene = m_context.Scenes.Current();
    if (entry.Type == AssetType::Image || entry.Type == AssetType::Model ||
        entry.Type == AssetType::Animation2D) {
        const std::string model = entry.Type == AssetType::Model ? entry.Path : "";
        const std::string texture = entry.Type == AssetType::Image ? entry.Path
                                   : entry.Type == AssetType::Animation2D ? entry.Path
                                                                         : entry.MetaValue("texture");
        Vec3 position = m_editorCamera.LookTarget() + m_editorCamera.Forward() * 3.0f;
        position.y = std::max(0.8f, position.y);
        if (scene.Is2D) {
            position = {0.0f, 0.0f, 0.0f};
        }
        m_selected = scene.AddEntity(entry.Name, model, texture);
        scene.Entities[m_selected].Position = position;
        if (scene.Is2D) {
            scene.Entities[m_selected].Scale = {4.0f, 3.0f, 1.0f};
            scene.Entities[m_selected].Layer = 0;
            scene.Entities[m_selected].FrameDirectory = entry.MetaValue("frameDir");
            scene.Entities[m_selected].FrameCount = std::max(0, std::atoi(entry.MetaValue("frames").c_str()));
            scene.Entities[m_selected].FrameFps = static_cast<float>(std::atof(entry.MetaValue("fps").c_str()));
            if (scene.Entities[m_selected].FrameFps <= 0.0f) scene.Entities[m_selected].FrameFps = 12.0f;
            if (entry.Type == AssetType::Animation2D && entry.MetaValue("animation") == "spine") {
                std::string spineFolder = entry.MetaValue("folder");
                if (spineFolder.empty()) {
                    const std::filesystem::path sourcePath = FsPath(entry.MetaValue("source"));
                    const std::u8string parent = sourcePath.parent_path().u8string();
                    spineFolder.assign(reinterpret_cast<const char*>(parent.data()), parent.size());
                }
                scene.Entities[m_selected].SpineAsset = spineFolder;
                scene.Entities[m_selected].SpineAtlas = entry.MetaValue("atlas");
                scene.Entities[m_selected].SpineSkeleton = entry.MetaValue("skeleton");
                scene.Entities[m_selected].SpineTime = 0.0f;
                scene.Entities[m_selected].SpinePlaying = true;
            }
        }
        if (entry.Path.size() > 7 && entry.Path.substr(entry.Path.size() - 7) == ".hxskel") {
            scene.Entities[m_selected].SkeletalPlaying = false;
        }
        m_sceneDirty = true;
    } else if (entry.Type == AssetType::Video) {
        SetSceneOpenVideo(entry.Path);
    }
}

void EditorApp::SetSceneOpenVideo(const std::string& path) {
    if (path.empty()) return;
    Scene& scene = m_context.Scenes.Current();
    scene.OpenVideo.Path = path;
    scene.OpenVideo.Visible = true;
    scene.OpenVideo.Fit = VideoFit::Fill;
    m_sceneDirty = true;
    HX_LOG_INFO("场景开场视频：%s", path.c_str());
}

void EditorApp::NewGameScene() {
    m_context.Scenes.CreateGameDefault();
    m_selected = -1;
    ResetEditorCamera();
    m_sceneDirty = true;
    HX_LOG_INFO("已新建游戏场景：仅一个摄像机。");
}

void EditorApp::NewDemoScenes() {
    m_context.Scenes.CreateEditorDemo();
    m_selected = -1;
    ResetEditorCamera();
    m_sceneDirty = true;
}

void EditorApp::SwitchScene(int index) {
    if (!m_context.Scenes.SwitchTo(index)) return;
    m_selected = -1;
    ResetEditorCamera();
}

void EditorApp::ResetEditorCamera() {
    m_editorCamera.Reset();
    m_editorCamera.Target = {0.0f, 0.2f, 0.0f};
    m_editorCamera.Distance = 8.0f;
    m_editorCamera.YawDegrees = 35.0f;
    m_editorCamera.PitchDegrees = 22.0f;
}

void EditorApp::SetMouseCapture(bool capture) {
    if (!m_window) return;
    if (capture == m_mouseCaptured) return;
    HWND hwnd = reinterpret_cast<HWND>(m_window->NativeHandle());
    m_mouseCaptured = capture;
    if (capture) {
        RECT client{};
        GetClientRect(hwnd, &client);
        POINT topLeft{client.left, client.top};
        POINT bottomRight{client.right, client.bottom};
        ClientToScreen(hwnd, &topLeft);
        ClientToScreen(hwnd, &bottomRight);
        RECT clip{topLeft.x, topLeft.y, bottomRight.x, bottomRight.y};
        ClipCursor(&clip);
        if (!m_cursorHidden) {
            ShowCursor(FALSE);
            m_cursorHidden = true;
        }
        HX_LOG_INFO("[输入] 鼠标已捕获，按 ESC 释放");
    } else {
        ClipCursor(nullptr);
        if (m_cursorHidden) {
            ShowCursor(TRUE);
            m_cursorHidden = false;
        }
        HX_LOG_INFO("[输入] 鼠标捕获已释放");
    }
}

void EditorApp::UpdateMouseCapture() {
    if (m_mouseCaptured && m_window && (!m_window->IsFocused() || m_window->IsMinimized())) {
        SetMouseCapture(false);
    }
}

void EditorApp::DrawHelpWindow() {
    if (!m_showHelp) return;

    ImGui::SetNextWindowSize(ImVec2(860.0f, 640.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("帮助 - HXEngine", &m_showHelp)) {
        ImGui::End();
        return;
    }

    if (ImGui::BeginTabBar("##帮助标签")) {
        if (ImGui::BeginTabItem("引擎介绍")) {
            ImGui::TextWrapped("HXEngine 1.0.0 是一个纯 Vulkan 的 2D/3D 引擎框架，支持 Win64 与 Android。"
                               "编辑器与运行时全部使用 C++，不依赖 OpenGL、OpenGL ES 或 Direct3D。");
            ImGui::SeparatorText("核心能力");
            ImGui::BulletText("纯 Vulkan：实例、设备、交换链、渲染通道、深度、同步、帧循环全部自管。");
            ImGui::BulletText("版本可选：Win64 支持 Vulkan 1.0 / 1.1 / 1.2 / 1.3 / 1.4；Android 默认 1.2。");
            ImGui::BulletText("双平台：Win64 编辑器 + Win64/Android 运行时。");
            ImGui::BulletText("2D/3D：前向 3D 渲染 + 像素坐标 2D 精灵层。");
            ImGui::BulletText("场景编辑：多场景、场景切换、触发器、移动/旋转/缩放。");
            ImGui::BulletText("项目管理：main.hxproj、项目根目录、资源清单、项目选择窗口。");
            ImGui::BulletText("资源导入：图片、OBJ/FBX/glTF/GLB/DAE 骨骼模型、视频；ffmpeg/Assimp 内置。");
            ImGui::BulletText("动画：属性动画关键帧、骨骼动画帧烘焙、点击/进入/顺序触发、等待/打断。");
            ImGui::BulletText("过场与视频：摄像机关键帧、开场播放、铺满/拉伸/完整显示。");
            ImGui::BulletText("资源包：main1.obb…main*.obb，7z 低压缩，Windows 自动挂载；Android 使用 APK assets。");
            ImGui::BulletText("摄像机行为：自由飞行、WASD 移动、右键观察、Tab 切换场景。");
            ImGui::SeparatorText("适用场景");
            ImGui::TextWrapped("适合作为引擎学习、工具链验证、小型 3D 展示或游戏原型的基础工程。"
                               "当前版本是框架，资源导入、材质系统和脚本将在后续版本补充。");
            ImGui::SeparatorText("版权");
            DrawCopyrightBlock();
            ImGui::EndTabItem();
        }

        ImGuiTabItemFlags manualFlags = m_helpManualTab ? ImGuiTabItemFlags_SetSelected : 0;
        m_helpManualTab = false;
        if (ImGui::BeginTabItem("使用说明书", nullptr, manualFlags)) {
            ImGui::SeparatorText("1. 启动与界面");
            ImGui::TextWrapped("启动 HXEngine 编辑器后，左侧为“场景”和“层级”，中间为“视口”，"
                               "右侧为“检查器”和“统计”，下方为“控制台”。");
            ImGui::TextWrapped("如果还没有打开项目，会弹出项目选择：可打开 .hxproj、直接选择项目根目录，"
                               "或新建项目。项目根目录中的 main.hxproj 是默认项目文件。");
            ImGui::TextWrapped("视口内右键拖拽旋转视角，中键拖拽平移，滚轮缩放。");

            ImGui::SeparatorText("2. 场景管理");
            ImGui::TextWrapped("“场景”面板列出当前工程的全部场景。点击场景名切换，"
                               "“+ 新场景”创建空场景，“删除场景”删除当前场景。");
            ImGui::TextWrapped("场景名称、摄像机自由移动、移动速度、视角灵敏度、自动切换时间都可以在本面板或检查器中修改。");
            ImGui::TextWrapped("进入传送门方块，或在运行时按 Tab / 数字键 1-9，即可切换场景。"
                               "每个场景的“自动切换（秒）”大于 0 时会按顺序自动进入下一个场景。");

            ImGui::SeparatorText("3. 添加与编辑方块");
            ImGui::TextWrapped("点击“+ 方块”在视口前方添加方块；点击“+ 传送门”添加带场景切换的立方体。"
                               "在层级中选中对象后，检查器可直接修改名称、位置、旋转、缩放和颜色。");
            ImGui::TextWrapped("视口操作：");
            ImGui::BulletText("左键点击对象：选择。");
            ImGui::BulletText("W：移动模式，拖拽红色 X / 绿色 Y / 蓝色 Z 轴。");
            ImGui::BulletText("E：旋转模式，拖拽三个彩色圆环。");
            ImGui::BulletText("R：缩放模式，拖拽彩色轴拉伸。");
            ImGui::BulletText("Delete：删除选中对象。");
            ImGui::TextWrapped("资源面板可以导入图片（PNG/JPG/BMP → BMP）、模型（OBJ）和骨骼模型"
                               "（FBX/glTF/GLB/DAE，Assimp 烘焙为 .hxskel），也可导入视频。");
            ImGui::TextWrapped("导入 FBX/glTF/GLB/DAE 时会弹出选项：源单位（米/厘米/英寸/毫米）、"
                               "整体缩放倍率、是否合并网格。静态模型会合并节点变换，避免拉伸/错位/扭转。");
            ImGui::TextWrapped("Shift、Ctrl 等精确输入尚未实现，数值微调请使用检查器的拖拽框。");

            ImGui::SeparatorText("4. 摄像机行为");
            ImGui::TextWrapped("在检查器的“游戏摄像机”中勾选“自由摄像机”，再勾选场景面板的“摄像机自由移动”，"
                               "运行时即可用以下方式移动：");
            ImGui::BulletText("W / A / S / D：前后左右移动。");
            ImGui::BulletText("Q / E：下降 / 上升。");
            ImGui::BulletText("按住鼠标右键并拖动：环顾四周。");
            ImGui::BulletText("Shift：加速移动。");
            ImGui::BulletText("Tab：切换下一个场景。数字键 1-9：跳到指定场景。");
            ImGui::TextWrapped("视口工具栏或“视图 → 鼠标捕获”可开启鼠标捕获；捕获后移动鼠标旋转编辑器视角，按 ESC 释放。"
                               "窗口失焦或最小化会自动释放捕获。");
            ImGui::TextWrapped("场景检查器可启用物理和自定义重力，每个对象可单独设置物理效果、是否使用重力、碰撞箱。");
            ImGui::TextWrapped("Android 触控：项目 → Android 触控设置，调整左侧摇杆位置/大小、右侧滑动灵敏度、屏幕方向；"
                               "构建 Android 时会写入 APK 和 AndroidManifest.xml。");
            ImGui::TextWrapped("如果新建游戏场景时没有勾选摄像机行为，运行时会只有一个静止的摄像机，符合“打包游戏默认只有一个摄像机”的设计。");

            ImGui::SeparatorText("5. 项目与资源");
            ImGui::TextWrapped("项目面板/“项目”菜单可以打开项目根目录的 main.hxproj 或新建项目；"
                               "项目根目录包含 Config、Assets 和 main.hxproj。");
            ImGui::TextWrapped("资源面板：导入图片、OBJ 模型、FBX/glTF/GLB/DAE 骨骼模型、视频。"
                               "图片/模型可加入当前场景；视频可设为场景开场视频或过场视频。");
            ImGui::TextWrapped("图片/视频导入使用内置 ffmpeg；骨骼模型使用内置 Assimp，导入时烘焙为 .hxskel。");

            ImGui::SeparatorText("6. 动画、过场、视频与骨骼");
            ImGui::TextWrapped("“项目 → 属性动画编辑器”：新建动画，在选中对象上添加位置/旋转/缩放关键帧。"
                               "“项目 → 过场动画编辑器”：编辑摄像机关键帧、视频和淡入淡出。");
            ImGui::TextWrapped("检查器“动画触发”可指定动画、挂载目标、点击/进入/顺序触发、"
                               "等待播放完或直接打断。顺序式是到时固定执行。");
            ImGui::TextWrapped("骨骼模型加入场景后，检查器可控制骨骼播放、速度和重置时间；"
                               "触发动画会把骨骼时间归零并开始播放。");
            ImGui::TextWrapped("视频布局支持铺满画布、自由拉伸、完整显示；场景可设置打开时播放视频/过场。");
            ImGui::TextWrapped("场景检查器可切换 2D 正交画布 / 3D 透视。2D 图片按 Layer 遮挡，可平面移动、"
                               "非等比拉伸、作为背景或点击按钮；按钮可设置目标场景和可选过场动画。");
            ImGui::TextWrapped("图片/GIF 可直接导入；Spine 4.2 使用内置 spine-cpp 播放真实骨骼动画，"
                               "MOC3 先作为预览背景/按钮（需要 Cubism Core 运行时）。");

            ImGui::SeparatorText("7. 保存与打包");
            ImGui::TextWrapped("“文件 → 保存场景”会把全部场景写入 Config\\Scenes.hxscene；运行时启动时优先加载该文件，"
                               "找不到则使用仅摄像机的游戏默认场景。");
            ImGui::TextWrapped("“打包 → 测试打包（时间戳文件夹）”会生成 Dist\\运行时分发\\HXEngine_运行时_测试_时间 文件夹，"
                               "里面包含运行时、配置、场景文件和启动脚本。");
            ImGui::TextWrapped("“打包 → 发行打包（安装程序）”会直接生成运行时 MSI 安装程序，安装到当前用户目录并创建快捷方式。"
                               "发行打包需要本机安装 WiX Toolset 3.14，并且编辑器需位于完整工程目录中。");

            ImGui::TextWrapped("“打包 → 构建资源包（main*.obb）”按 1GB 分段、7z 低压缩生成资源包；"
                               "Windows 运行时把 main*.obb + 7z.exe 放在 exe 同目录即可自动解压挂载。"
                               "测试打包会生成带时间戳的文件夹，发行打包直接生成运行时 MSI。"
                               "构建 Windows/Android 可在“打包”菜单中手动选择工具链。");
            ImGui::TextWrapped("“打包 → 输出目录设置...”可自定义所有打包输出目录；"
                               "每次打包都会把命令、工具输出、退出码和生成路径写入 Logs 下的详细日志。");
            ImGui::TextWrapped("底部“控制台”常驻显示时间戳/等级日志，可过滤、自动滚动、复制全部；"
                               "Android 构建失败时还会读取 Build\\AndroidBuild.log transcript。");

            ImGui::SeparatorText("8. 帮助与版本");
            ImGui::TextWrapped("本窗口可以通过“帮助 → 引擎介绍”或“帮助 → 使用说明书”重新打开。"
                               "编辑器标题栏和统计面板会显示当前 Vulkan 目标版本与实际设备版本。");

            ImGui::SeparatorText("版权声明");
            DrawCopyrightBlock();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

void EditorApp::DrawAboutModal() {
    if (m_showAbout) {
        ImGui::OpenPopup("关于 HXEngine");
        m_showAbout = false;
    }
    if (ImGui::BeginPopupModal("关于 HXEngine", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("HXEngine %s", HX_ENGINE_VERSION);
        ImGui::Text("纯 Vulkan 2D/3D 引擎框架 · Win64 / Android");
        ImGui::Separator();
        ImGui::Text("编辑器版本：1.0.0");
        ImGui::Text("默认 Vulkan：%s", ToString(DefaultVulkanVersion()));
        ImGui::Text("显卡：%s", m_context.Device.DeviceName().c_str());
        ImGui::Separator();
        DrawCopyrightBlock();
        if (ImGui::Button("关闭")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

void EditorApp::DrawPackagingModal() {
    if (m_showPackaging) {
        ImGui::OpenPopup("打包结果");
        m_showPackaging = false;
    }
    if (ImGui::BeginPopupModal("打包结果", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (m_packagingSuccess) {
            ImGui::TextColored(ImVec4(0.45f, 0.9f, 0.45f, 1.0f), "打包成功");
        } else {
            ImGui::TextColored(ImVec4(0.95f, 0.4f, 0.35f, 1.0f), "打包失败");
        }
        ImGui::Separator();
        ImGui::TextWrapped("%s", m_packagingMessage.c_str());
        ImGui::TextWrapped("输出目录：%s", m_outputDir.c_str());
        if (!m_packagingLogPath.empty()) {
            ImGui::Separator();
            ImGui::TextWrapped("详细日志：%s", m_packagingLogPath.c_str());
        }
        if (ImGui::Button("关闭")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

void EditorApp::DrawPackagingSettings() {
    if (!m_showPackagingSettings) return;
    if (!ImGui::IsPopupOpen("打包输出设置")) ImGui::OpenPopup("打包输出设置");
    if (!ImGui::BeginPopupModal("打包输出设置", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextWrapped("测试包、资源包、Android 包和发行 MSI 都会输出到此目录。");
    InputTextString("输出目录", m_outputDir, 1024);
    ImGui::SameLine();
    if (ImGui::Button("浏览...")) {
        const std::string chosen =
            ChooseFolderDialog(reinterpret_cast<HWND>(m_window->NativeHandle()), m_outputDir);
        if (!chosen.empty()) m_outputDir = chosen;
    }
    if (ImGui::Button("恢复默认（工程 Dist）")) {
        const std::string engineRoot = FindProjectRoot();
        m_outputDir = FileSystem::Join(engineRoot.empty() ? FileSystem::ExecutableDir() : engineRoot, "Dist");
    }
    if (ImGui::Button("保存")) {
        m_outputDir = FileSystem::Normalize(m_outputDir);
        if (m_outputDir.size() < 2 || m_outputDir[1] != ':') {
            std::error_code error;
            const std::filesystem::path absolute = std::filesystem::absolute(FsPath(m_outputDir), error);
            if (!error) m_outputDir = FsString(absolute);
        }
        FileSystem::WriteText(m_outputDirConfig, "OutputDir=" + m_outputDir + "\n");
        HX_LOG_INFO("[打包] 输出目录已设置为：%s", m_outputDir.c_str());
        m_showPackagingSettings = false;
    }
    ImGui::SameLine();
    if (ImGui::Button("取消")) m_showPackagingSettings = false;
    ImGui::EndPopup();
}

void EditorApp::DrawModelImportDialog() {
    if (m_showModelImport) {
        if (!ImGui::IsPopupOpen("模型导入选项")) ImGui::OpenPopup("模型导入选项");
        m_showModelImport = false;
    }
    if (!ImGui::BeginPopupModal("模型导入选项", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextWrapped("文件：%s", FsString(FsPath(m_pendingModelPath).filename()).c_str());
    ImGui::Separator();
    const char* units[] = {"米（m）", "厘米（cm）", "英寸（inch）", "毫米（mm）"};
    ImGui::Combo("源单位", &m_importUnit, units, IM_ARRAYSIZE(units));
    ImGui::Checkbox("整体缩放", &m_importApplyScale);
    if (!m_importApplyScale) ImGui::BeginDisabled();
    ImGui::DragFloat("缩放倍率", &m_importScale, 0.01f, 0.0001f, 10000.0f, "%.4f");
    if (!m_importApplyScale) ImGui::EndDisabled();
    ImGui::Checkbox("合并网格", &m_importMergeMeshes);
    ImGui::TextDisabled("单位换算 × 缩放倍率会应用到所有顶点；取消合并时保留子网格范围。");
    ImGui::Separator();
    if (ImGui::Button("导入")) {
        ModelImportOptions options;
        options.Unit = static_cast<ModelUnit>(m_importUnit);
        options.ApplyScale = m_importApplyScale;
        options.Scale = m_importScale;
        options.MergeMeshes = m_importMergeMeshes;
        const ImportResult result = AssetImporter::ImportModel(m_project, m_assets, m_pendingModelPath, m_toolchain, options);
        m_assetMessage = result.Message;
        if (result.Success) {
            m_context.Assets = m_assets;
            m_context.Assets.Save();
            HX_LOG_INFO("[导入] %s", result.Message.c_str());
        }
        m_showModelImport = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("取消")) {
        m_showModelImport = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::OpenDependencyInstaller() {
    const std::string engineRoot = FindProjectRoot();
    std::vector<std::string> candidates;
    if (!engineRoot.empty()) {
        candidates.push_back(FileSystem::Join(engineRoot, "Tools/DependencyInstaller/HXEngine-Dependencies.html"));
    }
    candidates.push_back(
        FileSystem::Join(FileSystem::ExecutableDir(), "Tools/DependencyInstaller/HXEngine-Dependencies.html"));
    for (const std::string& candidate : candidates) {
        if (!FileSystem::Exists(candidate)) continue;
        const HINSTANCE result = ShellExecuteW(nullptr, L"open", Utf8ToWide(candidate).c_str(), nullptr, nullptr,
                                               SW_SHOWNORMAL);
        if (reinterpret_cast<intptr_t>(result) > 32) {
            HX_LOG_INFO("[依赖] 已在浏览器打开：%s", candidate.c_str());
            m_projectMessage = "已在浏览器打开依赖安装向导";
        } else {
            m_projectMessage = "无法打开浏览器：" + candidate;
        }
        return;
    }
    m_projectMessage = "未找到 Tools\\DependencyInstaller\\HXEngine-Dependencies.html";
    HX_LOG_WARN("%s", m_projectMessage.c_str());
}

void EditorApp::DrawProjectSettings() {
    if (m_showProjectSettings) {
        if (!ImGui::IsPopupOpen("项目设置")) ImGui::OpenPopup("项目设置");
        m_showProjectSettings = false;
    }
    if (!ImGui::BeginPopupModal("项目设置", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextWrapped("项目设置：Android 应用、触控、工具链、打包输出统一在这里配置。");
    ImGui::Separator();
    if (ImGui::BeginTabBar("##projectsettings")) {
        if (ImGui::BeginTabItem("Android 应用")) {
            m_settingsTab = 0;
            InputTextString("包名", m_project.AndroidPackage, 256);
            InputTextString("应用名称", m_project.AndroidAppName, 128);
            InputTextString("图标 PNG", m_project.AndroidIcon, 1024);
            if (ImGui::Button("选择图标并转换为 1920×1920...")) {
                const std::string source = OpenFileDialog(
                    reinterpret_cast<HWND>(m_window->NativeHandle()),
                    L"图标 (*.png;*.jpg;*.jpeg;*.bmp;*.webp;*.ico)\0*.png;*.jpg;*.jpeg;*.bmp;*.webp;*.ico\0所有文件\0*.*\0");
                if (!source.empty()) {
                    if (m_toolchain.Ffmpeg.empty() || !FileSystem::Exists(m_toolchain.Ffmpeg)) {
                        m_projectMessage = "未配置 ffmpeg，无法转换应用图标";
                    } else {
                        const std::string iconPath = m_project.Resolve("Config/Android/icon.png");
                        std::error_code ec;
                        std::filesystem::create_directories(FsPath(FileSystem::Join(m_project.Root, "Config/Android")), ec);
                        const std::string filter =
                            "scale=1920:1920:force_original_aspect_ratio=decrease,"
                            "pad=1920:1920:(ow-iw)/2:(oh-ih)/2:color=0x00000000";
                        const std::string command = QuoteArgument(m_toolchain.Ffmpeg) + " -y -loglevel error -i " +
                                                    QuoteArgument(source) + " -vf " + QuoteArgument(filter) +
                                                    " -frames:v 1 " + QuoteArgument(iconPath);
                        uint32_t exitCode = 1;
                        std::string output;
                        hx::RunProcess(command, exitCode, &output);
                        if (exitCode == 0 && FileSystem::Exists(iconPath)) {
                            m_project.AndroidIcon = m_project.Relative(iconPath);
                            m_projectMessage = "应用图标已转换：" + m_project.AndroidIcon;
                            HX_LOG_INFO("[Android] 应用图标：%s", iconPath.c_str());
                        } else {
                            m_projectMessage = "应用图标转换失败：" + output;
                        }
                    }
                }
            }
            ImGui::TextDisabled("构建时会复制到 mipmap-xxxhdpi/ic_launcher.png，并写入 AndroidManifest.xml。");
            if (!m_project.AndroidAppName.empty()) {
                ImGui::TextDisabled("最终桌面名称：%s", m_project.AndroidAppName.c_str());
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Android 触控")) {
            m_settingsTab = 1;
            ImGui::Checkbox("启用触控覆盖层", &m_config.TouchEnabled);
            ImGui::SliderFloat("摇杆中心 X", &m_config.TouchJoystickX, 0.0f, 1.0f, "%.3f");
            ImGui::SliderFloat("摇杆中心 Y（顶部为 0）", &m_config.TouchJoystickY, 0.0f, 1.0f, "%.3f");
            ImGui::SliderFloat("摇杆半径", &m_config.TouchJoystickRadius, 0.02f, 0.35f, "%.3f");
            ImGui::SliderFloat("透明度", &m_config.TouchOpacity, 0.05f, 1.0f, "%.2f");
            ImGui::SliderFloat("滑动灵敏度", &m_config.TouchLookSensitivity, 0.1f, 5.0f, "%.2f");
            ImGui::Checkbox("摇杆 Y 反转", &m_config.TouchInvertY);
            const char* orientations[] = {"自动旋转", "横屏", "竖屏", "反向横屏", "反向竖屏"};
            ImGui::Combo("屏幕方向", &m_config.TouchOrientation, orientations, IM_ARRAYSIZE(orientations));
            ImGui::TextDisabled("只保留左侧移动摇杆和右侧滑动视角；短按作为一次点击。");
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("工具链")) {
            m_settingsTab = 2;
            ImGui::TextWrapped("所有路径均可手动修改，不会自动安装工具。");
            InputTextString("ffmpeg.exe", m_toolchain.Ffmpeg);
            InputTextString("7z.exe", m_toolchain.SevenZip);
            InputTextString("CMake", m_toolchain.CMake);
            InputTextString("Visual Studio", m_toolchain.VisualStudio);
            InputTextString("Vulkan SDK", m_toolchain.VulkanSdk);
            InputTextString("JDK 21", m_toolchain.Jdk);
            InputTextString("Android SDK", m_toolchain.AndroidSdk);
            InputTextString("Android NDK", m_toolchain.AndroidNdk);
            InputTextString("Gradle", m_toolchain.Gradle);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("打包输出")) {
            m_settingsTab = 3;
            ImGui::TextWrapped("测试包、资源包、Android 包和发行 MSI 都输出到此目录。");
            InputTextString("输出目录", m_outputDir, 1024);
            ImGui::SameLine();
            if (ImGui::Button("浏览...")) {
                const std::string chosen =
                    ChooseFolderDialog(reinterpret_cast<HWND>(m_window->NativeHandle()), m_outputDir);
                if (!chosen.empty()) m_outputDir = chosen;
            }
            ImGui::TextDisabled("详细日志：<输出目录>\\Logs\\打包_时间戳.log");
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::Separator();
    if (ImGui::Button("保存项目设置")) {
        bool valid = m_project.AndroidPackage.size() >= 3;
        for (char c : m_project.AndroidPackage) {
            if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_')) valid = false;
        }
        if (m_project.AndroidPackage.find('.') == std::string::npos) valid = false;
        if (!valid) {
            m_projectMessage = "包名无效：只能包含字母、数字、点、下划线，且至少包含一个点";
        } else {
            if (m_project.AndroidAppName.empty()) m_project.AndroidAppName = m_project.Name;
            m_project.Save();
            m_toolchain.Save(m_toolchainPath);
            const std::string touchPath = m_project.Resolve("Config/HXEngine.ini");
            EngineConfig touchConfig = EngineConfig::Load(touchPath);
            touchConfig.TouchEnabled = m_config.TouchEnabled;
            touchConfig.TouchJoystickX = m_config.TouchJoystickX;
            touchConfig.TouchJoystickY = m_config.TouchJoystickY;
            touchConfig.TouchJoystickRadius = m_config.TouchJoystickRadius;
            touchConfig.TouchOpacity = m_config.TouchOpacity;
            touchConfig.TouchLookSensitivity = m_config.TouchLookSensitivity;
            touchConfig.TouchInvertY = m_config.TouchInvertY;
            touchConfig.TouchOrientation = m_config.TouchOrientation;
            touchConfig.ConfigPath = touchPath;
            touchConfig.Save();
            m_outputDir = FileSystem::Normalize(m_outputDir);
            FileSystem::WriteText(m_outputDirConfig, "OutputDir=" + m_outputDir + "\n");
            m_projectMessage = "项目设置已保存";
            HX_LOG_INFO("[设置] 包名=%s 应用名=%s 图标=%s 触控=%.2f,%.2f 方向=%d 输出=%s",
                        m_project.AndroidPackage.c_str(), m_project.AndroidAppName.c_str(),
                        m_project.AndroidIcon.c_str(), m_config.TouchJoystickX, m_config.TouchJoystickY,
                        m_config.TouchOrientation, m_outputDir.c_str());
            m_showProjectSettings = false;
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("取消")) {
        m_showProjectSettings = false;
        ImGui::CloseCurrentPopup();
    }
    if (!m_projectMessage.empty()) ImGui::TextWrapped("%s", m_projectMessage.c_str());
    ImGui::EndPopup();
}

void EditorApp::DrawTouchSettings() {
    if (m_showTouchSettings) {
        if (!ImGui::IsPopupOpen("Android 触控设置")) ImGui::OpenPopup("Android 触控设置");
        m_showTouchSettings = false;
    }
    if (!ImGui::BeginPopupModal("Android 触控设置", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextWrapped("只提供左侧移动摇杆和右侧滑动视角；位置/大小按屏幕比例保存到项目 Config/HXEngine.ini。");
    ImGui::Separator();
    ImGui::Checkbox("启用触控覆盖层", &m_config.TouchEnabled);
    ImGui::SliderFloat("摇杆中心 X", &m_config.TouchJoystickX, 0.0f, 1.0f, "%.3f");
    ImGui::SliderFloat("摇杆中心 Y", &m_config.TouchJoystickY, 0.0f, 1.0f, "%.3f");
    ImGui::SliderFloat("摇杆半径", &m_config.TouchJoystickRadius, 0.02f, 0.35f, "%.3f");
    ImGui::SliderFloat("透明度", &m_config.TouchOpacity, 0.05f, 1.0f, "%.2f");
    ImGui::SliderFloat("滑动灵敏度", &m_config.TouchLookSensitivity, 0.1f, 5.0f, "%.2f");
    ImGui::Checkbox("摇杆 Y 反转", &m_config.TouchInvertY);
    const char* orientations[] = {"自动旋转", "横屏", "竖屏", "反向横屏", "反向竖屏"};
    ImGui::Combo("屏幕方向", &m_config.TouchOrientation, orientations, IM_ARRAYSIZE(orientations));

    const ImVec2 previewSize(360.0f, 190.0f);
    const ImVec2 preview = ImGui::GetCursorScreenPos();
    ImGui::Dummy(previewSize);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(preview, ImVec2(preview.x + previewSize.x, preview.y + previewSize.y),
                        IM_COL32(18, 22, 28, 255), 4.0f);
    const float minDim = std::min(previewSize.x, previewSize.y);
    const ImVec2 center(preview.x + m_config.TouchJoystickX * previewSize.x,
                        preview.y + m_config.TouchJoystickY * previewSize.y);
    const float radius = m_config.TouchJoystickRadius * minDim;
    draw->AddCircle(center, radius, IM_COL32(255, 255, 255, 120), 48, 2.0f);
    draw->AddCircleFilled(center, radius * 0.36f, IM_COL32(220, 230, 255, 150), 32);
    draw->AddText(ImVec2(preview.x + 8.0f, preview.y + 8.0f), IM_COL32(200, 220, 255, 220), "摇杆");
    draw->AddText(ImVec2(preview.x + previewSize.x - 120.0f, preview.y + previewSize.y - 24.0f),
                  IM_COL32(200, 220, 255, 180), "右侧滑动视角");

    ImGui::Separator();
    if (ImGui::Button("保存到项目")) {
        if (!m_project.IsLoaded()) {
            m_projectMessage = "请先打开项目";
        } else {
            const std::string path = m_project.Resolve("Config/HXEngine.ini");
            EngineConfig projectConfig = EngineConfig::Load(path);
            projectConfig.TouchEnabled = m_config.TouchEnabled;
            projectConfig.TouchJoystickX = m_config.TouchJoystickX;
            projectConfig.TouchJoystickY = m_config.TouchJoystickY;
            projectConfig.TouchJoystickRadius = m_config.TouchJoystickRadius;
            projectConfig.TouchOpacity = m_config.TouchOpacity;
            projectConfig.TouchLookSensitivity = m_config.TouchLookSensitivity;
            projectConfig.TouchInvertY = m_config.TouchInvertY;
            projectConfig.TouchOrientation = m_config.TouchOrientation;
            projectConfig.ConfigPath = path;
            projectConfig.Save();
            HX_LOG_INFO("[触控] 已保存：%s（摇杆 %.2f,%.2f 半径 %.2f 方向 %d）", path.c_str(),
                        m_config.TouchJoystickX, m_config.TouchJoystickY, m_config.TouchJoystickRadius,
                        m_config.TouchOrientation);
            m_showTouchSettings = false;
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("取消")) {
        m_showTouchSettings = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::BeginPackagingLog(const std::string& action) {
    m_packagingLogName = TimestampString();
    m_packagingLogPath = FileSystem::Join(m_outputDir, "Logs/打包_" + m_packagingLogName + ".log");
    m_packagingLog.clear();
    PackagingLog("==== HXEngine 打包日志 ====");
    PackagingLog("动作：" + action);
    PackagingLog("时间：" + m_packagingLogName);
    PackagingLog("输出目录：" + m_outputDir);
    PackagingLog("项目：" + (m_project.IsLoaded() ? (m_project.Name + " | " + m_project.Root) : "未打开"));
    PackagingLog("运行时目录：" + FileSystem::ExecutableDir());
    PackagingLog("工具链 ffmpeg：" + m_toolchain.Ffmpeg);
    PackagingLog("工具链 7z：" + m_toolchain.SevenZip);
}

void EditorApp::PackagingLog(const std::string& line) {
    m_packagingLog += line;
    m_packagingLog += "\n";
    HX_LOG_INFO("[打包] %s", line.c_str());
}

void EditorApp::EndPackagingLog(bool success, const std::string& summary) {
    PackagingLog(std::string("结果：") + (success ? "成功" : "失败"));
    PackagingLog("摘要：" + summary);
    PackagingLog("==== 日志结束 ====");
    std::error_code error;
    if (!m_packagingLogPath.empty()) {
        std::filesystem::create_directories(FsPath(FileSystem::Join(m_outputDir, "Logs")), error);
        FileSystem::WriteText(m_packagingLogPath, m_packagingLog);
    }
}

bool EditorApp::RunPackagingCommand(const std::string& command, const std::string& description,
                                    uint32_t& exitCode, const std::string& transcriptPath) {
    PackagingLog("步骤：" + description);
    PackagingLog("命令：" + command);
    std::string output;
    const bool started = hx::RunProcess(command, exitCode, &output, {},
                                        [this](const std::string& line) { PackagingLog("[工具] " + line); });
    PackagingLog("启动：" + std::string(started ? "是" : "否") + "，退出码：" + std::to_string(exitCode));
    if (output.empty() && !transcriptPath.empty()) {
        output = FileSystem::ReadText(transcriptPath);
        if (!output.empty()) PackagingLog("从脚本日志读取输出：" + transcriptPath);
    }
    if (!output.empty()) {
        PackagingLog("---- 工具输出开始 ----");
        // Keep the editor log readable while preserving the full output in the file.
        std::istringstream stream(output);
        std::string line;
        while (std::getline(stream, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) m_packagingLog += "  " + line + "\n";
        }
        PackagingLog("---- 工具输出结束 ----");
    }
    return started && exitCode == 0;
}

std::string EditorApp::FindProjectRoot() const {
    std::filesystem::path directory = FsPath(FileSystem::ExecutableDir());
    for (int i = 0; i < 7; ++i) {
        std::error_code ec;
        if (std::filesystem::exists(directory / "Tools" / "PackageRuntime.ps1", ec)) {
            return FsString(directory);
        }
        const std::filesystem::path parent = directory.parent_path();
        if (parent == directory) break;
        directory = parent;
    }
    return {};
}

bool EditorApp::BuildRuntimeTestPackage(std::string& outPath) {
    const std::string exeDir = FileSystem::ExecutableDir();
    std::string root = FindProjectRoot();
    if (root.empty()) root = exeDir;
    const std::string outputRoot = FileSystem::Join(m_outputDir, "运行时分发");
    const std::string folderName = "HXEngine_运行时_测试_" + TimestampString();
    const std::string folder = FileSystem::Join(outputRoot, folderName);
    PackagingLog("内置测试包输出：" + folder);

    std::error_code ec;
    std::filesystem::create_directories(FsPath(folder), ec);
    if (ec) {
        PackagingLog("创建输出目录失败：" + ec.message());
        return false;
    }
    std::filesystem::create_directories(FsPath(FileSystem::Join(folder, "Config")), ec);
    if (ec) {
        return false;
    }

    const auto copyFile = [](const std::string& from, const std::string& to) {
        std::error_code error;
        if (std::filesystem::exists(FsPath(from), error)) {
            std::filesystem::copy_file(FsPath(from), FsPath(to),
                                       std::filesystem::copy_options::overwrite_existing, error);
        }
    };

    copyFile(FileSystem::Join(exeDir, "HXRuntime.exe"), FileSystem::Join(folder, "HXRuntime.exe"));
    copyFile(FileSystem::Join(root, "README.md"), FileSystem::Join(folder, "README.md"));
    copyFile(FileSystem::Join(exeDir, "Config/HXEngine.ini"), FileSystem::Join(folder, "Config/HXEngine.ini"));
    copyFile(FileSystem::Join(exeDir, "Config/Scenes.hxscene"), FileSystem::Join(folder, "Config/Scenes.hxscene"));
    if (std::filesystem::exists(FsPath(FileSystem::Join(root, "Docs")))) {
        std::filesystem::copy(FsPath(FileSystem::Join(root, "Docs")), FsPath(FileSystem::Join(folder, "Docs")),
                              std::filesystem::copy_options::recursive |
                                  std::filesystem::copy_options::overwrite_existing, ec);
    }

    const std::string launcher =
        "@echo off\r\n"
        "cd /d \"%~dp0\"\r\n"
        "start \"\" HXRuntime.exe\r\n";
    FileSystem::WriteText(FileSystem::Join(folder, "启动游戏.bat"), launcher);

    const std::string notes =
        "HXEngine 运行时测试包\r\n"
        "生成时间：" + TimestampString() +
        "\r\n"
        "启动方式：双击“启动游戏.bat”，或直接运行 HXRuntime.exe。\r\n"
        "场景文件：Config\\Scenes.hxscene（存在时自动加载）。\r\n"
        "发行打包会生成 MSI 安装程序。\r\n";
    FileSystem::WriteText(FileSystem::Join(folder, "打包说明.txt"), notes);

    outPath = folder;
    PackagingLog("测试包完成：" + folder);
    return true;
}

void EditorApp::PackageResourcePacks() {
    BeginPackagingLog("构建资源包 main*.obb");
    SaveScenes();
    PackagingLog("场景已保存：" + m_scenePath);
    if (!m_project.IsLoaded()) {
        m_packagingMessage = "请先打开项目";
        m_packagingSuccess = false;
        m_showPackaging = true;
        EndPackagingLog(false, m_packagingMessage);
        return;
    }
    const std::string root = FindProjectRoot();
    if (root.empty()) {
        m_packagingMessage = "未找到工程根目录";
        m_packagingSuccess = false;
        m_showPackaging = true;
        EndPackagingLog(false, m_packagingMessage);
        return;
    }
    if (m_toolchain.SevenZip.empty() || !FileSystem::Exists(m_toolchain.SevenZip)) {
        m_packagingMessage = "未配置 7z.exe，无法构建资源包";
        m_packagingSuccess = false;
        m_showPackaging = true;
        EndPackagingLog(false, m_packagingMessage);
        return;
    }
    const std::string script = FileSystem::Join(root, "Tools/BuildResourcePacks.ps1");
    const std::string output = FileSystem::Join(m_outputDir, "资源包");
    const std::string arguments = "-ProjectRoot \"" + m_project.Root + "\" -OutputRoot \"" + output +
                                  "\" -SevenZip \"" + m_toolchain.SevenZip + "\" -SegmentMB 1024";
    const std::wstring command = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -File \"" + ToWide(script) +
                                 L"\" " + ToWide(arguments);
    uint32_t exitCode = 0;
    m_packagingSuccess = RunPackagingCommand(WideToUtf8(command), "构建资源包", exitCode);
    m_packagingMessage = m_packagingSuccess ? "资源包已生成：\n" + output
                                            : "资源包构建失败，退出码 " + std::to_string(exitCode);
    PackagingLog(m_packagingMessage);
    m_showPackaging = true;
    EndPackagingLog(m_packagingSuccess, m_packagingMessage);
}

void EditorApp::PackageAndroid() {
    BeginPackagingLog("Android APK 打包");
    const std::string root = FindProjectRoot();
    const std::vector<std::string> apkCandidates = {
        FileSystem::Join(root, "Dist/Android/HXEngine-Android-debug.apk"),
        FileSystem::Join(root, "Platform/Android/app/build/outputs/apk/debug/app-debug.apk"),
        FileSystem::Join(root, "Build/AndroidProject/app/build/outputs/apk/debug/app-debug.apk"),
    };
    std::string apk;
    for (const std::string& candidate : apkCandidates) {
        if (FileSystem::Exists(candidate)) {
            apk = candidate;
            break;
        }
    }
    PackagingLog("APK 源文件：" + (apk.empty() ? std::string("（未找到）") : apk));
    if (apk.empty()) {
        m_packagingSuccess = false;
        m_packagingMessage = "未找到 Android APK，请先在“打包 → 构建 Android”中构建。";
        m_showPackaging = true;
        EndPackagingLog(false, m_packagingMessage);
        return;
    }
    const std::string stamp = TimestampString();
    const std::string folder = FileSystem::Join(m_outputDir, "Android/HXEngine_Android_测试_" + stamp);
    std::error_code error;
    std::filesystem::create_directories(FsPath(folder), error);
    PackagingLog("输出文件夹：" + folder);
    std::filesystem::copy_file(FsPath(apk), FsPath(FileSystem::Join(folder, "HXEngine.apk")),
                               std::filesystem::copy_options::overwrite_existing, error);
    PackagingLog("复制 APK：" + std::string(error ? "失败" : "成功"));
    if (m_project.IsLoaded()) {
        FileSystem::WriteText(FileSystem::Join(folder, "项目.txt"),
                              "项目：" + m_project.Name + "\n资源：" + m_project.Root + "\n");
    }
    m_packagingSuccess = !error;
    m_packagingMessage = m_packagingSuccess ? "Android 包已生成：\n" + folder : "Android 包生成失败";
    m_showPackaging = true;
    EndPackagingLog(m_packagingSuccess, m_packagingMessage);
}

void EditorApp::PackageRuntime(bool release) {
    BeginPackagingLog(release ? "发行打包（运行时 MSI）" : "测试打包（时间戳文件夹）");
    SaveScenes();
    PackagingLog("场景已保存：" + m_scenePath);
    m_packagingSuccess = false;
    m_packagingMessage.clear();
    m_showPackaging = true;

    if (!release) {
        const std::string engineRoot = FindProjectRoot();
        if (m_project.IsLoaded() && !engineRoot.empty()) {
            const std::string script = FileSystem::Join(engineRoot, "Tools/PackageRuntime.ps1");
            const std::string exeDir = FileSystem::ExecutableDir();
            const std::string outputRoot = m_outputDir;
            const std::string arguments =
                "-Mode Test -ExeDir \"" + exeDir + "\" -OutputRoot \"" + outputRoot + "\" -ProjectRoot \"" +
                m_project.Root + "\" -SevenZip \"" + m_toolchain.SevenZip + "\"";
            const std::wstring command = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -File \"" +
                                         ToWide(script) + L"\" " + ToWide(arguments);
            uint32_t exitCode = 0;
            if (RunPackagingCommand(WideToUtf8(command), "测试打包脚本", exitCode)) {
                std::filesystem::path newest;
                std::filesystem::file_time_type newestTime{};
                const std::filesystem::path testRoot = FsPath(FileSystem::Join(outputRoot, "运行时分发"));
                std::error_code error;
                for (const auto& entry : std::filesystem::directory_iterator(testRoot, error)) {
                    if (!entry.is_directory()) continue;
                    const auto time = entry.last_write_time(error);
                    if (newest.empty() || time > newestTime) {
                        newest = entry.path();
                        newestTime = time;
                    }
                }
                if (!newest.empty()) {
                    m_packagingSuccess = true;
                    m_packagingMessage = "测试包已生成（含 main*.obb 资源包）：\n" + FsString(newest);
                    PackagingLog("测试包目录：" + FsString(newest));
                    EndPackagingLog(true, m_packagingMessage);
                    std::error_code logError;
                    std::filesystem::copy_file(FsPath(m_packagingLogPath),
                                               FsPath(FileSystem::Join(FsString(newest), "打包日志.txt")),
                                               std::filesystem::copy_options::overwrite_existing, logError);
                    return;
                }
            }
            m_packagingMessage = "测试打包脚本执行失败，退出码 " + std::to_string(exitCode);
            m_packagingSuccess = false;
            EndPackagingLog(false, m_packagingMessage);
            return;
        }

        PackagingLog("项目未打开或缺少脚本，使用内置测试包复制流程。");
        std::string path;
        if (BuildRuntimeTestPackage(path)) {
            m_packagingSuccess = true;
            m_packagingMessage = "测试包已生成：\n" + path;
        } else {
            m_packagingMessage = "测试包生成失败，请检查输出目录权限。";
        }
        m_showPackaging = true;
        EndPackagingLog(m_packagingSuccess, m_packagingMessage);
        return;
    }

    const std::string root = FindProjectRoot();
    if (root.empty()) {
        m_packagingMessage = "未找到打包工具 Tools\\PackageRuntime.ps1。\n请在完整工程目录中运行编辑器。";
        PackagingLog(m_packagingMessage);
        EndPackagingLog(false, m_packagingMessage);
        return;
    }
    const std::string script = FileSystem::Join(root, "Tools/PackageRuntime.ps1");
    const std::string exeDir = FileSystem::ExecutableDir();
    const std::string sceneFile = m_project.IsLoaded() ? m_project.SceneFile()
                                                       : FileSystem::Join(exeDir, "Config/Scenes.hxscene");
    const std::string outputRoot = m_outputDir;
    const std::string arguments =
        "-Mode Release -ExeDir \"" + exeDir + "\" -SceneFile \"" + sceneFile + "\" -OutputRoot \"" + outputRoot +
        "\" -ProjectRoot \"" + m_project.Root + "\" -SevenZip \"" + m_toolchain.SevenZip + "\"";
    const std::wstring command = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -File \"" +
                                 ToWide(script) + L"\" " + ToWide(arguments);
    uint32_t exitCode = 0;
    m_packagingSuccess = RunPackagingCommand(WideToUtf8(command), "发行打包脚本（WiX）", exitCode);
    if (!m_packagingSuccess) {
        m_packagingMessage = "发行打包失败，退出码：" + std::to_string(exitCode) +
                             "\n请检查 WiX Toolset 3.14 和工具链设置。";
        EndPackagingLog(false, m_packagingMessage);
        return;
    }
    m_packagingMessage = "发行安装程序已生成：\n" + FileSystem::Join(outputRoot, "HXEngine-运行时-1.0.0-x64.msi");
    m_showPackaging = true;
    EndPackagingLog(true, m_packagingMessage);
}

void EditorApp::Frame() {
    UpdateMouseCapture();
    if (m_window && m_window->IsMinimized()) {
        SetMouseCapture(false);
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
        m_timer.Reset();
        return;
    }
    HandleWindowResize();
    m_frameTimeMs = m_timer.Tick() * 1000.0;

    ImGui_ImplWin32_NewFrame();
    ImGui_ImplVulkan_NewFrame();
    ImGui::NewFrame();

    if (m_mouseCaptured && ImGui::IsKeyPressed(ImGuiKey_Escape)) SetMouseCapture(false);

    DrawDockSpace();
    DrawMenuBar();
    DrawScenes();
    DrawHierarchy();
    DrawAssets();
    DrawInspector();
    DrawViewport();
    DrawConsole();
    if (m_showStats) DrawStats();
    DrawCutsceneEditor();
    DrawAnimationEditor();
    DrawHelpWindow();
    DrawAboutModal();
    DrawPackagingModal();
    DrawPackagingSettings();
    DrawModelImportDialog();
    DrawTouchSettings();
    DrawProjectSettings();
    DrawProjectPicker();
    DrawShaderEditor();
    DrawTerrainDialog();
    DrawToolchainModal();
    DrawBuildDialog();

    const ImGuiIO& io = ImGui::GetIO();
    if (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_S) && io.KeyCtrl) {
        SaveScenes();
    }

    if (m_playing) {
        m_context.Scenes.Current().Update(static_cast<float>(m_frameTimeMs / 1000.0));
    }

    ImGui::Render();

    uint32_t imageIndex = 0;
    VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
    if (!m_context.Device.BeginFrame(m_context.Swapchain, imageIndex, commandBuffer)) {
        m_context.RecreateSwapchain(m_window->Width(), m_window->Height());
        return;
    }

    if (m_viewport.IsValid()) RenderSceneToViewport(commandBuffer);

    const VkExtent2D extent = m_context.Swapchain.Extent();
    const Vec4 clearColor{0.040f, 0.045f, 0.055f, 1.0f};
    BeginUiRenderPass(commandBuffer, m_context.Swapchain.UiRenderPass(),
                      m_context.Swapchain.UiFramebuffer(imageIndex), extent, clearColor);
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), commandBuffer);
    vkCmdEndRenderPass(commandBuffer);

    if (m_captureFrame >= 0 && m_frames == m_captureFrame && !m_config.ScreenshotPath.empty()) {
        if (RecordSwapchainScreenshot(m_context.Device, m_context.Swapchain, commandBuffer, imageIndex,
                                      m_screenshotBuffer, m_screenshotExtent)) {
            m_screenshotPending = true;
        }
    }

    const bool presented = m_context.Device.EndFrame(commandBuffer, imageIndex);
    if (!presented) m_context.RecreateSwapchain(m_window->Width(), m_window->Height());

    if (m_screenshotPending) {
        m_context.Device.WaitIdle();
        SaveScreenshotBuffer(m_context.Device, m_screenshotBuffer, m_screenshotExtent,
                             m_context.Swapchain.ColorFormat(), m_config.ScreenshotPath);
        m_screenshotBuffer.Destroy(m_context.Device);
        m_screenshotPending = false;
    }

    ++m_frames;
    if (m_config.MaxFrames > 0 && m_frames >= m_config.MaxFrames) m_running = false;
}

void EditorApp::Shutdown() {
    if (!m_window) return;
    SetMouseCapture(false);
    m_context.Device.WaitIdle();

    if (m_viewportTexture) {
        ImGui_ImplVulkan_RemoveTexture(m_viewportTexture);
        m_viewportTexture = VK_NULL_HANDLE;
    }
    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();

    if (m_imguiPool) {
        vkDestroyDescriptorPool(m_context.Device.Device, m_imguiPool, nullptr);
        m_imguiPool = VK_NULL_HANDLE;
    }

    m_screenshotBuffer.Destroy(m_context.Device);
    m_viewport.Shutdown();
    m_context.Shutdown();
    m_window->SetMessageHook(nullptr);
    m_window = nullptr;
}

} // namespace hx
