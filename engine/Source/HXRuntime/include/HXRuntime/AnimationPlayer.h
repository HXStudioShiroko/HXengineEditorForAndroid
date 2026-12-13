#pragma once

#include "HXRender/Scene.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace hx {

// Plays editor-authored property animations. A trigger can target another
// entity (the "mount point"), and Wait queues the next clip while Interrupt
// replaces the current one immediately.
class AnimationPlayer {
public:
    bool Trigger(Scene& scene, int triggerEntityIndex, bool wait);
    void Update(Scene& scene, float deltaSeconds);
    void StopAll();
    void StopEntity(int entityIndex);
    bool IsPlaying(int entityIndex) const;

private:
    struct Instance {
        std::string Clip;
        float Time = 0.0f;
    };
    void Start(Scene& scene, int entityIndex, const std::string& clipName);

    std::unordered_map<int, Instance> m_active;
    std::unordered_map<int, std::vector<std::string>> m_queue;
};

} // namespace hx
