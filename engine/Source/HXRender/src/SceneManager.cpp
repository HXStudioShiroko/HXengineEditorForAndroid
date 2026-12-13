#include "HXRender/SceneManager.h"

#include "HXCore/BuildConfig.h"
#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace hx {
namespace {

constexpr uint32_t kSceneMagic = 0x4858534E; // "HXSN"
constexpr uint32_t kSceneVersion = 12;
constexpr uint32_t kMaxScenes = 128;
constexpr uint32_t kMaxEntities = 10000;
constexpr uint32_t kMaxCutscenes = 256;
constexpr uint32_t kMaxAnimations = 512;
constexpr uint32_t kMaxKeys = 2048;
constexpr uint32_t kMaxStringLength = 4096;

template <typename T>
void WriteValue(std::vector<uint8_t>& data, const T& value) {
    const size_t offset = data.size();
    data.resize(offset + sizeof(T));
    std::memcpy(data.data() + offset, &value, sizeof(T));
}

void WriteString(std::vector<uint8_t>& data, const std::string& value) {
    const uint32_t length = static_cast<uint32_t>(value.size());
    WriteValue(data, length);
    data.insert(data.end(), value.begin(), value.end());
}

void WriteVec3(std::vector<uint8_t>& data, const Vec3& value) {
    WriteValue(data, value.x);
    WriteValue(data, value.y);
    WriteValue(data, value.z);
}

void WriteVec4(std::vector<uint8_t>& data, const Vec4& value) {
    WriteValue(data, value.x);
    WriteValue(data, value.y);
    WriteValue(data, value.z);
    WriteValue(data, value.w);
}

class Reader {
public:
    explicit Reader(const std::vector<uint8_t>& data) : m_data(data) {}

    template <typename T>
    bool Read(T& value) {
        if (m_offset + sizeof(T) > m_data.size()) return false;
        std::memcpy(&value, m_data.data() + m_offset, sizeof(T));
        m_offset += sizeof(T);
        return true;
    }

    bool ReadString(std::string& value) {
        uint32_t length = 0;
        if (!Read(length)) return false;
        if (length > kMaxStringLength || m_offset + length > m_data.size()) return false;
        value.assign(reinterpret_cast<const char*>(m_data.data() + m_offset), length);
        m_offset += length;
        return true;
    }

    bool ReadVec3(Vec3& value) {
        return Read(value.x) && Read(value.y) && Read(value.z);
    }

