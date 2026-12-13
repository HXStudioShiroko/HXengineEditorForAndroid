#pragma once

#include "HXCore/Math.h"
#include "HXRender/Scene.h"
#include "HXRender/SpineRenderer.h"

#include <memory>
#include <string>
#include <vector>

namespace hx {

class VulkanContext;

// One Spine skeleton instance loaded from an Assets/Animations folder. The
// folder may contain .atlas + .skel/.json + one or more atlas page images.
class SpineInstance {
public:
    SpineInstance() = default;
    ~SpineInstance() = default;

    SpineInstance(const SpineInstance&) = delete;
    SpineInstance& operator=(const SpineInstance&) = delete;

    bool Load(VulkanContext& context, const std::string& folder, const std::string& atlasPath = {},
              const std::string& skeletonPath = {});
    void Shutdown();
    bool IsLoaded() const { return m_loaded; }
    const std::string& LastError() const { return m_lastError; }
    const std::string& AnimationName() const { return m_animationName; }

    // Advances the state from entity.SpineTime and appends screen-space
    // triangle batches for the current frame.
    void BuildBatches(const Scene& scene, const Entity& entity, uint32_t width, uint32_t height,
                      std::vector<SpineDrawBatch>& out);

private:
    static void* LoadTextureThunk(const char* path);
    static void UnloadTextureThunk(void* texture);
    void* LoadTexture(const std::string& path);

    VulkanContext* m_context = nullptr;
    void* m_atlas = nullptr;
    void* m_data = nullptr;
    void* m_drawable = nullptr;
    void* m_skeleton = nullptr;
    void* m_state = nullptr;
    void* m_stateData = nullptr;
    std::vector<std::unique_ptr<Texture2D>> m_textures;
    float m_boundsX = 0.0f;
    float m_boundsY = 0.0f;
    float m_boundsW = 1.0f;
    float m_boundsH = 1.0f;
    float m_lastTime = 0.0f;
    bool m_hasAnimation = false;
    bool m_loaded = false;
    std::string m_animationName;
    std::string m_folder;
    std::string m_lastError;
};

} // namespace hx
