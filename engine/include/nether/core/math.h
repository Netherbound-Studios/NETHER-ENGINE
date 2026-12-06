#pragma once

// Small value types for math. Grows as the engine needs it.

#include "nether/core/types.h"

#include <SDL3/SDL_stdinc.h>

namespace nether {

struct Vec2 {
    f32 x = 0.0f;
    f32 y = 0.0f;
};

constexpr Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
constexpr Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
constexpr Vec2 operator-(Vec2 v) { return {-v.x, -v.y}; }
constexpr Vec2 operator*(Vec2 v, f32 s) { return {v.x * s, v.y * s}; }
constexpr Vec2 operator*(f32 s, Vec2 v) { return {v.x * s, v.y * s}; }
constexpr Vec2 operator/(Vec2 v, f32 s) { return {v.x / s, v.y / s}; }
constexpr Vec2& operator+=(Vec2& a, Vec2 b) { a.x += b.x; a.y += b.y; return a; }
constexpr Vec2& operator-=(Vec2& a, Vec2 b) { a.x -= b.x; a.y -= b.y; return a; }

constexpr f32 dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
inline f32    length(Vec2 v) { return SDL_sqrtf(dot(v, v)); }

constexpr f32 clamp(f32 v, f32 lo, f32 hi) { return v < lo ? lo : (v > hi ? hi : v); }
constexpr f32 lerp(f32 a, f32 b, f32 t) { return a + (b - a) * t; }

constexpr f32 kPi = 3.14159265358979323846f;

// 4x4 matrix, column-major (m[col * 4 + row]), matching HLSL column_major.
// Transforms column vectors: p' = M * p.
struct Mat4 {
    f32 m[16] = {};

    static constexpr Mat4 identity() {
        Mat4 r;
        r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
        return r;
    }
};

constexpr Mat4 operator*(const Mat4& a, const Mat4& b) {
    Mat4 r;
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            f32 sum = 0.0f;
            for (int k = 0; k < 4; ++k) sum += a.m[k * 4 + row] * b.m[col * 4 + k];
            r.m[col * 4 + row] = sum;
        }
    }
    return r;
}

// Orthographic projection to SDL_GPU clip space (x,y in -1..1 with +y up, z in 0..1).
// For top-left-origin pixel coordinates use ortho(0, width, height, 0).
constexpr Mat4 ortho(f32 left, f32 right, f32 bottom, f32 top, f32 z_near = 0.0f, f32 z_far = 1.0f) {
    Mat4 r  = Mat4::identity();
    r.m[0]  = 2.0f / (right - left);
    r.m[5]  = 2.0f / (top - bottom);
    r.m[10] = 1.0f / (z_far - z_near);
    r.m[12] = -(right + left) / (right - left);
    r.m[13] = -(top + bottom) / (top - bottom);
    r.m[14] = -z_near / (z_far - z_near);
    return r;
}

constexpr Mat4 translate(Vec2 t) {
    Mat4 r  = Mat4::identity();
    r.m[12] = t.x;
    r.m[13] = t.y;
    return r;
}

constexpr Mat4 scale(Vec2 s) {
    Mat4 r = Mat4::identity();
    r.m[0] = s.x;
    r.m[5] = s.y;
    return r;
}

inline Mat4 rotate_z(f32 radians) {
    const f32 c = SDL_cosf(radians);
    const f32 s = SDL_sinf(radians);
    Mat4      r = Mat4::identity();
    r.m[0]      = c;
    r.m[1]      = s;
    r.m[4]      = -s;
    r.m[5]      = c;
    return r;
}

constexpr Vec2 transform_point(const Mat4& m, Vec2 p) {
    return {m.m[0] * p.x + m.m[4] * p.y + m.m[12], m.m[1] * p.x + m.m[5] * p.y + m.m[13]};
}

// Inverse of an affine 2D transform (rotation/scale/translation in x,y only).
constexpr Mat4 inverse_affine_2d(const Mat4& m) {
    const f32 a = m.m[0], b = m.m[4], c = m.m[1], d = m.m[5];
    const f32 tx = m.m[12], ty = m.m[13];
    const f32 det = a * d - b * c;
    Mat4      r   = Mat4::identity();
    r.m[0]        = d / det;
    r.m[4]        = -b / det;
    r.m[1]        = -c / det;
    r.m[5]        = a / det;
    r.m[12]       = -(r.m[0] * tx + r.m[4] * ty);
    r.m[13]       = -(r.m[1] * tx + r.m[5] * ty);
    return r;
}

}  // namespace nether