    bool ReadVec4(Vec4& value) {
        return Read(value.x) && Read(value.y) && Read(value.z) && Read(value.w);
    }

private:
    const std::vector<uint8_t>& m_data;
    size_t m_offset = 0;
};

void WriteCamera(std::vector<uint8_t>& data, const Camera& camera) {
    WriteValue(data, static_cast<int32_t>(camera.Free ? 1 : 0));
    WriteVec3(data, camera.Target);
    WriteValue(data, camera.Distance);
    WriteValue(data, camera.YawDegrees);
    WriteValue(data, camera.PitchDegrees);
    WriteVec3(data, camera.FreeEye);
    WriteVec3(data, camera.FreeTarget);
    WriteValue(data, camera.FovYDegrees);
    WriteValue(data, camera.NearZ);
    WriteValue(data, camera.FarZ);
    WriteValue(data, camera.Aspect);
}

bool ReadCamera(Reader& reader, Camera& camera) {
    int32_t freeMode = 0;
    if (!reader.Read(freeMode)) return false;
    camera.Free = freeMode != 0;
    if (!reader.ReadVec3(camera.Target)) return false;
    if (!reader.Read(camera.Distance)) return false;
    if (!reader.Read(camera.YawDegrees)) return false;
    if (!reader.Read(camera.PitchDegrees)) return false;
    if (!reader.ReadVec3(camera.FreeEye)) return false;
    if (!reader.ReadVec3(camera.FreeTarget)) return false;
    if (!reader.Read(camera.FovYDegrees)) return false;
    if (!reader.Read(camera.NearZ)) return false;
    if (!reader.Read(camera.FarZ)) return false;
    if (!reader.Read(camera.Aspect)) return false;
    return true;
}

void WriteCutscene(std::vector<uint8_t>& data, const Cutscene& cutscene) {
    WriteString(data, cutscene.Name);
    WriteValue(data, cutscene.Duration);
    WriteValue(data, static_cast<uint32_t>(cutscene.Keys.size()));
    for (const CutsceneKeyframe& key : cutscene.Keys) {
        WriteValue(data, key.Time);
        WriteVec3(data, key.Eye);
        WriteVec3(data, key.Target);
        WriteValue(data, key.FovYDegrees);
    }
    WriteString(data, cutscene.Video);
    WriteValue(data, static_cast<int32_t>(cutscene.Fit));
    WriteValue(data, static_cast<int32_t>(cutscene.Fade ? 1 : 0));
}

bool ReadCutscene(Reader& reader, Cutscene& cutscene) {
    if (!reader.ReadString(cutscene.Name)) return false;
    if (!reader.Read(cutscene.Duration)) return false;
    uint32_t keyCount = 0;
    if (!reader.Read(keyCount) || keyCount > kMaxKeys) return false;
    cutscene.Keys.resize(keyCount);
    for (CutsceneKeyframe& key : cutscene.Keys) {
        if (!reader.Read(key.Time)) return false;
        if (!reader.ReadVec3(key.Eye)) return false;
        if (!reader.ReadVec3(key.Target)) return false;
        if (!reader.Read(key.FovYDegrees)) return false;
    }
    if (!reader.ReadString(cutscene.Video)) return false;
    int32_t fit = 0;
    int32_t fade = 1;
    if (!reader.Read(fit)) return false;
    if (!reader.Read(fade)) return false;
    cutscene.Fit = static_cast<VideoFit>(std::clamp(fit, 0, 2));
    cutscene.Fade = fade != 0;
    return true;
}

void WriteAnimation(std::vector<uint8_t>& data, const AnimationClip& clip) {
    WriteString(data, clip.Name);
    WriteValue(data, clip.Duration);
    WriteValue(data, static_cast<int32_t>(clip.Loop ? 1 : 0));
    WriteValue(data, static_cast<uint32_t>(clip.Tracks.size()));
    for (const AnimationTrack& track : clip.Tracks) {
        WriteValue(data, static_cast<int32_t>(track.Target));
        WriteValue(data, static_cast<uint32_t>(track.Keys.size()));
        for (const AnimationKey& key : track.Keys) {
            WriteValue(data, key.Time);
            WriteVec3(data, key.Value);
        }
    }
}

bool ReadAnimation(Reader& reader, AnimationClip& clip) {
    if (!reader.ReadString(clip.Name)) return false;
    if (!reader.Read(clip.Duration)) return false;
    int32_t loop = 0;
    if (!reader.Read(loop)) return false;
    clip.Loop = loop != 0;
    uint32_t trackCount = 0;
    if (!reader.Read(trackCount) || trackCount > 8) return false;
    clip.Tracks.resize(trackCount);
    for (AnimationTrack& track : clip.Tracks) {
        int32_t target = 0;
        if (!reader.Read(target)) return false;
        track.Target = static_cast<AnimationTarget>(std::clamp(target, 0, 2));
        uint32_t keyCount = 0;
        if (!reader.Read(keyCount) || keyCount > kMaxKeys) return false;
        track.Keys.resize(keyCount);
        for (AnimationKey& key : track.Keys) {
            if (!reader.Read(key.Time)) return false;
            if (!reader.ReadVec3(key.Value)) return false;
        }
    }
    return true;
}

} // namespace

Scene& SceneManager::Current() {
    if (Scenes.empty()) CreateGameDefault();
    ActiveIndex = std::clamp(ActiveIndex, 0, static_cast<int>(Scenes.size()) - 1);
    return Scenes[ActiveIndex];
}

