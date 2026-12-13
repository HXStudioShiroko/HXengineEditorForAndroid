#pragma once

#include "HXRender/Scene.h"

namespace hx {

// Lightweight AABB physics for gameplay prototypes. Dynamic entities fall with
// scene gravity and collide with the ground and static collider entities.
class PhysicsWorld {
public:
    void Update(Scene& scene, float deltaSeconds);
    void Reset(Scene& scene);
};

} // namespace hx
