#include "HXRender/Scene.h"

#include <algorithm>
#include <cmath>

namespace hx {

void Scene::CreateDefault() {
    Name = "场景";
    Is2D = false;
    OrthoHeight = 10.0f;
    Entities.clear();
    Cutscenes.clear();
    Animations.clear();
    OpenCutscene.clear();
    PlayOpenCutscene = false;
    OpenVideo = {};

    Entity cube;
    cube.Name = "方块";
    cube.Position = {0.0f, 0.35f, 0.0f};
    cube.Scale = {1.3f, 1.3f, 1.3f};
    cube.Color = {0.95f, 0.55f, 0.20f, 1.0f};
    cube.AutoRotate = true;
    Entities.push_back(cube);

    Entity blue;
    blue.Name = "蓝色方块";
    blue.Position = {-2.7f, -0.25f, 1.3f};
    blue.Scale = {0.8f, 0.8f, 0.8f};
    blue.Color = {0.25f, 0.55f, 0.95f, 1.0f};
    Entities.push_back(blue);

    Entity green;
    green.Name = "绿色方块";
    green.Position = {2.5f, 0.05f, -1.4f};
    green.Scale = {0.65f, 0.65f, 0.65f};
    green.Color = {0.35f, 0.85f, 0.55f, 1.0f};
    green.AutoRotate = true;
    Entities.push_back(green);

    ViewCamera.Reset();
    ViewCamera.Target = {0.0f, 0.2f, 0.0f};
    CameraControlled = false;
    AutoAdvanceSeconds = 0.0f;
    PhysicsEnabled = true;
    GravityEnabled = true;
    Gravity = {0.0f, -9.81f, 0.0f};
}

void Scene::CreateCameraOnly(const std::string& name, bool controlled) {
    Entities.clear();
    Cutscenes.clear();
    Animations.clear();
    OpenCutscene.clear();
    PlayOpenCutscene = false;
    OpenVideo = {};
    Name = name;
    Is2D = false;
    OrthoHeight = 10.0f;
    ViewCamera.Reset();
    ViewCamera.SetFree({0.0f, 1.7f, 6.0f}, {0.0f, 1.7f, 0.0f});
    LightDirection = {-0.45f, -1.0f, -0.35f};
    Ambient = 0.22f;
    GridHeight = -1.0f;
    GridAlpha = 0.0f;
    CameraControlled = controlled;
    CameraMoveSpeed = 4.0f;
    CameraLookSensitivity = 0.12f;
    AutoAdvanceSeconds = 0.0f;
    PhysicsEnabled = true;
    GravityEnabled = true;
    Gravity = {0.0f, -9.81f, 0.0f};
}

void Scene::Set2DMode(bool enabled) {
    Is2D = enabled;
    ViewCamera.Orthographic = enabled;
    if (enabled) {
        ViewCamera.SetFree({0.0f, 0.0f, 10.0f}, {0.0f, 0.0f, 0.0f});
        ViewCamera.OrthoHeight = std::max(0.5f, OrthoHeight);
        CameraControlled = false;
        GridAlpha = 0.0f;
    }
}

void Scene::Update(float deltaSeconds) {
    ViewCamera.Orthographic = Is2D;
    for (Entity& entity : Entities) {
        if (entity.SkeletalPlaying) entity.SkeletalTime += deltaSeconds * entity.SkeletalSpeed;
        if (entity.FrameCount > 0) {
            const float duration = static_cast<float>(entity.FrameCount) / std::max(1.0f, entity.FrameFps);
            entity.FrameTime = std::fmod(entity.FrameTime + deltaSeconds, duration);
        }
        if (!entity.SpineAsset.empty() && entity.SpinePlaying) {
            entity.SpineTime += deltaSeconds * entity.SpineSpeed;
        }
        if (entity.AutoRotate) {
            entity.RotationDegrees.y += 32.0f * deltaSeconds;
            if (entity.RotationDegrees.y > 360.0f) entity.RotationDegrees.y -= 360.0f;
        }
    }
}

int Scene::AddCube(const std::string& name) { return AddCube(name, {0.0f, 0.6f, 0.0f}); }

int Scene::AddCube(const std::string& name, const Vec3& position) {
    Entity entity;
    entity.Name = name.empty() ? "方块" : name;
    entity.Position = position;
    entity.Scale = {0.75f, 0.75f, 0.75f};
    entity.Color = {0.85f, 0.35f, 0.55f, 1.0f};
    Entities.push_back(entity);
    return static_cast<int>(Entities.size()) - 1;
}

int Scene::AddEntity(const std::string& name, const std::string& modelAsset, const std::string& textureAsset) {
    Entity entity;
    entity.Name = name.empty() ? "资源对象" : name;
    entity.ModelAsset = modelAsset;
    entity.TextureAsset = textureAsset;
    entity.Position = {0.0f, 0.5f, 0.0f};
    entity.Scale = {1.0f, 1.0f, 1.0f};
    entity.Color = {1.0f, 1.0f, 1.0f, 1.0f};
    Entities.push_back(entity);
    return static_cast<int>(Entities.size()) - 1;
}

const Cutscene* Scene::FindCutscene(const std::string& name) const {
    for (const Cutscene& cutscene : Cutscenes) {
        if (cutscene.Name == name) return &cutscene;
    }
    return nullptr;
}

Cutscene* Scene::FindCutscene(const std::string& name) {
    for (Cutscene& cutscene : Cutscenes) {
        if (cutscene.Name == name) return &cutscene;
    }
    return nullptr;
}

const AnimationClip* Scene::FindAnimation(const std::string& name) const {
    for (const AnimationClip& clip : Animations) {
        if (clip.Name == name) return &clip;
    }
    return nullptr;
}

AnimationClip* Scene::FindAnimation(const std::string& name) {
    for (AnimationClip& clip : Animations) {
        if (clip.Name == name) return &clip;
    }
    return nullptr;
}

void Scene::Remove(int index) {
    if (index < 0 || index >= static_cast<int>(Entities.size())) return;
    Entities.erase(Entities.begin() + index);
}

} // namespace hx
