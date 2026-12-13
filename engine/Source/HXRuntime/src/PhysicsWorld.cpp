#include "HXRuntime/PhysicsWorld.h"

#include <algorithm>
#include <cmath>

namespace hx {
namespace {

Vec3 HalfExtents(const Entity& entity) {
    return Vec3{std::abs(entity.ColliderSize.x * entity.Scale.x) * 0.5f,
                std::abs(entity.ColliderSize.y * entity.Scale.y) * 0.5f,
                std::abs(entity.ColliderSize.z * entity.Scale.z) * 0.5f};
}

bool Overlap(const Entity& a, const Entity& b, Vec3& penetration, int& axis, float& direction) {
    const Vec3 ha = HalfExtents(a);
    const Vec3 hb = HalfExtents(b);
    const Vec3 delta = b.Position - a.Position;
    const Vec3 overlap{ha.x + hb.x - std::abs(delta.x), ha.y + hb.y - std::abs(delta.y),
                       ha.z + hb.z - std::abs(delta.z)};
    if (overlap.x <= 0.0f || overlap.y <= 0.0f || overlap.z <= 0.0f) return false;
    axis = overlap.x < overlap.y ? (overlap.x < overlap.z ? 0 : 2) : (overlap.y < overlap.z ? 1 : 2);
    penetration = overlap;
    const float d = axis == 0 ? delta.x : (axis == 1 ? delta.y : delta.z);
    direction = d >= 0.0f ? -1.0f : 1.0f;
    return true;
}

} // namespace

void PhysicsWorld::Reset(Scene& scene) {
    for (Entity& entity : scene.Entities) entity.Velocity = {};
}

void PhysicsWorld::Update(Scene& scene, float deltaSeconds) {
    if (!scene.PhysicsEnabled) return;
    const float dt = std::clamp(deltaSeconds, 0.0f, 0.05f);
    if (dt <= 0.0f) return;

    for (int i = 0; i < static_cast<int>(scene.Entities.size()); ++i) {
        Entity& entity = scene.Entities[i];
        if (!entity.Physics) continue;
        if (entity.UseGravity && scene.GravityEnabled) entity.Velocity += scene.Gravity * dt;
        entity.Position += entity.Velocity * dt;

        const Vec3 half = HalfExtents(entity);
        if (entity.Position.y - half.y < 0.0f) {
            entity.Position.y = half.y;
            if (entity.Velocity.y < 0.0f) entity.Velocity.y = 0.0f;
        }

        for (int j = 0; j < static_cast<int>(scene.Entities.size()); ++j) {
            if (i == j) continue;
            const Entity& other = scene.Entities[j];
            if (other.Physics || !other.Collision) continue;
            Vec3 penetration;
            int axis = 1;
            float direction = 1.0f;
            if (!Overlap(entity, other, penetration, axis, direction)) continue;
            const float push = (axis == 0 ? penetration.x : (axis == 1 ? penetration.y : penetration.z)) * direction;
            if (axis == 0) {
                entity.Position.x += push;
                if (entity.Velocity.x * direction < 0.0f) entity.Velocity.x = 0.0f;
            } else if (axis == 1) {
                entity.Position.y += push;
                if (entity.Velocity.y * direction < 0.0f) entity.Velocity.y = 0.0f;
            } else {
                entity.Position.z += push;
                if (entity.Velocity.z * direction < 0.0f) entity.Velocity.z = 0.0f;
            }
        }
    }
}

} // namespace hx