const Scene& SceneManager::Current() const {
    static const Scene fallback;
    if (Scenes.empty()) return fallback;
    return Scenes[std::clamp(ActiveIndex, 0, static_cast<int>(Scenes.size()) - 1)];
}

bool SceneManager::SwitchTo(int index) {
    if (index < 0 || index >= static_cast<int>(Scenes.size())) return false;
    ActiveIndex = index;
    OnSwitched();
    HX_LOG_INFO("切换场景：%s", Scenes[ActiveIndex].Name.c_str());
    return true;
}

void SceneManager::NextScene() {
    if (Scenes.size() < 2) return;
    SwitchTo((ActiveIndex + 1) % static_cast<int>(Scenes.size()));
}

int SceneManager::AddScene(const std::string& name) {
    Scene scene;
    const std::string sceneName = name.empty() ? "新场景" : name;
    scene.CreateCameraOnly(sceneName, false);
    Scenes.push_back(std::move(scene));
    return static_cast<int>(Scenes.size()) - 1;
}

void SceneManager::RemoveScene(int index) {
    if (Scenes.size() <= 1) return;
    if (index < 0 || index >= static_cast<int>(Scenes.size())) return;
    Scenes.erase(Scenes.begin() + index);
    if (ActiveIndex >= static_cast<int>(Scenes.size())) ActiveIndex = static_cast<int>(Scenes.size()) - 1;
    OnSwitched();
}

void SceneManager::CreateEditorDemo() {
    Scenes.clear();
    Scenes.reserve(4);

    {
        Scene scene;
        scene.Name = "01 · 展示厅";
        scene.CreateDefault();
        scene.CameraControlled = true;

        Entity portal;
        portal.Name = "传送门 → 旋转展台";
        portal.Position = {3.6f, 0.0f, 0.0f};
        portal.Scale = {0.45f, 1.25f, 0.45f};
        portal.Color = {0.15f, 0.85f, 0.95f, 1.0f};
        portal.AutoRotate = true;
        portal.TargetScene = 1;
        portal.TriggerRadius = 1.0f;
        scene.Entities.push_back(portal);
        Scenes.push_back(std::move(scene));
    }

    {
        Scene scene;
        scene.Name = "02 · 旋转展台";
        scene.CreateDefault();
        scene.CameraControlled = true;

        Entity portal;
        portal.Name = "传送门 → 摄像机演示";
        portal.Position = {-3.6f, 0.0f, 2.2f};
        portal.Scale = {0.45f, 1.25f, 0.45f};
        portal.Color = {0.95f, 0.30f, 0.75f, 1.0f};
        portal.AutoRotate = true;
        portal.TargetScene = 2;
        portal.TriggerRadius = 1.0f;
        scene.Entities.push_back(portal);
        Scenes.push_back(std::move(scene));
    }

    {
        Scene scene;
        scene.Name = "03 · 摄像机演示";
        scene.CreateCameraOnly(scene.Name, true);
        scene.GridAlpha = 0.18f;
        scene.ViewCamera.SetFree({0.0f, 1.7f, 8.0f}, {0.0f, 1.7f, 0.0f});

        Entity portal;
        portal.Name = "传送门 → 展示厅";
        portal.Position = {0.0f, 1.7f, 0.0f};
        portal.Scale = {1.0f, 1.0f, 1.0f};
        portal.Color = {0.95f, 0.55f, 0.20f, 1.0f};
        portal.AutoRotate = true;
        portal.TargetScene = 0;
        portal.TriggerRadius = 1.5f;
        scene.Entities.push_back(portal);
        Scenes.push_back(std::move(scene));
    }

    ActiveIndex = 0;
    OnSwitched();
    HX_LOG_INFO("已创建编辑器演示场景：%u 个", static_cast<unsigned>(Scenes.size()));
}

void SceneManager::CreateGameDefault() {
    Scenes.clear();
    Scene scene;
    scene.Name = "默认场景";
    scene.CreateCameraOnly(scene.Name, false);
    scene.GridAlpha = 0.0f;
    scene.ViewCamera.SetFree({0.0f, 1.7f, 6.0f}, {0.0f, 1.7f, 0.0f});
    Scenes.push_back(std::move(scene));
    ActiveIndex = 0;
    OnSwitched();
    HX_LOG_INFO("已创建游戏默认场景：仅一个摄像机，等待添加摄像机行为");
}

