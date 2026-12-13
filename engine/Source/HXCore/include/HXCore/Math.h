#pragma once
// Minimal, dependency-free math library for HXEngine.
// Matrices are column-major (same memory layout as GLSL / Vulkan).

#include <cmath>
#include <cstdint>

namespace hx {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;

inline float Radians(float degrees) { return degrees * kDegToRad; }
inline float Degrees(float radians) { return radians * kRadToDeg; }
inline float Clamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

struct Vec2 {
    float x = 0.0f, y = 0.0f;
    Vec2() = default;
    Vec2(float x_, float y_) : x(x_), y(y_) {}
};

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    Vec3() = default;
    Vec3(float v) : x(v), y(v), z(v) {}
    Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}

    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator*(const Vec3& o) const { return {x * o.x, y * o.y, z * o.z}; }
    Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
    bool operator==(const Vec3& o) const { return x == o.x && y == o.y && z == o.z; }
};

inline Vec3 operator*(float s, const Vec3& v) { return v * s; }
inline float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float Length(const Vec3& v) { return std::sqrt(Dot(v, v)); }
inline Vec3 Normalize(const Vec3& v) {
    const float len = Length(v);
    return len > 1e-8f ? v / len : Vec3{0.0f, 0.0f, 0.0f};
}

struct Vec4 {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
    Vec4() = default;
    Vec4(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
    Vec4(const Vec3& v, float w_) : x(v.x), y(v.y), z(v.z), w(w_) {}
    Vec3 xyz() const { return {x, y, z}; }
    Vec4 operator+(const Vec4& o) const { return {x + o.x, y + o.y, z + o.z, w + o.w}; }
    Vec4 operator*(float s) const { return {x * s, y * s, z * s, w * s}; }
};

struct Mat4 {
    // m[column * 4 + row]
    float m[16] = {};

    Mat4() = default;

    static Mat4 Identity() {
        Mat4 r;
        r.m[0] = 1.0f;
        r.m[5] = 1.0f;
        r.m[10] = 1.0f;
        r.m[15] = 1.0f;
        return r;
    }

    static Mat4 Translation(const Vec3& t) {
        Mat4 r = Identity();
        r.m[12] = t.x;
        r.m[13] = t.y;
        r.m[14] = t.z;
        return r;
    }

    static Mat4 Scale(const Vec3& s) {
        Mat4 r;
        r.m[0] = s.x;
        r.m[5] = s.y;
        r.m[10] = s.z;
        r.m[15] = 1.0f;
        return r;
    }

    static Mat4 RotationX(float radians) {
        Mat4 r = Identity();
        const float c = std::cos(radians), s = std::sin(radians);
        r.m[5] = c;  r.m[6] = s;
        r.m[9] = -s; r.m[10] = c;
        return r;
    }

    static Mat4 RotationY(float radians) {
        Mat4 r = Identity();
        const float c = std::cos(radians), s = std::sin(radians);
        r.m[0] = c;  r.m[2] = -s;
        r.m[8] = s;  r.m[10] = c;
        return r;
    }

    static Mat4 RotationZ(float radians) {
        Mat4 r = Identity();
        const float c = std::cos(radians), s = std::sin(radians);
        r.m[0] = c; r.m[1] = s;
        r.m[4] = -s; r.m[5] = c;
        return r;
    }

    static Mat4 FromTRS(const Vec3& translation, const Vec3& eulerDegrees, const Vec3& scale) {
        const Mat4 t = Translation(translation);
        const Mat4 rz = RotationZ(Radians(eulerDegrees.z));
        const Mat4 ry = RotationY(Radians(eulerDegrees.y));
        const Mat4 rx = RotationX(Radians(eulerDegrees.x));
        const Mat4 s = Scale(scale);
        return t * rz * ry * rx * s;
    }

    // Right-handed perspective, depth range [0, 1] (Vulkan). Y is flipped for
    // Vulkan's top-left framebuffer origin.
    static Mat4 Perspective(float fovYDegrees, float aspect, float nearZ, float farZ) {
        Mat4 r;
        const float f = 1.0f / std::tan(Radians(fovYDegrees) * 0.5f);
        r.m[0] = f / aspect;
        r.m[5] = -f;
        r.m[10] = farZ / (nearZ - farZ);
        r.m[11] = -1.0f;
        r.m[14] = (farZ * nearZ) / (nearZ - farZ);
        return r;
    }

    // Screen/canvas orthographic projection (Y flipped like Perspective so the
    // world +Y direction is up in the Vulkan top-left framebuffer).
    static Mat4 Ortho(float left, float right, float bottom, float top, float nearZ, float farZ) {
        Mat4 r;
        r.m[0] = 2.0f / (right - left);
        r.m[5] = -2.0f / (top - bottom);
        r.m[10] = 1.0f / (nearZ - farZ);
        r.m[12] = -(right + left) / (right - left);
        r.m[13] = (top + bottom) / (top - bottom);
        r.m[14] = nearZ / (nearZ - farZ);
        r.m[15] = 1.0f;
        return r;
    }

    static Mat4 LookAt(const Vec3& eye, const Vec3& center, const Vec3& up) {
        const Vec3 f = Normalize(center - eye);
        const Vec3 s = Normalize(Cross(f, up));
        const Vec3 u = Cross(s, f);
        Mat4 r = Identity();
        r.m[0] = s.x;  r.m[4] = s.y;  r.m[8] = s.z;
        r.m[1] = u.x;  r.m[5] = u.y;  r.m[9] = u.z;
        r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z;
        r.m[12] = -Dot(s, eye);
        r.m[13] = -Dot(u, eye);
        r.m[14] = Dot(f, eye);
        return r;
    }

    Mat4 operator*(const Mat4& b) const {
        Mat4 r;
        for (int c = 0; c < 4; ++c) {
            for (int row = 0; row < 4; ++row) {
                float sum = 0.0f;
                for (int k = 0; k < 4; ++k)
                    sum += m[k * 4 + row] * b.m[c * 4 + k];
                r.m[c * 4 + row] = sum;
            }
        }
        return r;
    }

    Vec4 operator*(const Vec4& v) const {
        return {
            m[0] * v.x + m[4] * v.y + m[8] * v.z + m[12] * v.w,
            m[1] * v.x + m[5] * v.y + m[9] * v.z + m[13] * v.w,
            m[2] * v.x + m[6] * v.y + m[10] * v.z + m[14] * v.w,
            m[3] * v.x + m[7] * v.y + m[11] * v.z + m[15] * v.w};
    }

    Vec3 TransformPoint(const Vec3& p) const { return (*this * Vec4(p, 1.0f)).xyz(); }
    Vec3 TransformDirection(const Vec3& d) const { return (*this * Vec4(d, 0.0f)).xyz(); }
};

} // namespace hx
