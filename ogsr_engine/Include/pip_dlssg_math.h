#pragma once

// Pure, dependency-free helpers shared by the engine and the unit tests (tests/).
// Standard library only: no xrCore, no D3D, no Windows headers. Keep it that way,
// the test runner compiles this file without the engine.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace pipdlssg
{
// ---------------------------------------------------------------------------------------------
// DLSS-G pacing (dx11_dlssg_bridge.cpp)
// ---------------------------------------------------------------------------------------------

constexpr float kMinOutputFps = 30.f;
constexpr float kMaxOutputFps = 360.f;
constexpr float kFallbackAutoFps = 117.f; // used when the refresh rate could not be detected

// r_dlssg_fps = 0 (auto): ~97% of the display refresh rate, truncated to a whole fps.
inline float AutoOutputFps(unsigned refreshHz)
{
    return (refreshHz >= 30) ? static_cast<float>(static_cast<int>(refreshHz * 0.97f)) : kFallbackAutoFps;
}

// Output fps actually used by the pacer: r_dlssg_fps (or auto when <= 0), clamped to [30, 360].
inline float ResolveOutputFps(float consoleFps, unsigned refreshHz)
{
    const float fps = (consoleFps <= 0.f) ? AutoOutputFps(refreshHz) : consoleFps;
    return std::clamp(fps, kMinOutputFps, kMaxOutputFps);
}

// Period of one *rendered* frame in QPC ticks. In 2x mode the base rate is half the output rate,
// so the period is 2 / fps. Requires outputFps > 0 and qpcFreq > 0 (outputFps divides; a zero or
// negative qpcFreq would scale the result to zero or negative).
inline int64_t RenderedFramePeriodQpc(int64_t qpcFreq, float outputFps)
{
    return static_cast<int64_t>(static_cast<double>(qpcFreq) * 2.0 / static_cast<double>(outputFps));
}

// ---------------------------------------------------------------------------------------------
// PiP scope FOV (Weapon.cpp, PipScope_ScopeFov)
// ---------------------------------------------------------------------------------------------

constexpr float kPi = 3.1415926535897932384626433832795f;
constexpr float kHalfDegToRad = 0.5f * kPi / 180.f; // multiplies a full FOV in degrees -> half-angle in radians
constexpr float kMinScopeFovDeg = 2.f;

// FOV (deg) of a view magnified `zoom` times relative to `baseFovDeg`: the tangent of the half-angle is divided
// by the zoom, so this is a true optical zoom, not a linear FOV divide.
inline float FovFromOpticalZoom(float baseFovDeg, float zoom)
{
    return std::atan(std::tan(baseFovDeg * kHalfDegToRad) / zoom) / kHalfDegToRad;
}

inline float ClampScopeFov(float fovDeg, float baseFovDeg)
{
    // Same result as the engine's clampr (= std::clamp) for baseFovDeg >= 2. For baseFovDeg < 2 the
    // engine's clampr gets inverted bounds (min > max, undefined behaviour); this returns baseFovDeg
    // instead, keeping the scope FOV defined and continuous.
    return std::min(std::max(fovDeg, kMinScopeFovDeg), baseFovDeg);
}

// ---------------------------------------------------------------------------------------------
// Immersion motion (SImmersionSpring::Step)
// ---------------------------------------------------------------------------------------------

// Analytic 2nd-order damped spring step. outX/outV are the next position and velocity.
// This mirrors the engine implementation exactly; `dt <= 0` is a no-op.
inline void AnalyticDampedSpringStep(
    float x,
    float v,
    float target,
    float omega,
    float zeta,
    float dt,
    float& outX,
    float& outV)
{
    if (dt <= 0.f)
    {
        outX = x;
        outV = v;
        return;
    }

    const float x0 = x - target;
    const float v0 = v;

    if (zeta < 0.999f)
    {
        const float wd = omega * std::sqrt(1.f - zeta * zeta);
        const float e = std::exp(-zeta * omega * dt);
        const float c = std::cos(wd * dt);
        const float s = std::sin(wd * dt);
        const float A = x0;
        const float B = (v0 + zeta * omega * x0) / wd;
        outX = e * (A * c + B * s);
        outV = e * ((B * wd - A * zeta * omega) * c - (A * wd + B * zeta * omega) * s);
    }
    else if (zeta <= 1.001f)
    {
        const float e = std::exp(-omega * dt);
        const float A = x0;
        const float B = v0 + omega * x0;
        outX = e * (A + B * dt);
        outV = e * (v0 - omega * B * dt);
    }
    else
    {
        const float sq = std::sqrt(zeta * zeta - 1.f);
        const float r1 = -omega * (zeta - sq);
        const float r2 = -omega * (zeta + sq);
        const float c2 = (v0 - r1 * x0) / (r2 - r1);
        const float c1 = x0 - c2;
        const float e1 = std::exp(r1 * dt);
        const float e2 = std::exp(r2 * dt);
        outX = c1 * e1 + c2 * e2;
        outV = c1 * r1 * e1 + c2 * r2 * e2;
    }

    outX += target;
}

// ---------------------------------------------------------------------------------------------
// Scope axis (g_immersion_shot_axis): shots and the PiP image follow the visible weapon
// (Actor_Weapon.cpp g_fireParams, Actor.cpp PipScope_UpdateAxis)
// ---------------------------------------------------------------------------------------------

struct Vec3f
{
    float x, y, z;
};

inline float Dot(const Vec3f& a, const Vec3f& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

inline Vec3f Cross(const Vec3f& a, const Vec3f& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

// Turns v by the shortest-arc rotation that takes direction `from` onto direction `to` (Rodrigues).
// from/to need not be unit length. v is returned unchanged when from or to is zero, when they are
// parallel (nothing to turn), and when they are 90 degrees or more apart (the weapon sway is a few
// degrees; a larger arc means bad input, and an anti-parallel pair has no defined axis).
inline Vec3f RotateByArc(const Vec3f& v, const Vec3f& from, const Vec3f& to)
{
    const float lf = std::sqrt(Dot(from, from));
    const float lt = std::sqrt(Dot(to, to));
    if (!(lf > 1e-12f) || !(lt > 1e-12f))
        return v;
    const Vec3f a{from.x / lf, from.y / lf, from.z / lf};
    const Vec3f b{to.x / lt, to.y / lt, to.z / lt};
    const Vec3f c = Cross(a, b);
    const float s = std::sqrt(Dot(c, c)); // sin of the angle
    const float co = Dot(a, b); // cos of the angle
    if (s < 1e-7f || !(co > 0.f))
        return v;
    const Vec3f k{c.x / s, c.y / s, c.z / s};
    const Vec3f kxv = Cross(k, v);
    const float kv = Dot(k, v) * (1.f - co);
    return {v.x * co + kxv.x * s + k.x * kv, v.y * co + kxv.y * s + k.y * kv, v.z * co + kxv.z * s + k.z * kv};
}

// Half-angle tangent of the PiP render view: the scope FOV widened by the resolution scale, as in
// CRender::RenderPipScopePass (r2_R_calculate.cpp). Also exact in the 110-degree clamp branch, because
// there the pass recomputes the effective scale as scope_tan / tan(55 deg).
inline float PipHalfTan(float scopeFovDeg, float resScaleEff)
{
    return std::tan(scopeFovDeg * kHalfDegToRad) / std::max(resScaleEff, 1e-3f);
}

struct ScopeAxisUv
{
    float pipU, pipV; // the direction in the PiP image, UV offset from its centre
    float screenU, screenV; // the same direction on screen (main view), UV offset from the centre
};

// UV offsets of a direction given in camera axes (x right, y up, z forward). p11/p22 are the main
// projection's _11/_22; tanHalfMain and tanHalfPip are the half-FOV tangents of the main and PiP views
// (both views share the aspect ratio, so one ratio scales both axes). UV v grows downwards.
// Returns false (all zero) when the direction does not point forward.
inline bool ScopeAxisOffsets(const Vec3f& dirCam, float p11, float p22, float tanHalfMain, float tanHalfPip, ScopeAxisUv& out)
{
    out = {0.f, 0.f, 0.f, 0.f};
    if (!(dirCam.z > 0.1f) || !(tanHalfPip > 1e-6f))
        return false;
    const float tx = dirCam.x / dirCam.z;
    const float ty = dirCam.y / dirCam.z;
    out.screenU = 0.5f * p11 * tx;
    out.screenV = -0.5f * p22 * ty;
    const float k = tanHalfMain / tanHalfPip;
    out.pipU = out.screenU * k;
    out.pipV = out.screenV * k;
    return true;
}

// ---------------------------------------------------------------------------------------------
// pip_scopes.ltx (Weapon.cpp)
// ---------------------------------------------------------------------------------------------

constexpr float kLensScaleMin = 1.f, kLensScaleMax = 2.5f;
constexpr float kBodyMin = 0.f, kBodyMax = 1.f;
constexpr float kZOffsetMin = -0.15f, kZOffsetMax = 0.20f;

// ASCII-only by design: the old code used the locale-dependent tolower(), but section and key
// names in .ltx files are ASCII, so only 'A'..'Z' are folded and bytes >= 0x80 pass through
// untouched (no locale surprises for non-English text).
template <class Str>
Str ToLowerAscii(const char* s)
{
    Str r(s ? s : "");
    for (auto& ch : r)
        ch = (ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch - 'A' + 'a') : ch;
    return r;
}

// Strips spaces/tabs on the left and spaces/tabs/CR/LF on the right.
template <class Str>
Str TrimLtx(const Str& s)
{
    std::size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t'))
        ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n'))
        --e;
    return s.substr(b, e - b);
}
} // namespace pipdlssg
