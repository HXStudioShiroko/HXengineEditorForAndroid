#pragma once

#include "HXRHI/VulkanCommon.h"
#include "HXRHI/Texture2D.h"

#include "HXRender/Camera.h"
#include "HXRender/Mesh.h"
#include "HXRender/Scene.h"
#include "HXRender/SkeletalModel.h"
#include "HXRender/SpineInstance.h"
#include "HXRender/SpineRenderer.h"

#include <array>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace hx {

class VulkanContext;

class ForwardRenderer {
public:
    ForwardRenderer() = default;
    ~ForwardRenderer() = default;

    ForwardRenderer(const ForwardRenderer&) = delete;
    ForwardRenderer& operator=(const ForwardRenderer&) = delete;

    bool Init(VulkanContext& context, VkRenderPass sceneRenderPass, VkFormat colorFormat, VkFormat depthFormat,
              uint32_t framesInFlight);
    void Shutdown();

    void SetAssetRoot(const std::string& root) { m_assetRoot = root; }
    void ClearAssetCaches();
    void UpdateFrame(VulkanContext& context, uint32_t frameIndex, const Camera& camera, const Scene& scene);
    void RenderScene(VkCommandBuffer commandBuffer, const Scene& scene, VkExtent2D viewport, uint32_t frameIndex);

    uint32_t LastDrawCalls() const { return m_lastDrawCalls; }
    uint32_t LoadedTextureCount() const { return static_cast<uint32_t>(m_textures.size()); }
    uint32_t LoadedMeshCount() const { return static_cast<uint32_t>(m_meshes.size()); }

private:
    VkPipeline BuildPipeline(VulkanContext& context, const uint32_t* vertexSpirv, uint32_t vertexWords,
                             const uint32_t* fragmentSpirv, uint32_t fragmentWords, bool gridPipeline);
    bool CreateDescriptorResources(VulkanContext& context, uint32_t framesInFlight);
    bool CreateTextureResources(VulkanContext& context);
    Texture2D* GetTexture(const std::string& assetPath);
    VkDescriptorSet GetTextureSet(Texture2D* texture);
    Mesh* GetMesh(const std::string& assetPath);
    struct SkeletalRuntime {
        SkeletalData Data;
        std::unique_ptr<Mesh> GpuMesh;
        int CurrentFrame = -1;
    };
    struct TerrainRuntime {
        Mesh GpuMesh;
        uint64_t Revision = 0;
    };
    SkeletalRuntime* GetSkeletal(const std::string& assetPath);
    bool BuildTerrainMesh(VulkanContext& context, const Entity& entity, TerrainRuntime& runtime);
    VkPipeline GetCustomPipeline(const Scene& scene);
    void DestroyCustomPipelines();
    void DestroyAssetCaches();

    VulkanContext* m_context = nullptr;
    VkRenderPass m_renderPass = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_setLayout = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_textureSetLayout = VK_NULL_HANDLE;
    VkDescriptorPool m_descriptorPool = VK_NULL_HANDLE;
    VkDescriptorPool m_texturePool = VK_NULL_HANDLE;
    VkPipelineLayout m_pipelineLayout = VK_NULL_HANDLE;
    VkPipeline m_meshPipeline = VK_NULL_HANDLE;
    VkPipeline m_gridPipeline = VK_NULL_HANDLE;
    std::array<Buffer, 3> m_frameBuffers;
    std::vector<VkDescriptorSet> m_descriptorSets;
    Mesh m_cube;
    Mesh m_quad;
    Mesh m_grid;
    Texture2D m_whiteTexture;
    VkDescriptorSet m_whiteTextureSet = VK_NULL_HANDLE;
    std::unordered_map<std::string, std::unique_ptr<Texture2D>> m_textures;
    std::unordered_map<const Texture2D*, VkDescriptorSet> m_textureSets;
    std::unordered_map<std::string, std::unique_ptr<Mesh>> m_meshes;
    std::unordered_map<std::string, std::unique_ptr<SkeletalRuntime>> m_skeletals;
    std::unordered_map<const Entity*, std::unique_ptr<TerrainRuntime>> m_terrains;
    std::unordered_map<std::string, VkPipeline> m_customPipelines;
    std::unordered_set<std::string> m_failedCustomShaders;
    std::unordered_map<std::string, std::unique_ptr<SpineInstance>> m_spineInstances;
    SpineRenderer m_spineRenderer;
    std::string m_assetRoot;
    uint32_t m_lastDrawCalls = 0;
};

} // namespace hx