bool SceneManager::LoadOrCreate(bool editorMode) {
    (void)editorMode;
    const std::string path = DefaultScenePath();
    if (FileSystem::Exists(path)) {
        if (LoadFromFile(path)) return true;
        HX_LOG_WARN("场景文件加载失败，回退到默认场景：%s", path.c_str());
    }

    // The packaged-game default is intentionally a single camera staring at
    // an empty scene. The editor's "新建演示场景" command loads the demo set.
    CreateGameDefault();
    return !Scenes.empty();
}

bool SceneManager::LoadFromFile(const std::string& path) {
    const std::vector<uint8_t> data = FileSystem::ReadBinary(path);
    if (data.empty()) return false;

    Reader reader(data);
    uint32_t magic = 0;
    uint32_t version = 0;
    uint32_t sceneCount = 0;
    int32_t activeIndex = 0;
    if (!reader.Read(magic) || !reader.Read(version) || magic != kSceneMagic || (version < 2 || version > 12)) {
        HX_LOG_ERROR("场景文件格式不匹配：%s", path.c_str());
        return false;
    }
    if (!reader.Read(sceneCount) || sceneCount == 0 || sceneCount > kMaxScenes) return false;
    if (!reader.Read(activeIndex)) return false;

    std::vector<Scene> loaded;
    loaded.reserve(sceneCount);
    for (uint32_t s = 0; s < sceneCount; ++s) {
        Scene scene;
        int32_t cameraControlled = 0;
        uint32_t entityCount = 0;
        if (!reader.ReadString(scene.Name)) return false;
        if (!ReadCamera(reader, scene.ViewCamera)) return false;
        if (!reader.ReadVec3(scene.LightDirection)) return false;
        if (!reader.Read(scene.Ambient)) return false;
        if (!reader.Read(scene.GridHeight)) return false;
        if (!reader.Read(scene.GridAlpha)) return false;
        if (!reader.Read(cameraControlled)) return false;
        scene.CameraControlled = cameraControlled != 0;
        if (!reader.Read(scene.CameraMoveSpeed)) return false;
        if (!reader.Read(scene.CameraLookSensitivity)) return false;
        if (!reader.Read(scene.AutoAdvanceSeconds)) return false;
        if (version >= 6) {
            int32_t physicsEnabled = 1;
            int32_t gravityEnabled = 1;
            if (!reader.Read(physicsEnabled)) return false;
            if (!reader.Read(gravityEnabled)) return false;
            if (!reader.ReadVec3(scene.Gravity)) return false;
            scene.PhysicsEnabled = physicsEnabled != 0;
            scene.GravityEnabled = gravityEnabled != 0;
        }
        if (version >= 7) {
            int32_t is2D = 0;
            if (!reader.Read(is2D)) return false;
            if (!reader.Read(scene.OrthoHeight)) return false;
            scene.Is2D = is2D != 0;
        }
        if (version >= 11) {
            int32_t cameraPhysics = 0;
            if (!reader.Read(cameraPhysics)) return false;
            if (!reader.Read(scene.CameraGravity)) return false;
            if (!reader.Read(scene.CameraJumpSpeed)) return false;
            if (!reader.Read(scene.CameraHeight)) return false;
            if (!reader.Read(scene.CameraRadius)) return false;
            scene.CameraPhysics = cameraPhysics != 0;
        }
        if (version >= 12) {
            if (!reader.ReadString(scene.CustomShaderSpv)) return false;
            if (!reader.ReadString(scene.CustomShaderSource)) return false;
        }

        if (version >= 3) {
            uint32_t cutsceneCount = 0;
            if (!reader.Read(cutsceneCount) || cutsceneCount > kMaxCutscenes) return false;
            scene.Cutscenes.resize(cutsceneCount);
            for (Cutscene& cutscene : scene.Cutscenes) {
                if (!ReadCutscene(reader, cutscene)) return false;
            }
            if (!reader.ReadString(scene.OpenCutscene)) return false;
            int32_t playOpen = 0;
            if (!reader.Read(playOpen)) return false;
            scene.PlayOpenCutscene = playOpen != 0;
            if (!reader.ReadString(scene.OpenVideo.Path)) return false;
            int32_t openFit = 0;
            int32_t openLoop = 0;
            int32_t openVisible = 0;
            if (!reader.Read(openFit)) return false;
            if (!reader.Read(openLoop)) return false;
            if (!reader.Read(openVisible)) return false;
            scene.OpenVideo.Fit = static_cast<VideoFit>(std::clamp(openFit, 0, 2));
            scene.OpenVideo.Loop = openLoop != 0;
            scene.OpenVideo.Visible = openVisible != 0;
        }

        if (version >= 4) {
            uint32_t animationCount = 0;
            if (!reader.Read(animationCount) || animationCount > kMaxAnimations) return false;
            scene.Animations.resize(animationCount);
            for (AnimationClip& clip : scene.Animations) {
                if (!ReadAnimation(reader, clip)) return false;
            }
        }

        if (!reader.Read(entityCount) || entityCount > kMaxEntities) return false;
        scene.Entities.reserve(entityCount);
        for (uint32_t e = 0; e < entityCount; ++e) {
            Entity entity;
            int32_t autoRotate = 0;
            if (!reader.ReadString(entity.Name)) return false;
            if (!reader.ReadVec3(entity.Position)) return false;
            if (!reader.ReadVec3(entity.RotationDegrees)) return false;
            if (!reader.ReadVec3(entity.Scale)) return false;
            if (!reader.ReadVec4(entity.Color)) return false;
            if (!reader.Read(autoRotate)) return false;
            if (!reader.Read(entity.TargetScene)) return false;
            if (!reader.Read(entity.TriggerRadius)) return false;
            entity.AutoRotate = autoRotate != 0;
            if (version >= 3) {
                int32_t portal = 0;
                int32_t once = 1;
                if (!reader.ReadString(entity.ModelAsset)) return false;
                if (!reader.ReadString(entity.TextureAsset)) return false;
                if (!reader.Read(portal)) return false;
                if (!reader.Read(entity.SequenceDelay)) return false;
                if (!reader.ReadString(entity.Cutscene)) return false;
                if (!reader.Read(once)) return false;
                entity.Portal = static_cast<PortalMode>(std::clamp(portal, 0, 2));
                entity.Once = once != 0;
            }
            if (version >= 4) {
                int32_t animTrigger = 0;
                int32_t animWait = 0;
                int32_t animOnce = 0;
                if (!reader.ReadString(entity.AnimationClip)) return false;
                if (!reader.ReadString(entity.AnimationTargetName)) return false;
                if (!reader.Read(animTrigger)) return false;
                if (!reader.Read(entity.AnimationSequenceDelay)) return false;
                if (!reader.Read(animWait)) return false;
                if (!reader.Read(entity.AnimationTriggerRadius)) return false;
                if (!reader.Read(animOnce)) return false;
                entity.AnimationTrigger = static_cast<PortalMode>(std::clamp(animTrigger, 0, 2));
                entity.AnimationWait = static_cast<AnimationWaitMode>(std::clamp(animWait, 0, 1));
                entity.AnimationOnce = animOnce != 0;
            }
            if (version >= 5) {
                int32_t skeletalPlaying = 1;
                if (!reader.Read(entity.SkeletalTime)) return false;
                if (!reader.Read(skeletalPlaying)) return false;
                if (!reader.Read(entity.SkeletalSpeed)) return false;
                entity.SkeletalPlaying = skeletalPlaying != 0;
            }
            if (version >= 6) {
                int32_t physics = 0;
                int32_t useGravity = 1;
                int32_t collision = 1;
                if (!reader.Read(physics)) return false;
                if (!reader.Read(useGravity)) return false;
                if (!reader.Read(collision)) return false;
                if (!reader.ReadVec3(entity.ColliderSize)) return false;
                entity.Physics = physics != 0;
                entity.UseGravity = useGravity != 0;
                entity.Collision = collision != 0;
            }
            if (version >= 7) {
                int32_t layer = 0;
                if (!reader.Read(layer)) return false;
                if (!reader.ReadString(entity.FrameDirectory)) return false;
                int32_t frameCount = 0;
                if (!reader.Read(frameCount)) return false;
                if (!reader.Read(entity.FrameFps)) return false;
                if (!reader.Read(entity.ImageWidth)) return false;
                if (!reader.Read(entity.ImageHeight)) return false;
                entity.Layer = layer;
                entity.FrameCount = std::max(0, frameCount);
            }
            if (version >= 8) {
                if (!reader.ReadString(entity.SpineAsset)) return false;
                if (!reader.ReadString(entity.SpineAnimation)) return false;
                if (!reader.Read(entity.SpineTime)) return false;
                if (!reader.Read(entity.SpineSpeed)) return false;
                int32_t spinePlaying = 1;
                if (!reader.Read(spinePlaying)) return false;
                entity.SpinePlaying = spinePlaying != 0;
            }
            if (version >= 9) {
                if (!reader.ReadString(entity.SpineAtlas)) return false;
                if (!reader.ReadString(entity.SpineSkeleton)) return false;
            }
            if (version >= 10) {
                int32_t terrainEnabled = 0;
                int32_t terrainResolution = 64;
                uint32_t terrainHeightCount = 0;
                if (!reader.Read(terrainEnabled)) return false;
                if (!reader.Read(terrainResolution)) return false;
                if (!reader.Read(entity.Terrain.Width)) return false;
                if (!reader.Read(entity.Terrain.Depth)) return false;
                if (!reader.Read(entity.Terrain.HeightScale)) return false;
                if (!reader.Read(terrainHeightCount) || terrainHeightCount > 1000000) return false;
                entity.Terrain.Enabled = terrainEnabled != 0;
                entity.Terrain.Resolution = std::clamp(terrainResolution, 2, 256);
                entity.Terrain.Heights.resize(terrainHeightCount);
                for (uint32_t h = 0; h < terrainHeightCount; ++h) {
                    if (!reader.Read(entity.Terrain.Heights[h])) return false;
                }
                entity.Terrain.Revision = 1;
            }
            scene.Entities.push_back(std::move(entity));
        }
        loaded.push_back(std::move(scene));
        HX_LOG_INFO("场景已读取：%s | 2D=%d | 实体=%u", loaded.back().Name.c_str(),
                    loaded.back().Is2D ? 1 : 0, static_cast<unsigned>(loaded.back().Entities.size()));
    }

    Scenes = std::move(loaded);
    ActiveIndex = std::clamp(activeIndex, 0, static_cast<int>(Scenes.size()) - 1);
    OnSwitched();
    HX_LOG_INFO("已加载场景文件：%s（%u 个场景）", path.c_str(), static_cast<unsigned>(Scenes.size()));
    return true;
}

