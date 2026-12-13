#pragma once

#include "HXRender/Camera.h"

#include <cstdint>
#include <string>
#include <vector>

namespace hx {

enum class PortalMode { Enter = 0, Click = 1, Sequence = 2 };
enum class VideoFit { Fill = 0, Stretch = 1, Contain = 2 };
enum class AnimationWaitMode { Wait = 0, Interrupt = 1 };
enum class AnimationTarget { Position = 0, Rotation = 1, Scale = 2 };

struct AnimationKey {
    float Time = 0.0f;
    Vec3 Value{0.0f, 0.0f, 0.0f};
};

struct AnimationTrack {
    AnimationTarget Target = AnimationTarget::Position;
    std::vector<AnimationKey> Keys;
};

struct AnimationClip {
    std::string Name = "动画";
    float Duration = 2.0f;
    bool Loop = false;
    std::vector<AnimationTrack> Tracks;
};

struct CutsceneKeyframe {
    float Time = 0.0f;
    Vec3 Eye{0.0f, 1.7f, 6.0f};
    Vec3 Target{0.0f, 1.7f, 0.0f};
    float FovYDegrees = 60.0f;
};

struct Cutscene {
    std::string Name = "过场";
    float Duration = 3.0f;
    std::vector<CutsceneKeyframe> Keys;
    std::string Video;
    VideoFit Fit = VideoFit::Fill;
    bool Fade = true;
};

struct VideoSettings {
    std::string Path;
    VideoFit Fit = VideoFit::Fill;
    bool Loop = false;
    bool Visible = false;
};

// Editor/runtime heightmap terrain. Heights are normalized (-1..1) and are
// multiplied by HeightScale when the render mesh is built.
struct TerrainData {
    bool Enabled = false;
    int Resolution = 64;          // number of cells per side
    float Width = 40.0f;
    float Depth = 40.0f;
    float HeightScale = 4.0f;
    std::vector<float> Heights;   // (Resolution + 1) ^ 2
    uint64_t Revision = 1;
};

struct Entity {
    std::string Name = "方块";
    Vec3 Position{0.0f, 0.0f, 0.0f};
    Vec3 RotationDegrees{0.0f, 0.0f, 0.0f};
    Vec3 Scale{1.0f, 1.0f, 1.0f};
    Vec4 Color{0.8f, 0.8f, 0.85f, 1.0f};
    bool AutoRotate = false;
    TerrainData Terrain;
    // 2D canvas draw order: lower layers are behind higher layers.
    int Layer = 0;

    // Imported assets, relative to the project root. Empty ModelAsset means the
    // built-in cube; an image can be rendered as a textured quad.
    std::string ModelAsset;
    std::string TextureAsset;
    // GIF / frame-sequence playback. FrameDirectory is project-relative and
    // FrameCount 0 means a static image.
    std::string FrameDirectory;
    int FrameCount = 0;
    float FrameFps = 12.0f;
    float FrameTime = 0.0f;
    float ImageWidth = 1.0f;
    float ImageHeight = 1.0f;
    // True Spine 4.2 playback (folder containing .atlas + .skel/.json).
    std::string SpineAsset;
    std::string SpineAtlas;
    std::string SpineSkeleton;
    std::string SpineAnimation;
    float SpineTime = 0.0f;
    float SpineSpeed = 1.0f;
    bool SpinePlaying = true;
    float SkeletalTime = 0.0f;
    bool SkeletalPlaying = true;
    float SkeletalSpeed = 1.0f;

    // Simple AABB physics. Physics=true makes the entity dynamic; Physics=false
    // with Collision=true acts as a static collider.
    bool Physics = false;
    bool UseGravity = true;
    bool Collision = true;
    Vec3 ColliderSize{1.0f, 1.0f, 1.0f};
    Vec3 Velocity{0.0f, 0.0f, 0.0f};

    // Scene transition. TargetScene < 0 means this is a normal object.
    int TargetScene = -1;
    float TriggerRadius = 1.2f;
    PortalMode Portal = PortalMode::Enter;
    float SequenceDelay = 2.0f;
    std::string Cutscene;
    bool Once = true;

    // Triggered property animation (mount point = AnimationTarget entity name,
    // empty means this entity).
    std::string AnimationClip;
    std::string AnimationTargetName;
    PortalMode AnimationTrigger = PortalMode::Click;
    float AnimationSequenceDelay = 0.0f;
    AnimationWaitMode AnimationWait = AnimationWaitMode::Wait;
    float AnimationTriggerRadius = 1.5f;
    bool AnimationOnce = false;

    bool IsTrigger() const { return TargetScene >= 0; }
    Mat4 ModelMatrix() const { return Mat4::FromTRS(Position, RotationDegrees, Scale); }
};

class Scene {
public:
    std::string Name = "场景";
    // 2D scenes use an orthographic front camera and layered image quads;
    // 3D scenes keep the existing perspective/OBJ/skeletal path.
    bool Is2D = false;
    float OrthoHeight = 10.0f;
    std::vector<Entity> Entities;
    Camera ViewCamera;
    Vec3 LightDirection{-0.45f, -1.0f, -0.35f};
    float Ambient = 0.22f;
    float GridHeight = -1.0f;
    float GridAlpha = 0.55f;

    bool CameraControlled = false;
    float CameraMoveSpeed = 4.0f;
    float CameraLookSensitivity = 0.12f;
    float AutoAdvanceSeconds = 0.0f;
    // Spectator = free fly (existing behavior). Physics = gravity, ground
    // collision, static collider blocking and jump.
    bool CameraPhysics = false;
    float CameraGravity = -9.81f;
    float CameraJumpSpeed = 5.5f;
    float CameraHeight = 1.7f;
    float CameraRadius = 0.35f;
    // Scene-level custom fragment shader, precompiled to SPIR-V by the editor.
    std::string CustomShaderSpv;
    std::string CustomShaderSource;
    uint64_t CustomShaderRevision = 1;

    // Scene-level gravity; per-entity UseGravity can opt out.
    bool PhysicsEnabled = true;
    bool GravityEnabled = true;
    Vec3 Gravity{0.0f, -9.81f, 0.0f};

    // Cutscenes and scene-open playback.
    std::vector<Cutscene> Cutscenes;
    std::string OpenCutscene;
    bool PlayOpenCutscene = false;
    VideoSettings OpenVideo;

    // Triggered property animations authored in the editor.
    std::vector<AnimationClip> Animations;

    void CreateDefault();
    void CreateCameraOnly(const std::string& name, bool controlled);
    void Set2DMode(bool enabled);
    void Update(float deltaSeconds);

    int AddCube(const std::string& name);
    int AddCube(const std::string& name, const Vec3& position);
    int AddEntity(const std::string& name, const std::string& modelAsset, const std::string& textureAsset);
    void Remove(int index);

    const Cutscene* FindCutscene(const std::string& name) const;
    Cutscene* FindCutscene(const std::string& name);
    const AnimationClip* FindAnimation(const std::string& name) const;
    AnimationClip* FindAnimation(const std::string& name);
};

} // namespace hx
