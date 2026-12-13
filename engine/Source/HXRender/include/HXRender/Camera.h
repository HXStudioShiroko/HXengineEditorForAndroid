#pragma once

#include "HXCore/Math.h"

namespace hx {

class Camera {
public:
    // Orbit-mode fields.
    Vec3 Target{0.0f, 0.2f, 0.0f};
    float Distance = 7.0f;
    float YawDegrees = 35.0f;
    float PitchDegrees = 22.0f;

    // Free/fly camera fields. Runtime gameplay uses this mode.
    bool Free = false;
    Vec3 FreeEye{0.0f, 1.7f, 6.0f};
    Vec3 FreeTarget{0.0f, 1.7f, 0.0f};

    float FovYDegrees = 60.0f;
    float NearZ = 0.1f;
    float FarZ = 200.0f;
    float Aspect = 16.0f / 9.0f;

    // 2D scenes use a front-facing orthographic camera; OrthoHeight is the
    // visible world height (width = height * aspect).
    bool Orthographic = false;
    float OrthoHeight = 10.0f;

    Vec3 Position() const;
    Vec3 LookTarget() const;
    Vec3 Forward() const;
    Mat4 View() const;
    Mat4 Projection() const;
    Mat4 ViewProjection() const;

    void Orbit(float deltaX, float deltaY);
    void Pan(float deltaX, float deltaY);
    void Zoom(float amount);
    void Reset();

    void SetFree(const Vec3& eye, const Vec3& target);
    void FreeMove(const Vec3& delta);
    // Deltas are in degrees; positive yaw turns right in the current view.
    void FreeLook(float yawDeltaDegrees, float pitchDeltaDegrees);
};

} // namespace hx