bool SceneManager::SaveToFile(const std::string& path) const {
    if (Scenes.empty()) return false;

    std::vector<uint8_t> data;
    WriteValue(data, kSceneMagic);
    WriteValue(data, kSceneVersion);
    WriteValue(data, static_cast<uint32_t>(Scenes.size()));
    WriteValue(data, static_cast<int32_t>(ActiveIndex));

    for (const Scene& scene : Scenes) {
        WriteString(data, scene.Name);
        WriteCamera(data, scene.ViewCamera);
        WriteVec3(data, scene.LightDirection);
        WriteValue(data, scene.Ambient);
        WriteValue(data, scene.GridHeight);
        WriteValue(data, scene.GridAlpha);
        WriteValue(data, static_cast<int32_t>(scene.CameraControlled ? 1 : 0));
        WriteValue(data, scene.CameraMoveSpeed);
        WriteValue(data, scene.CameraLookSensitivity);
        WriteValue(data, scene.AutoAdvanceSeconds);
        WriteValue(data, static_cast<int32_t>(scene.PhysicsEnabled ? 1 : 0));
        WriteValue(data, static_cast<int32_t>(scene.GravityEnabled ? 1 : 0));
        WriteVec3(data, scene.Gravity);
        WriteValue(data, static_cast<int32_t>(scene.Is2D ? 1 : 0));
        WriteValue(data, scene.OrthoHeight);
        WriteValue(data, static_cast<int32_t>(scene.CameraPhysics ? 1 : 0));
        WriteValue(data, scene.CameraGravity);
        WriteValue(data, scene.CameraJumpSpeed);
        WriteValue(data, scene.CameraHeight);
        WriteValue(data, scene.CameraRadius);
        WriteString(data, scene.CustomShaderSpv);
        WriteString(data, scene.CustomShaderSource);
        WriteValue(data, static_cast<uint32_t>(scene.Cutscenes.size()));
        for (const Cutscene& cutscene : scene.Cutscenes) WriteCutscene(data, cutscene);
        WriteString(data, scene.OpenCutscene);
        WriteValue(data, static_cast<int32_t>(scene.PlayOpenCutscene ? 1 : 0));
        WriteString(data, scene.OpenVideo.Path);
        WriteValue(data, static_cast<int32_t>(scene.OpenVideo.Fit));
        WriteValue(data, static_cast<int32_t>(scene.OpenVideo.Loop ? 1 : 0));
        WriteValue(data, static_cast<int32_t>(scene.OpenVideo.Visible ? 1 : 0));
        WriteValue(data, static_cast<uint32_t>(scene.Animations.size()));
        for (const AnimationClip& clip : scene.Animations) WriteAnimation(data, clip);
        WriteValue(data, static_cast<uint32_t>(scene.Entities.size()));

        for (const Entity& entity : scene.Entities) {
            WriteString(data, entity.Name);
            WriteVec3(data, entity.Position);
            WriteVec3(data, entity.RotationDegrees);
            WriteVec3(data, entity.Scale);
            WriteVec4(data, entity.Color);
            WriteValue(data, static_cast<int32_t>(entity.AutoRotate ? 1 : 0));
            WriteValue(data, entity.TargetScene);
            WriteValue(data, entity.TriggerRadius);
            WriteString(data, entity.ModelAsset);
            WriteString(data, entity.TextureAsset);
            WriteValue(data, static_cast<int32_t>(entity.Portal));
            WriteValue(data, entity.SequenceDelay);
            WriteString(data, entity.Cutscene);
            WriteValue(data, static_cast<int32_t>(entity.Once ? 1 : 0));
            WriteString(data, entity.AnimationClip);
            WriteString(data, entity.AnimationTargetName);
            WriteValue(data, static_cast<int32_t>(entity.AnimationTrigger));
            WriteValue(data, entity.AnimationSequenceDelay);
            WriteValue(data, static_cast<int32_t>(entity.AnimationWait));
            WriteValue(data, entity.AnimationTriggerRadius);
            WriteValue(data, static_cast<int32_t>(entity.AnimationOnce ? 1 : 0));
            WriteValue(data, entity.SkeletalTime);
            WriteValue(data, static_cast<int32_t>(entity.SkeletalPlaying ? 1 : 0));
            WriteValue(data, entity.SkeletalSpeed);
            WriteValue(data, static_cast<int32_t>(entity.Physics ? 1 : 0));
            WriteValue(data, static_cast<int32_t>(entity.UseGravity ? 1 : 0));
            WriteValue(data, static_cast<int32_t>(entity.Collision ? 1 : 0));
            WriteVec3(data, entity.ColliderSize);
            WriteValue(data, entity.Layer);
            WriteString(data, entity.FrameDirectory);
            WriteValue(data, entity.FrameCount);
            WriteValue(data, entity.FrameFps);
            WriteValue(data, entity.ImageWidth);
            WriteValue(data, entity.ImageHeight);
            WriteString(data, entity.SpineAsset);
            WriteString(data, entity.SpineAnimation);
            WriteValue(data, entity.SpineTime);
            WriteValue(data, entity.SpineSpeed);
            WriteValue(data, static_cast<int32_t>(entity.SpinePlaying ? 1 : 0));
            WriteString(data, entity.SpineAtlas);
            WriteString(data, entity.SpineSkeleton);
            WriteValue(data, static_cast<int32_t>(entity.Terrain.Enabled ? 1 : 0));
            WriteValue(data, entity.Terrain.Resolution);
            WriteValue(data, entity.Terrain.Width);
            WriteValue(data, entity.Terrain.Depth);
            WriteValue(data, entity.Terrain.HeightScale);
            WriteValue(data, static_cast<uint32_t>(entity.Terrain.Heights.size()));
            for (float height : entity.Terrain.Heights) WriteValue(data, height);
        }
    }

    if (!FileSystem::WriteBinary(path, data.data(), data.size())) {
        HX_LOG_ERROR("场景保存失败：%s", path.c_str());
        return false;
    }
    HX_LOG_INFO("场景已保存：%s（%u 个场景）", path.c_str(), static_cast<unsigned>(Scenes.size()));
    return true;
}

