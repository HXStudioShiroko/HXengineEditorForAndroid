#include "HXRuntime/AnimationPlayer.h"

#include "HXCore/Log.h"

#include <algorithm>

namespace hx {
namespace {

Vec3 SampleTrack(const AnimationTrack& track, float time, const Vec3& fallback) {
    if (track.Keys.empty()) return fallback;
    if (time <= track.Keys.front().Time) return track.Keys.front().Value;
    if (time >= track.Keys.back().Time) return track.Keys.back().Value;
    for (size_t i = 1; i < track.Keys.size(); ++i) {
        if (time > track.Keys[i].Time) continue;
        const AnimationKey& a = track.Keys[i - 1];
        const AnimationKey& b = track.Keys[i];
        const float span = std::max(1e-5f, b.Time - a.Time);
        const float t = Clamp((time - a.Time) / span, 0.0f, 1.0f);
        return a.Value + (b.Value - a.Value) * t;
    }
    return track.Keys.back().Value;
}

Vec3& Channel(Vec3& position, Vec3& rotation, Vec3& scale, AnimationTarget target) {
    switch (target) {
        case AnimationTarget::Rotation: return rotation;
        case AnimationTarget::Scale: return scale;
        default: return position;
    }
}

} // namespace

bool AnimationPlayer::Trigger(Scene& scene, int triggerEntityIndex, bool wait) {
    if (triggerEntityIndex < 0 || triggerEntityIndex >= static_cast<int>(scene.Entities.size())) return false;
    const Entity& trigger = scene.Entities[triggerEntityIndex];
    if (trigger.AnimationClip.empty()) return false;
    const AnimationClip* clip = scene.FindAnimation(trigger.AnimationClip);
    if (!clip) return false;

    int targetIndex = triggerEntityIndex;
    if (!trigger.AnimationTargetName.empty()) {
        for (int i = 0; i < static_cast<int>(scene.Entities.size()); ++i) {
            if (scene.Entities[i].Name == trigger.AnimationTargetName) {
                targetIndex = i;
                break;
            }
        }
    }
    if (targetIndex < 0 || targetIndex >= static_cast<int>(scene.Entities.size())) return false;

    const bool active = m_active.find(targetIndex) != m_active.end();
    if (active) {
        if (wait) {
            m_queue[targetIndex].push_back(trigger.AnimationClip);
        } else {
            Start(scene, targetIndex, trigger.AnimationClip);
        }
    } else {
        Start(scene, targetIndex, trigger.AnimationClip);
    }
    return true;
}

void AnimationPlayer::Start(Scene& scene, int entityIndex, const std::string& clipName) {
    if (!scene.FindAnimation(clipName)) return;
    m_active[entityIndex] = Instance{clipName, 0.0f};
    if (entityIndex >= 0 && entityIndex < static_cast<int>(scene.Entities.size())) {
        Entity& entity = scene.Entities[entityIndex];
        if (entity.ModelAsset.size() > 7 && entity.ModelAsset.substr(entity.ModelAsset.size() - 7) == ".hxskel") {
            entity.SkeletalTime = 0.0f;
            entity.SkeletalPlaying = true;
        }
    }
}

void AnimationPlayer::Update(Scene& scene, float deltaSeconds) {
    std::vector<int> finished;
    for (auto& entry : m_active) {
        const int entityIndex = entry.first;
        if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.Entities.size())) {
            finished.push_back(entityIndex);
            continue;
        }
        Entity& entity = scene.Entities[entityIndex];
        const AnimationClip* clip = scene.FindAnimation(entry.second.Clip);
        if (!clip) {
            finished.push_back(entityIndex);
            continue;
        }
        entry.second.Time += std::max(0.0f, deltaSeconds);
        const float duration = std::max(0.01f, clip->Duration);
        bool ended = false;
        if (entry.second.Time >= duration) {
            if (clip->Loop) {
                entry.second.Time = std::fmod(entry.second.Time, duration);
            } else {
                entry.second.Time = duration;
                ended = true;
            }
        }
        for (const AnimationTrack& track : clip->Tracks) {
            Vec3& target = Channel(entity.Position, entity.RotationDegrees, entity.Scale, track.Target);
            target = SampleTrack(track, entry.second.Time, target);
        }
        if (ended) finished.push_back(entityIndex);
    }

    for (int entityIndex : finished) {
        auto queue = m_queue.find(entityIndex);
        if (queue != m_queue.end() && !queue->second.empty()) {
            const std::string next = queue->second.front();
            queue->second.erase(queue->second.begin());
            Start(scene, entityIndex, next);
        } else {
            m_active.erase(entityIndex);
            m_queue.erase(entityIndex);
        }
    }
}

void AnimationPlayer::StopAll() {
    m_active.clear();
    m_queue.clear();
}

void AnimationPlayer::StopEntity(int entityIndex) {
    m_active.erase(entityIndex);
    m_queue.erase(entityIndex);
}

bool AnimationPlayer::IsPlaying(int entityIndex) const {
    return m_active.find(entityIndex) != m_active.end();
}

} // namespace hx
