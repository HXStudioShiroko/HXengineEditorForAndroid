#include "HXRender/Camera.h"

#include <algorithm>

namespace hx {

Vec3 Camera::Position() const {
    if (Free) return FreeEye;
    const float yaw = Radians(YawDegrees);
    const float pitch = Radians(PitchDegrees);
    const Vec3 direction{std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw)};
    return Target + direction * Distance;
}

Vec3 Camera::LookTarget() const { return Free ? FreeTarget : Target; }

Vec3 Camera::Forward() const { return Normalize(LookTarget() - Position()); }

Mat4 Camera::View() const { return Mat4::LookAt(Position(), LookTarget(), Vec3{0.0f, 1.0f, 0.0f}); }

Mat4 Camera::Projection() const {
    if (Orthographic) {
        const float halfHeight = std::max(0.1f, OrthoHeight) * 0.5f;
        const float halfWidth = halfHeight * std::max(0.01f, Aspect);
        return Mat4::Ortho(-halfWidth, halfWidth, -halfHeight, halfHeight, NearZ, FarZ);
    }
    return Mat4::Perspective(FovYDegrees, Aspect, NearZ, FarZ);
}

Mat4 Camera::ViewProjection() const { return Projection() * View(); }

void Camera::Orbit(float deltaX, float deltaY) {
    YawDegrees += deltaX * 0.28f;
    PitchDegrees = Clamp(PitchDegrees + deltaY * 0.28f, -89.0f, 89.0f);
    if (YawDegrees > 360.0f) YawDegrees -= 360.0f;
    if (YawDegrees < -360.0f) YawDegrees += 360.0f;
}

void Camera::Pan(float deltaX, float deltaY) {
    const Vec3 forward = Normalize(Target - Position());
    const Vec3 right = Normalize(Cross(forward, Vec3{0.0f, 1.0f, 0.0f}));
    const Vec3 up = Cross(right, forward);
    const float scale = Distance * 0.0016f;
    Target += right * (-deltaX * scale) + up * (deltaY * scale);
}

void Camera::Zoom(float amount) {
    Distance = Clamp(Distance * (1.0f - amount * 0.12f), 1.0f, 120.0f);
}

void Camera::Reset() {
    Free = false;
    Target = {0.0f, 0.2f, 0.0f};
    Distance = 7.0f;
    YawDegrees = 35.0f;
    PitchDegrees = 22.0f;
}

void Camera::SetFree(const Vec3& eye, const Vec3& target) {
    Free = true;
    FreeEye = eye;
    FreeTarget = target;
}

void Camera::FreeMove(const Vec3& delta) {
    if (!Free) SetFree(Position(), LookTarget());
    FreeEye += delta;
    FreeTarget += delta;
}

void Camera::FreeLook(float yawDeltaDegrees, float pitchDeltaDegrees) {
    if (!Free) SetFree(Position(), LookTarget());
    Vec3 direction = Normalize(FreeTarget - FreeEye);
    if (Length(direction) < 1e-6f) direction = {0.0f, 0.0f, -1.0f};

    float yaw = std::atan2(direction.x, direction.z);
    float pitch = std::asin(Clamp(direction.y, -1.0f, 1.0f));
    yaw += Radians(yawDeltaDegrees);
    pitch = Clamp(pitch + Radians(pitchDeltaDegrees), Radians(-89.0f), Radians(89.0f));

    const Vec3 forward{std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw)};
    FreeTarget = FreeEye + forward * 10.0f;
}

} // namespace hx