std::string SceneManager::DefaultScenePath() const {
#if HX_PLATFORM_ANDROID
    // Runtime APK projects live in assets (relative), while the Android
    // editor opens a real project directory with an absolute root.
    if (!m_projectRoot.empty()) return FileSystem::Join(m_projectRoot, "Config/Scenes.hxscene");
    return "Config/Scenes.hxscene";
#else
    if (!m_projectRoot.empty()) return FileSystem::Join(m_projectRoot, "Config/Scenes.hxscene");
    return FileSystem::Join(FileSystem::ExecutableDir(), "Config/Scenes.hxscene");
#endif
}

int SceneManager::Update(float deltaSeconds, const Vec3& cameraPosition) {
    if (Scenes.empty()) return -1;
    m_activeTime += deltaSeconds;
    if (m_triggerCooldown > 0.0f) m_triggerCooldown = std::max(0.0f, m_triggerCooldown - deltaSeconds);

    Scene& scene = Current();
    if (scene.AutoAdvanceSeconds > 0.0f && m_activeTime >= scene.AutoAdvanceSeconds) {
        NextScene();
        return ActiveIndex;
    }

    if (m_triggerCooldown <= 0.0f) {
        const int target = CheckTriggers(cameraPosition);
        if (target >= 0 && target != ActiveIndex) {
            SwitchTo(target);
            return ActiveIndex;
        }
    }
    return -1;
}

int SceneManager::CheckTriggers(const Vec3& cameraPosition) const {
    if (Scenes.empty()) return -1;
    const Scene& scene = Current();
    for (const Entity& entity : scene.Entities) {
        if (entity.TargetScene < 0 || entity.TargetScene >= static_cast<int>(Scenes.size())) continue;
        if (entity.TargetScene == ActiveIndex) continue;
        if (!entity.Cutscene.empty()) continue; // Runtime plays the cutscene and switches at the end.
        if (entity.Portal == PortalMode::Click) continue;
        if (entity.Portal == PortalMode::Sequence && m_activeTime < entity.SequenceDelay) continue;
        const float scale = std::max({entity.Scale.x, entity.Scale.y, entity.Scale.z});
        const float radius = std::max(0.2f, entity.TriggerRadius * scale);
        if (entity.Portal == PortalMode::Sequence || Length(cameraPosition - entity.Position) <= radius) {
            return entity.TargetScene;
        }
    }
    return -1;
}

void SceneManager::ResetRuntimeState() {
    m_activeTime = 0.0f;
    m_triggerCooldown = 0.0f;
}

void SceneManager::OnSwitched() {
    m_activeTime = 0.0f;
    m_triggerCooldown = 0.75f;
}

} // namespace hx
