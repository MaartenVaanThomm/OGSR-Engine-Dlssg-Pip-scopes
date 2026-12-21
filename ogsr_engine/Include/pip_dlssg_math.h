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

// Attachment menu motion in camera space. Height is relative to the configured lift.
struct InspectPose
{
    float reach{}, turn{}, height{}, release{}, handHeight{};
};

struct InspectMotion
{
    InspectPose pose{}, start{};
    bool opening{};
    float phase{1.f};

    bool menuReady() const { return opening && phase >= .8f; }

    static float ease(float t, float begin, float end)
    {
        const float u = std::clamp((t - begin) / (end - begin), 0.f, 1.f);
        return u * u * (3.f - 2.f * u);
    }

    void advance(bool show, float dt, float speed)
    {
        if (show != opening)
        {
            start = pose; // Reverse from the displayed pose even on a rapid toggle.
            opening = show;
            phase = 0.f;
        }
        if (phase >= 1.f)
            return;

        // Default speed 4: 800 ms to toss, 750 ms to drop and settle.
        phase += dt * speed / (opening ? 3.2f : 3.f);
        if (phase >= 1.f)
        {
            phase = 1.f;
            pose = opening ? InspectPose{1.f, 1.f, 1.f, 1.f, 0.f} : InspectPose{};
            return;
        }

        const float t = phase;
        if (opening)
        {
            const float amount = 1.f - start.turn;
            // Reopening during compression must not stack successive dips.
            const float dip = std::clamp(-.32f - start.height, -.32f, 0.f) * amount * ease(t, 0.f, .22f);
            const float lift = ease(t, .22f, .73f);
            const float crest = 1.f + .21f * amount;
            pose.height = (start.height + dip) * (1.f - lift) + crest * lift - .21f * amount * ease(t, .73f, 1.f);
            pose.handHeight = (start.handHeight + dip) * (1.f - lift);
            pose.release = start.release + (1.f - start.release) * ease(t, .22f, .64f);
            pose.reach = start.reach + (1.f - start.reach) * ease(t, .20f, .82f);
            pose.turn = start.turn + amount * ease(t, .27f, .93f);
            return;
        }

        // Finish the rotation and bring the support hand back just before contact.
        pose.turn = start.turn * (1.f - ease(t, 0.f, .48f));
        pose.reach = start.reach * (1.f - ease(t, .04f, .50f));
        pose.release = start.release * (1.f - ease(t, .06f, .49f));
        if (t < .50f)
        {
            const float fall = 2.f * t;
            pose.height = start.height * (1.f - fall * fall);
            pose.handHeight = start.handHeight * (1.f - ease(t, 0.f, .50f));
            return;
        }

        // Match the fall's slope (-4) at contact, brake to zero, then rebound together.
        const float u = std::clamp((t - .50f) / .16f, 0.f, 1.f);
        const float compression = -.32f * u * (2.f - u);
        const float rebound = .37f * ease(t, .66f, .87f) - .05f * ease(t, .87f, 1.f);
        pose.height = start.height > 0.f ? start.height * (compression + rebound) : 0.f;
        pose.handHeight = pose.height;
    }
};

} // namespace pipdlssg
