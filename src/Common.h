// SUNDOWN RIDGE - common utilities: logging, math, random, noise.
#pragma once
#ifdef __EMSCRIPTEN__
#include "web/win_shim.h"
#else
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <vector>
#include <string>
#include <algorithm>
#include <functional>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int32_t i32; typedef int64_t i64;

// ---------------------------------------------------------------- logging
void LogInit(const char* path);
void LogWrite(const char* fmt, ...);
#define LOG(...) LogWrite(__VA_ARGS__)
[[noreturn]] void Fatal(const char* fmt, ...);
// browser build: copies a just-written save/settings file into localStorage (no-op natively)
#ifdef __EMSCRIPTEN__
extern "C" void sr_persist(const char* path);
inline void PersistFile(const char* path) { sr_persist(path); }
#else
inline void PersistFile(const char*) {}
#endif
#define HRCHECK(x) do { HRESULT _hr = (x); if (FAILED(_hr)) Fatal("%s failed: 0x%08lX\n(%s:%d)", #x, (unsigned long)_hr, __FILE__, __LINE__); } while (0)

template <class T> inline void SafeRelease(T*& p) { if (p) { p->Release(); p = nullptr; } }

// ---------------------------------------------------------------- math
constexpr float PI = 3.14159265358979f;
constexpr float TAU = 6.28318530717959f;
inline float Clamp(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
inline float Saturate(float v) { return Clamp(v, 0.f, 1.f); }
inline float Lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float SmoothStep(float a, float b, float x) { float t = Saturate((x - a) / (b - a)); return t * t * (3 - 2 * t); }
inline float Sign(float v) { return v < 0 ? -1.f : 1.f; }
inline float WrapAngle(float a) { while (a > PI) a -= TAU; while (a < -PI) a += TAU; return a; }
inline float Approach(float cur, float target, float rate, float dt) { return Lerp(target, cur, expf(-rate * dt)); }

struct Vec2 {
    float x = 0, y = 0;
    Vec2() {}
    Vec2(float x_, float y_) : x(x_), y(y_) {}
    Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
    Vec2 operator/(float s) const { return {x / s, y / s}; }
    Vec2& operator+=(Vec2 o) { x += o.x; y += o.y; return *this; }
    Vec2& operator-=(Vec2 o) { x -= o.x; y -= o.y; return *this; }
    Vec2& operator*=(float s) { x *= s; y *= s; return *this; }
};
inline float Dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
inline float Length(Vec2 a) { return sqrtf(Dot(a, a)); }
inline Vec2 Normalize(Vec2 a) { float l = Length(a); return l > 1e-6f ? a / l : Vec2(0, 0); }
inline Vec2 Lerp(Vec2 a, Vec2 b, float t) { return a + (b - a) * t; }

struct Vec3 {
    float x = 0, y = 0, z = 0;
    Vec3() {}
    Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    explicit Vec3(float s) : x(s), y(s), z(s) {}
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(const Vec3& o) const { return {x * o.x, y * o.y, z * o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
    float& operator[](int i) { return (&x)[i]; }
    float operator[](int i) const { return (&x)[i]; }
};
inline Vec3 operator*(float s, const Vec3& v) { return v * s; }
inline float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 Cross(const Vec3& a, const Vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float Length(const Vec3& a) { return sqrtf(Dot(a, a)); }
inline float LengthSq(const Vec3& a) { return Dot(a, a); }
inline Vec3 Normalize(const Vec3& a) { float l = Length(a); return l > 1e-6f ? a / l : Vec3(0, 0, 0); }
inline Vec3 Lerp(const Vec3& a, const Vec3& b, float t) { return a + (b - a) * t; }
inline float Distance(const Vec3& a, const Vec3& b) { return Length(a - b); }
inline float DistanceXZ(const Vec3& a, const Vec3& b) { float dx = a.x - b.x, dz = a.z - b.z; return sqrtf(dx * dx + dz * dz); }
inline Vec3 Approach(const Vec3& cur, const Vec3& target, float rate, float dt) { return Lerp(target, cur, expf(-rate * dt)); }

struct Vec4 {
    float x = 0, y = 0, z = 0, w = 0;
    Vec4() {}
    Vec4(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
    Vec4(const Vec3& v, float w_) : x(v.x), y(v.y), z(v.z), w(w_) {}
    Vec3 xyz() const { return {x, y, z}; }
    Vec4 operator*(float s) const { return {x * s, y * s, z * s, w * s}; }
    Vec4 operator+(const Vec4& o) const { return {x + o.x, y + o.y, z + o.z, w + o.w}; }
};
inline Vec4 Lerp(const Vec4& a, const Vec4& b, float t) { return {Lerp(a.x, b.x, t), Lerp(a.y, b.y, t), Lerp(a.z, b.z, t), Lerp(a.w, b.w, t)}; }

// Row-major 4x4 matrix used with row vectors (v * M), like classic D3DX.
// Uploaded to HLSL as-is and multiplied with mul(v, M) using row_major.
struct Mat4 {
    float m[4][4];
    static Mat4 Identity() { Mat4 r{}; r.m[0][0] = r.m[1][1] = r.m[2][2] = r.m[3][3] = 1; return r; }
    Mat4 operator*(const Mat4& b) const {
        Mat4 r{};
        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 4; j++)
                r.m[i][j] = m[i][0] * b.m[0][j] + m[i][1] * b.m[1][j] + m[i][2] * b.m[2][j] + m[i][3] * b.m[3][j];
        return r;
    }
    Vec3 TransformPoint(const Vec3& v) const {
        return {v.x * m[0][0] + v.y * m[1][0] + v.z * m[2][0] + m[3][0],
                v.x * m[0][1] + v.y * m[1][1] + v.z * m[2][1] + m[3][1],
                v.x * m[0][2] + v.y * m[1][2] + v.z * m[2][2] + m[3][2]};
    }
    Vec4 Transform(const Vec4& v) const {
        return {v.x * m[0][0] + v.y * m[1][0] + v.z * m[2][0] + v.w * m[3][0],
                v.x * m[0][1] + v.y * m[1][1] + v.z * m[2][1] + v.w * m[3][1],
                v.x * m[0][2] + v.y * m[1][2] + v.z * m[2][2] + v.w * m[3][2],
                v.x * m[0][3] + v.y * m[1][3] + v.z * m[2][3] + v.w * m[3][3]};
    }
    Vec3 TransformDir(const Vec3& v) const {
        return {v.x * m[0][0] + v.y * m[1][0] + v.z * m[2][0],
                v.x * m[0][1] + v.y * m[1][1] + v.z * m[2][1],
                v.x * m[0][2] + v.y * m[1][2] + v.z * m[2][2]};
    }
    static Mat4 Translation(const Vec3& t) { Mat4 r = Identity(); r.m[3][0] = t.x; r.m[3][1] = t.y; r.m[3][2] = t.z; return r; }
    static Mat4 Scale(const Vec3& s) { Mat4 r = Identity(); r.m[0][0] = s.x; r.m[1][1] = s.y; r.m[2][2] = s.z; return r; }
    static Mat4 RotationY(float a) { Mat4 r = Identity(); float c = cosf(a), s = sinf(a); r.m[0][0] = c; r.m[0][2] = -s; r.m[2][0] = s; r.m[2][2] = c; return r; }
    static Mat4 RotationX(float a) { Mat4 r = Identity(); float c = cosf(a), s = sinf(a); r.m[1][1] = c; r.m[1][2] = s; r.m[2][1] = -s; r.m[2][2] = c; return r; }
    static Mat4 RotationZ(float a) { Mat4 r = Identity(); float c = cosf(a), s = sinf(a); r.m[0][0] = c; r.m[0][1] = s; r.m[1][0] = -s; r.m[1][1] = c; return r; }
    // Basis from orthonormal axes (rows = right, up, forward) plus position.
    static Mat4 FromBasis(const Vec3& right, const Vec3& up, const Vec3& fwd, const Vec3& pos) {
        Mat4 r = Identity();
        r.m[0][0] = right.x; r.m[0][1] = right.y; r.m[0][2] = right.z;
        r.m[1][0] = up.x; r.m[1][1] = up.y; r.m[1][2] = up.z;
        r.m[2][0] = fwd.x; r.m[2][1] = fwd.y; r.m[2][2] = fwd.z;
        r.m[3][0] = pos.x; r.m[3][1] = pos.y; r.m[3][2] = pos.z;
        return r;
    }
    // Left-handed look-at (D3D convention: +Z forward).
    static Mat4 LookAt(const Vec3& eye, const Vec3& at, const Vec3& up) {
        Vec3 z = Normalize(at - eye);
        Vec3 x = Normalize(Cross(up, z));
        if (LengthSq(x) < 1e-8f) x = Normalize(Cross(Vec3(0, 0, 1), z));
        Vec3 y = Cross(z, x);
        Mat4 r = Identity();
        r.m[0][0] = x.x; r.m[1][0] = x.y; r.m[2][0] = x.z;
        r.m[0][1] = y.x; r.m[1][1] = y.y; r.m[2][1] = y.z;
        r.m[0][2] = z.x; r.m[1][2] = z.y; r.m[2][2] = z.z;
        r.m[3][0] = -Dot(x, eye); r.m[3][1] = -Dot(y, eye); r.m[3][2] = -Dot(z, eye);
        return r;
    }
    // Reversed-Z infinite-ish perspective is nice, but keep standard [0,1] depth for clarity.
    static Mat4 Perspective(float fovY, float aspect, float zn, float zf) {
        float ys = 1.0f / tanf(fovY * 0.5f), xs = ys / aspect;
        Mat4 r{};
        r.m[0][0] = xs; r.m[1][1] = ys;
        r.m[2][2] = zf / (zf - zn); r.m[2][3] = 1;
        r.m[3][2] = -zn * zf / (zf - zn);
        return r;
    }
    static Mat4 Ortho(float w, float h, float zn, float zf) {
        Mat4 r = Identity();
        r.m[0][0] = 2 / w; r.m[1][1] = 2 / h; r.m[2][2] = 1 / (zf - zn); r.m[3][2] = -zn / (zf - zn);
        return r;
    }
    Mat4 Transposed() const { Mat4 r; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) r.m[i][j] = m[j][i]; return r; }
    Mat4 Inverse() const;
};

inline Mat4 Mat4::Inverse() const {
    const float* a = &m[0][0];
    float inv[16];
    inv[0] = a[5] * a[10] * a[15] - a[5] * a[11] * a[14] - a[9] * a[6] * a[15] + a[9] * a[7] * a[14] + a[13] * a[6] * a[11] - a[13] * a[7] * a[10];
    inv[4] = -a[4] * a[10] * a[15] + a[4] * a[11] * a[14] + a[8] * a[6] * a[15] - a[8] * a[7] * a[14] - a[12] * a[6] * a[11] + a[12] * a[7] * a[10];
    inv[8] = a[4] * a[9] * a[15] - a[4] * a[11] * a[13] - a[8] * a[5] * a[15] + a[8] * a[7] * a[13] + a[12] * a[5] * a[11] - a[12] * a[7] * a[9];
    inv[12] = -a[4] * a[9] * a[14] + a[4] * a[10] * a[13] + a[8] * a[5] * a[14] - a[8] * a[6] * a[13] - a[12] * a[5] * a[10] + a[12] * a[6] * a[9];
    inv[1] = -a[1] * a[10] * a[15] + a[1] * a[11] * a[14] + a[9] * a[2] * a[15] - a[9] * a[3] * a[14] - a[13] * a[2] * a[11] + a[13] * a[3] * a[10];
    inv[5] = a[0] * a[10] * a[15] - a[0] * a[11] * a[14] - a[8] * a[2] * a[15] + a[8] * a[3] * a[14] + a[12] * a[2] * a[11] - a[12] * a[3] * a[10];
    inv[9] = -a[0] * a[9] * a[15] + a[0] * a[11] * a[13] + a[8] * a[1] * a[15] - a[8] * a[3] * a[13] - a[12] * a[1] * a[11] + a[12] * a[3] * a[9];
    inv[13] = a[0] * a[9] * a[14] - a[0] * a[10] * a[13] - a[8] * a[1] * a[14] + a[8] * a[2] * a[13] + a[12] * a[1] * a[10] - a[12] * a[2] * a[9];
    inv[2] = a[1] * a[6] * a[15] - a[1] * a[7] * a[14] - a[5] * a[2] * a[15] + a[5] * a[3] * a[14] + a[13] * a[2] * a[7] - a[13] * a[3] * a[6];
    inv[6] = -a[0] * a[6] * a[15] + a[0] * a[7] * a[14] + a[4] * a[2] * a[15] - a[4] * a[3] * a[14] - a[12] * a[2] * a[7] + a[12] * a[3] * a[6];
    inv[10] = a[0] * a[5] * a[15] - a[0] * a[7] * a[13] - a[4] * a[1] * a[15] + a[4] * a[3] * a[13] + a[12] * a[1] * a[7] - a[12] * a[3] * a[5];
    inv[14] = -a[0] * a[5] * a[14] + a[0] * a[6] * a[13] + a[4] * a[1] * a[14] - a[4] * a[2] * a[13] - a[12] * a[1] * a[6] + a[12] * a[2] * a[5];
    inv[3] = -a[1] * a[6] * a[11] + a[1] * a[7] * a[10] + a[5] * a[2] * a[11] - a[5] * a[3] * a[10] - a[9] * a[2] * a[7] + a[9] * a[3] * a[6];
    inv[7] = a[0] * a[6] * a[11] - a[0] * a[7] * a[10] - a[4] * a[2] * a[11] + a[4] * a[3] * a[10] + a[8] * a[2] * a[7] - a[8] * a[3] * a[6];
    inv[11] = -a[0] * a[5] * a[11] + a[0] * a[7] * a[9] + a[4] * a[1] * a[11] - a[4] * a[3] * a[9] - a[8] * a[1] * a[7] + a[8] * a[3] * a[5];
    inv[15] = a[0] * a[5] * a[10] - a[0] * a[6] * a[9] - a[4] * a[1] * a[10] + a[4] * a[2] * a[9] + a[8] * a[1] * a[6] - a[8] * a[2] * a[5];
    float det = a[0] * inv[0] + a[1] * inv[4] + a[2] * inv[8] + a[3] * inv[12];
    Mat4 r;
    float id = fabsf(det) > 1e-12f ? 1.0f / det : 0.0f;
    for (int i = 0; i < 16; i++) (&r.m[0][0])[i] = inv[i] * id;
    return r;
}

// Builds a world matrix that orients +Z along `fwd` with the given up hint.
inline Mat4 OrientTo(const Vec3& pos, const Vec3& fwd, const Vec3& upHint, const Vec3& scale = Vec3(1)) {
    Vec3 f = Normalize(fwd);
    if (LengthSq(f) < 1e-8f) f = Vec3(0, 0, 1);
    Vec3 r = Normalize(Cross(upHint, f));
    if (LengthSq(r) < 1e-8f) r = Normalize(Cross(Vec3(1, 0, 0), f));
    Vec3 u = Cross(f, r);
    return Mat4::FromBasis(r * scale.x, u * scale.y, f * scale.z, pos);
}

// Yaw (around Y), then pitch (around local X), then roll (around local Z).
inline Mat4 YawPitchRoll(float yaw, float pitch, float roll) {
    return Mat4::RotationZ(roll) * Mat4::RotationX(pitch) * Mat4::RotationY(yaw);
}
inline Vec3 YawToDir(float yaw) { return {sinf(yaw), 0, cosf(yaw)}; }
inline Vec3 YawPitchToDir(float yaw, float pitch) { return {sinf(yaw) * cosf(pitch), -sinf(pitch), cosf(yaw) * cosf(pitch)}; }

// ---------------------------------------------------------------- random
struct Rng {
    u64 s;
    explicit Rng(u64 seed = 0x9E3779B97F4A7C15ull) : s(seed ? seed : 1) {}
    u32 Next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return (u32)(s >> 11); }
    float F() { return (Next() & 0xFFFFFF) / 16777216.0f; }                 // [0,1)
    float Range(float a, float b) { return a + (b - a) * F(); }
    int Int(int a, int b) { return a + (int)(Next() % (u32)(b - a + 1)); } // inclusive
    bool Chance(float p) { return F() < p; }
    Vec3 InSphere() { for (;;) { Vec3 v(Range(-1, 1), Range(-1, 1), Range(-1, 1)); if (LengthSq(v) <= 1) return v; } }
    Vec3 OnSphere() { return Normalize(InSphere() + Vec3(1e-4f, 0, 0)); }
};
extern Rng g_rng;

// ---------------------------------------------------------------- noise
float Hash2(int x, int y, u32 seed);
float ValueNoise2(float x, float y, u32 seed);
float Fbm2(float x, float y, int octaves, u32 seed, float lacunarity = 2.0f, float gain = 0.5f);
float Ridged2(float x, float y, int octaves, u32 seed);

// ---------------------------------------------------------------- color
inline Vec3 Hex(u32 rgb) { return {((rgb >> 16) & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, (rgb & 255) / 255.f}; }
inline Vec3 SrgbToLinear(Vec3 c) { return {powf(c.x, 2.2f), powf(c.y, 2.2f), powf(c.z, 2.2f)}; }

std::string Format(const char* fmt, ...);
