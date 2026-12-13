#include "HXRender/SpineInstance.h"

#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"
#include "HXRHI/VulkanContext.h"

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#include "spine-cpp-lite.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace hx {
namespace {

SpineInstance* g_loadingInstance = nullptr;
VulkanContext* g_loadingContext = nullptr;
std::string g_loadingFolder;
bool g_loadingPma = false;

std::filesystem::path FsPath(const std::string& path) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(path.data()), path.size()));
}

std::string PathToUtf8(const std::filesystem::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

std::string LowerExtension(const std::string& path) {
    std::string ext = PathToUtf8(FsPath(path).extension());
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

bool IsAbsolute(const std::string& path) {
    return path.size() > 2 && std::isalpha(static_cast<unsigned char>(path[0])) && path[1] == ':' &&
           (path[2] == '\\' || path[2] == '/');
}

} // namespace

void* SpineInstance::LoadTextureThunk(const char* path) {
    if (!g_loadingInstance) return nullptr;
    return g_loadingInstance->LoadTexture(path ? path : "");
}

void SpineInstance::UnloadTextureThunk(void*) {}

void* SpineInstance::LoadTexture(const std::string& path) {
    if (!g_loadingContext || path.empty()) return nullptr;
    std::string resolved = path;
    if (!IsAbsolute(resolved)) {
        const bool alreadyRelativeToProject = resolved.rfind("Assets/", 0) == 0 ||
                                              resolved.rfind("assets/", 0) == 0;
        const bool alreadyInFolder = resolved.rfind(g_loadingFolder + "/", 0) == 0 ||
                                     resolved.rfind(g_loadingFolder + "\\", 0) == 0;
        if (!alreadyRelativeToProject && !alreadyInFolder) resolved = FileSystem::Join(g_loadingFolder, resolved);
    }
    const std::vector<uint8_t> encoded = FileSystem::ReadBinary(resolved);
    if (encoded.empty()) {
        HX_LOG_WARN("Spine 图集贴图不存在：%s", resolved.c_str());
        return nullptr;
    }
    int width = 0;
    int height = 0;
    int channels = 0;
    unsigned char* pixels = stbi_load_from_memory(encoded.data(), static_cast<int>(encoded.size()), &width, &height,
                                                  &channels, 4);
    if (!pixels || width <= 0 || height <= 0) {
        HX_LOG_WARN("Spine 图集贴图解码失败：%s", resolved.c_str());
        if (pixels) stbi_image_free(pixels);
        return nullptr;
    }
    TexturePixels texturePixels;
    texturePixels.Width = static_cast<uint32_t>(width);
    texturePixels.Height = static_cast<uint32_t>(height);
    texturePixels.RGBA.assign(pixels, pixels + static_cast<size_t>(width) * height * 4);
    stbi_image_free(pixels);
    if (!g_loadingPma) {
        // Premultiply straight-alpha atlas pages so linear filtering blends
        // edge pixels against transparent rather than black.
        for (size_t i = 0; i + 3 < texturePixels.RGBA.size(); i += 4) {
            const uint32_t a = texturePixels.RGBA[i + 3];
            if (a == 255) continue;
            texturePixels.RGBA[i + 0] = static_cast<uint8_t>(texturePixels.RGBA[i + 0] * a / 255);
            texturePixels.RGBA[i + 1] = static_cast<uint8_t>(texturePixels.RGBA[i + 1] * a / 255);
            texturePixels.RGBA[i + 2] = static_cast<uint8_t>(texturePixels.RGBA[i + 2] * a / 255);
        }
    }

    auto texture = std::make_unique<Texture2D>();
    if (!texture->Create(*g_loadingContext, texturePixels)) {
        HX_LOG_WARN("Spine 图集贴图上传失败：%s", resolved.c_str());
        return nullptr;
    }
    const size_t index = m_textures.size();
    m_textures.push_back(std::move(texture));
    // The lite API stores this token as the render command's atlas page. Keep
    // it 1-based so 0 can mean "no texture".
    return reinterpret_cast<void*>(static_cast<uintptr_t>(index + 1));
}

bool SpineInstance::Load(VulkanContext& context, const std::string& folder, const std::string& atlasPath,
                         const std::string& skeletonPath) {
    Shutdown();
    m_context = &context;
    m_folder = folder;
    HX_LOG_INFO("Spine 载入目录：%s", folder.c_str());

    std::string resolvedAtlas = atlasPath;
    std::string resolvedSkeleton = skeletonPath;
    std::string atlasStem;
    std::error_code ec;
    if (resolvedAtlas.empty() || resolvedSkeleton.empty()) {
        for (const auto& entry : std::filesystem::directory_iterator(FsPath(folder), ec)) {
            if (!entry.is_regular_file()) continue;
            const std::string path = PathToUtf8(entry.path());
            const std::string ext = LowerExtension(path);
            if (ext == ".atlas" && resolvedAtlas.empty()) {
                resolvedAtlas = path;
                atlasStem = PathToUtf8(entry.path().stem());
            }
            if ((ext == ".skel" || ext == ".json") && resolvedSkeleton.empty()) {
                resolvedSkeleton = path;
            }
            if ((ext == ".skel" || ext == ".json") && !atlasStem.empty() &&
                PathToUtf8(entry.path().stem()) == atlasStem) {
                resolvedSkeleton = path;
            }
        }
    }
    const std::string atlasPathResolved = resolvedAtlas;
    const std::string skeletonPathResolved = resolvedSkeleton;
    if (atlasPathResolved.empty() || skeletonPathResolved.empty()) {
        m_lastError = "目录中没有 .atlas + .skel/.json：" + folder;
        HX_LOG_ERROR("%s", m_lastError.c_str());
        return false;
    }
    HX_LOG_INFO("Spine 文件：atlas=%s skeleton=%s", atlasPathResolved.c_str(),
                skeletonPathResolved.c_str());

    const std::string atlasText = FileSystem::ReadText(atlasPathResolved);
    if (atlasText.empty()) {
        m_lastError = "无法读取图集：" + atlasPathResolved;
        return false;
    }
    HX_LOG_INFO("Spine 图集文本已读取：%u 字节", static_cast<unsigned>(atlasText.size()));
    std::string atlasLower = atlasText;
    std::transform(atlasLower.begin(), atlasLower.end(), atlasLower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    g_loadingPma = atlasLower.find("pma: true") != std::string::npos ||
                   atlasLower.find("pma:true") != std::string::npos;

    g_loadingInstance = this;
    g_loadingContext = &context;
    g_loadingFolder = folder;
    m_atlas = spine_atlas_load_callback(atlasText.c_str(), folder.c_str(), &SpineInstance::LoadTextureThunk,
                                         &SpineInstance::UnloadTextureThunk);
    g_loadingInstance = nullptr;
    g_loadingContext = nullptr;
    g_loadingPma = false;
    if (!m_atlas) {
        m_lastError = "Spine 图集加载失败：" + atlasPathResolved;
        HX_LOG_ERROR("%s", m_lastError.c_str());
        return false;
    }
    HX_LOG_INFO("Spine 图集已加载：%d 页", spine_atlas_get_num_image_paths(reinterpret_cast<spine_atlas>(m_atlas)));
    if (const char* atlasError = spine_atlas_get_error(reinterpret_cast<spine_atlas>(m_atlas));
        atlasError && *atlasError) {
        HX_LOG_WARN("Spine 图集警告：%s", atlasError);
    }

    const std::string ext = LowerExtension(skeletonPathResolved);
    spine_skeleton_data_result result = nullptr;
    if (ext == ".json") {
        const std::string json = FileSystem::ReadText(skeletonPathResolved);
        if (json.empty()) {
            m_lastError = "无法读取 Spine JSON：" + skeletonPathResolved;
            return false;
        }
        result = spine_skeleton_data_load_json(reinterpret_cast<spine_atlas>(m_atlas), json.c_str());
    } else {
        const std::vector<uint8_t> binary = FileSystem::ReadBinary(skeletonPathResolved);
        if (binary.empty()) {
            m_lastError = "无法读取 Spine 二进制：" + skeletonPathResolved;
            return false;
        }
        result = spine_skeleton_data_load_binary(reinterpret_cast<spine_atlas>(m_atlas), binary.data(),
                                                 static_cast<int32_t>(binary.size()));
    }
    if (!result) {
        m_lastError = "Spine 数据加载失败：" + skeletonPathResolved;
        return false;
    }
    HX_LOG_INFO("Spine 数据结果已返回");
    if (const char* error = spine_skeleton_data_result_get_error(result); error && *error) {
        m_lastError = "Spine 数据错误：" + std::string(error);
        spine_skeleton_data_result_dispose(result);
        HX_LOG_ERROR("%s", m_lastError.c_str());
        return false;
    }
    m_data = spine_skeleton_data_result_get_data(result);
    spine_skeleton_data_result_dispose(result);
    if (!m_data) {
        m_lastError = "Spine 数据为空：" + skeletonPathResolved;
        return false;
    }

    m_drawable = spine_skeleton_drawable_create(reinterpret_cast<spine_skeleton_data>(m_data));
    if (!m_drawable) {
        m_lastError = "无法创建 Spine drawable";
        return false;
    }
    HX_LOG_INFO("Spine drawable 已创建");
    m_skeleton = spine_skeleton_drawable_get_skeleton(reinterpret_cast<spine_skeleton_drawable>(m_drawable));
    m_state = spine_skeleton_drawable_get_animation_state(reinterpret_cast<spine_skeleton_drawable>(m_drawable));
    m_stateData =
        spine_skeleton_drawable_get_animation_state_data(reinterpret_cast<spine_skeleton_drawable>(m_drawable));
    if (!m_skeleton || !m_state) {
        m_lastError = "Spine skeleton/state 创建失败";
        return false;
    }

    if (m_stateData) spine_animation_state_data_set_default_mix(reinterpret_cast<spine_animation_state_data>(m_stateData), 0.2f);
    spine_skeleton_set_to_setup_pose(reinterpret_cast<spine_skeleton>(m_skeleton));
    spine_skeleton_update_world_transform(reinterpret_cast<spine_skeleton>(m_skeleton), SPINE_PHYSICS_UPDATE);

    const int animationCount = spine_skeleton_data_get_num_animations(reinterpret_cast<spine_skeleton_data>(m_data));
    if (animationCount > 0) {
        spine_animation* animations =
            spine_skeleton_data_get_animations(reinterpret_cast<spine_skeleton_data>(m_data));
        spine_animation pick = animations[0];
        for (int i = 0; i < animationCount; ++i) {
            if (spine_animation_get_duration(animations[i]) > 1.0f) {
                pick = animations[i];
                break;
            }
        }
        if (pick) {
            m_animationName = spine_animation_get_name(pick) ? spine_animation_get_name(pick) : "";
            spine_animation_state_set_animation(reinterpret_cast<spine_animation_state>(m_state), 0, pick, 1);
            m_hasAnimation = true;
        }
    }

    spine_bounds bounds = spine_skeleton_get_bounds(reinterpret_cast<spine_skeleton>(m_skeleton));
    m_boundsX = bounds ? spine_bounds_get_x(bounds) : 0.0f;
    m_boundsY = bounds ? spine_bounds_get_y(bounds) : 0.0f;
    m_boundsW = bounds ? spine_bounds_get_width(bounds) : 1.0f;
    m_boundsH = bounds ? spine_bounds_get_height(bounds) : 1.0f;
    if (m_boundsW < 0.001f) m_boundsW = 1.0f;
    if (m_boundsH < 0.001f) m_boundsH = 1.0f;
    m_lastTime = 0.0f;
    m_loaded = true;
    HX_LOG_INFO("Spine 已加载：%s | 动画 %s | 包围盒 %.2f x %.2f", folder.c_str(),
                m_animationName.empty() ? "(setup)" : m_animationName.c_str(), m_boundsW, m_boundsH);
    return true;
}

void SpineInstance::BuildBatches(const Scene& scene, const Entity& entity, uint32_t width, uint32_t height,
                                 std::vector<SpineDrawBatch>& out) {
    if (!m_loaded || !m_skeleton || width == 0 || height == 0) return;

    const float targetTime = std::max(0.0f, entity.SpineTime);
    float delta = targetTime - m_lastTime;
    if (delta < 0.0f) delta = 0.0f;
    delta = std::min(delta, 0.1f);
    m_lastTime = targetTime;
    if (!entity.SpineAnimation.empty() && entity.SpineAnimation != m_animationName) {
        spine_animation_state_set_animation_by_name(reinterpret_cast<spine_animation_state>(m_state), 0,
                                                    entity.SpineAnimation.c_str(), 1);
        m_animationName = entity.SpineAnimation;
        m_hasAnimation = true;
    }
    if (entity.SpinePlaying && m_hasAnimation) {
        spine_animation_state_update(reinterpret_cast<spine_animation_state>(m_state), delta * entity.SpineSpeed);
        spine_animation_state_apply(reinterpret_cast<spine_animation_state>(m_state),
                                    reinterpret_cast<spine_skeleton>(m_skeleton));
        spine_skeleton_update(reinterpret_cast<spine_skeleton>(m_skeleton), delta * entity.SpineSpeed);
    }
    spine_skeleton_update_world_transform(reinterpret_cast<spine_skeleton>(m_skeleton), SPINE_PHYSICS_UPDATE);

    const float viewHeight = std::max(0.5f, scene.OrthoHeight);
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    const float viewWidth = viewHeight * aspect;
    const float pxPerWorldX = static_cast<float>(width) / viewWidth;
    const float pxPerWorldY = static_cast<float>(height) / viewHeight;
    const float screenCenterX = (entity.Position.x + viewWidth * 0.5f) * pxPerWorldX;
    const float screenCenterY = (viewHeight * 0.5f - entity.Position.y) * pxPerWorldY;
    const float targetWidth = std::max(0.001f, std::abs(entity.Scale.x));
    const float targetHeight = std::max(0.001f, std::abs(entity.Scale.y));
    const float scaleX = targetWidth / m_boundsW * pxPerWorldX;
    const float scaleY = targetHeight / m_boundsH * pxPerWorldY;
    const float spineCenterX = m_boundsX + m_boundsW * 0.5f;
    const float spineCenterY = m_boundsY + m_boundsH * 0.5f;

    for (spine_render_command command = spine_skeleton_drawable_render(
             reinterpret_cast<spine_skeleton_drawable>(m_drawable));
         command; command = spine_render_command_get_next(command)) {        const int32_t vertexCount = spine_render_command_get_num_vertices(command);
        const int32_t indexCount = spine_render_command_get_num_indices(command);
        if (vertexCount <= 0 || indexCount <= 0) continue;
        const float* positions = spine_render_command_get_positions(command);
        const float* uvs = spine_render_command_get_uvs(command);
        const int32_t* colors = spine_render_command_get_colors(command);
        const uint16_t* indices = spine_render_command_get_indices(command);
        if (!positions || !uvs || !indices) continue;

        SpineDrawBatch batch;
        const int32_t page = spine_render_command_get_atlas_page(command);
        if (page > 0 && static_cast<size_t>(page - 1) < m_textures.size()) {
            batch.Texture = m_textures[static_cast<size_t>(page - 1)].get();
        }
        batch.BlendMode = static_cast<int>(spine_render_command_get_blend_mode(command));
        batch.Vertices.reserve(static_cast<size_t>(vertexCount));
        for (int32_t i = 0; i < vertexCount; ++i) {
            SpineVertex vertex;
            vertex.X = screenCenterX + (positions[i * 2] - spineCenterX) * scaleX;
            vertex.Y = screenCenterY + (positions[i * 2 + 1] - spineCenterY) * scaleY;
            vertex.U = uvs[i * 2];
            vertex.V = uvs[i * 2 + 1];
            if (colors) {
                const int32_t packed = colors[i];
                vertex.Color = Vec4{static_cast<float>(packed & 0xFF) / 255.0f,
                                    static_cast<float>((packed >> 8) & 0xFF) / 255.0f,
                                    static_cast<float>((packed >> 16) & 0xFF) / 255.0f,
                                    static_cast<float>((packed >> 24) & 0xFF) / 255.0f};
            }
            batch.Vertices.push_back(vertex);
        }
        batch.Indices.assign(indices, indices + indexCount);
        out.push_back(std::move(batch));
    }
}

void SpineInstance::Shutdown() {
    if (m_drawable) {
        spine_skeleton_drawable_dispose(reinterpret_cast<spine_skeleton_drawable>(m_drawable));
        m_drawable = nullptr;
    }
    m_skeleton = nullptr;
    m_state = nullptr;
    m_stateData = nullptr;
    if (m_data) {
        spine_skeleton_data_dispose(reinterpret_cast<spine_skeleton_data>(m_data));
        m_data = nullptr;
    }
    if (m_atlas) {
        spine_atlas_dispose(reinterpret_cast<spine_atlas>(m_atlas));
        m_atlas = nullptr;
    }
    if (m_context) {
        for (auto& texture : m_textures) {
            if (texture && texture->IsValid()) texture->Destroy(*m_context);
        }
    }
    m_textures.clear();
    m_context = nullptr;
    m_loaded = false;
    m_hasAnimation = false;
    m_animationName.clear();
    m_lastTime = 0.0f;
}

} // namespace hx
