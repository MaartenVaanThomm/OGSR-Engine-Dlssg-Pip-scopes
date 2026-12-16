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
// Exit-pupil "tube" (SkeletonX.cpp pec_update_view, shaders 3dss_reticle_pso.ps / 3dss_reticle_susat.ps)
// ---------------------------------------------------------------------------------------------
//
// Lens units: 1 = radius of the eyepiece glass, q = position on the glass. Looking into a scope is like
// looking into a tube: the image fills a field circle of radius `field` centred at `shift`; outside it the
// eye sees the dark inside of the scope. The image moves with the shift, the reticle is painted on the glass
// and stays, so an eye that leaves the axis sees the picture slide off centre behind the reticle and the dark
// appear on the side it left. The shift follows the eye offset from the lens axis (towards the eye's side, as
// the far end of a tube does); the field circle shrinks when the eye distance leaves its value at full aim
// (tunnel). Only this geometry drives it: the weapon motion moves the glass. "At full aim" is geometry too: the
// eye against the glass with the weapon exactly in its aim pose (s3ds_pip_rest, CHudItem::UpdateHudAdditional).

struct TubeParams
{
    float dx{}, dy{}; // image / field-circle shift [lens radii]
    float field{1.f}; // field-circle radius [lens radii]
};

// Field radius from the eye distance: 1 at the distance of full aim, 1 / (1 + 8 * relief * |dist/rest - 1|)
// otherwise (relief 1: 7% closer -> 0.64). 1 when the distances are not usable.
inline float TubeFieldRadius(float restDist, float dist, float relief)
{
    if (!(restDist > 1e-5f) || !(dist > 1e-5f))
        return 1.f;
    const float dev = std::fabs(dist / restDist - 1.f);
    return 1.f / (1.f + 8.f * (std::max)(relief, 0.f) * dev);
}

// 0 = image, 1 = dark; smootherstep from the field edge outwards over `edge` (the same curve as the shader).
inline float TubeDarkness(const TubeParams& p, float qx, float qy, float edge)
{
    const float x = qx - p.dx, y = qy - p.dy;
    float t = (std::sqrt(x * x + y * y) - p.field) / (std::max)(edge, 1e-3f);
    t = (std::min)((std::max)(t, 0.f), 1.f);
    return t * t * t * (t * (t * 6.f - 15.f) + 10.f);
}

// Dark part of the glass (0..1), sampled on an n x n grid over the unit disk.
inline float TubeCoverage(const TubeParams& p, float edge, int n)
{
    n = (std::max)(n, 2);
    float acc = 0.f;
    int cnt = 0;
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i)
        {
            const float qx = -1.f + (2.f * float(i) + 1.f) / float(n);
            const float qy = -1.f + (2.f * float(j) + 1.f) / float(n);
            if (qx * qx + qy * qy > 1.f)
                continue;
            acc += TubeDarkness(p, qx, qy, edge);
            ++cnt;
        }
    return cnt ? acc / float(cnt) : 0.f;
}

// Shift at which the field circle has fully left the glass (whole glass dark).
inline float TubeShiftFullDark(float field, float edge)
{
    return 1.f + (std::max)(field, 0.f) + (std::max)(edge, 0.f);
}

// Closing tunnel (r_3dss_pip_pupil_tunnel 1): field radius from the eye distance that reaches 0. The eye nearer
// than at full aim (dist < rest, e.g. the kick pushing the eyepiece to the eye) closes it at a deviation of
// closeNear (share of the rest distance), the eye farther (e.g. the weapon forward on the arms during the aim-in)
// at closeFar; in between (1 - dev * relief / close)^2. relief 0 = no tunnel. 1 when the distances are not usable.
inline float TubeFieldRadiusClosing(float restDist, float dist, float relief, float closeNear, float closeFar)
{
    if (!(restDist > 1e-5f) || !(dist > 1e-5f))
        return 1.f;
    const float r = dist / restDist - 1.f;
    const float close = (std::max)((r < 0.f) ? closeNear : closeFar, 1e-3f);
    const float t = (std::min)(std::fabs(r) * (std::max)(relief, 0.f) / close, 1.f);
    return (1.f - t) * (1.f - t);
}

// Field radius handed to the shader and TubeDarkness with a closing tunnel: the soft edge closes with the field,
// so field 1 keeps the whole glass lit and field 0 is a fully dark glass (no lit dot of the edge width left).
inline float TubeFieldWithEdge(float field, float edge)
{
    const float f = (std::min)((std::max)(field, 0.f), 1.f);
    const float e = (std::max)(edge, 0.f);
    return f * (1.f + e) - e;
}

// ---------------------------------------------------------------------------------------------
// Shot kick and aim-in (ImmersionMotion.cpp, HudItem.cpp)
// ---------------------------------------------------------------------------------------------

// Initial velocity that makes a spring x'' = -2 zeta w x' - w^2 x starting at rest peak at `peak`.
// zeta < 1: x(t) = v0/wd * exp(-zeta w t) * sin(wd t), wd = w sqrt(1 - zeta^2), first maximum at
// t = atan(wd / (zeta w)) / wd with value v0/w * exp(-zeta w t) (sin there = wd/w).
// zeta >= 1 is treated as critical: x(t) = v0 t exp(-w t), maximum v0 / (w e) at t = 1/w.
inline float SpringImpulseForPeak(float peak, float omega, float zeta)
{
    if (!(omega > 0.f))
        return 0.f;
    if (zeta >= 0.999f)
        return peak * omega * 2.718281828f;
    const float z = (std::max)(zeta, 0.01f);
    const float wd = omega * std::sqrt(1.f - z * z);
    const float tp = std::atan2(wd, z * omega) / wd;
    return peak * omega * std::exp(z * omega * tp);
}

// Deterministic value in -1..1 from two integers (per-shot / per-aim variation that replays identically).
inline float HashUnit(uint32_t a, uint32_t b)
{
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return static_cast<float>(h & 0xFFFFFFu) / static_cast<float>(0xFFFFFFu) * 2.f - 1.f;
}

constexpr float kDegToRad = 0.017453292519943295f;

// How much the actor was moving just before an action, 0..1: speed (m/s) and camera turn speed (rad/s), each
// full at 2.5.
inline float MotionLevel(float move_x, float move_z, float turn_yaw, float turn_pitch)
{
    const float mv = std::sqrt(move_x * move_x + move_z * move_z) / 2.5f;
    const float tv = std::sqrt(turn_yaw * turn_yaw + turn_pitch * turn_pitch) / 2.5f;
    return (std::min)((std::max)((std::max)(mv, tv), 0.f), 1.f);
}

// Aim-in "approach error": where the weapon arrives relative to its aim pose when aiming starts, from the
// motion just before (move: actor velocity in camera axes [m/s], x right, z forward; turn: camera turn speed
// [rad/s], yaw right +, pitch as the camera reports it), the stance, the turn direction of the sway
// (lead: +1 the front leads, -1 it lags) and a per-aim random part rnd[0..4] in -1..1. Units: m and rad in
// the hands frame (x right, y up, z forward), the signs of ImmersionMotion's own sway targets. The weapon
// arrives low (it comes up from the hip, so the image enters the eyepiece from the top), a little far, and
// to the side the motion carried it; a still actor gets a small error, a moving or turning one a larger
// one. omega: the settle spring [rad/s], slower after motion (~0.4 s still, ~1 s moving).
struct AimApproach
{
    float x, y, z, yaw, pitch, level, omega;
};
inline AimApproach AimApproachError(float move_x, float move_z, float turn_yaw, float turn_pitch, bool crouch, float lead, const float rnd[5])
{
    auto c1 = [](float v) { return (std::min)((std::max)(v, -1.f), 1.f); };
    const float level = MotionLevel(move_x, move_z, turn_yaw, turn_pitch);
    const float st = crouch ? 0.75f : 1.f;
    const float mx = c1(move_x / 2.5f), ty = c1(turn_yaw / 2.5f), tp = c1(turn_pitch / 2.5f);
    AimApproach a{};
    a.level = level;
    a.y = -(0.005f + 0.006f * level) * (1.f + 0.25f * rnd[0]) * st;
    a.x = (-(0.006f * mx + 0.005f * ty) + (0.0015f + 0.004f * level) * rnd[1]) * st;
    a.z = (0.003f + 0.005f * level) * (1.f + 0.3f * rnd[2]) * st;
    a.yaw = (lead * 0.6f * ty + 0.3f * level * rnd[3]) * kDegToRad * st;
    a.pitch = (lead * 0.4f * tp + 0.25f * level * rnd[4]) * kDegToRad * st;
    a.omega = 10.f + (5.f - 10.f) * level;
    return a;
}

// Per-shot kick peaks for amp 1 (ImmersionMotion.cpp OnShotKick): muzzle up and sideways about the shoulder,
// roll about the bore, push towards the eye, eyepiece down, small sideways shift. Every shot differs through
// rnd[0..5] in -1..1; the spread grows with the motion level (0..1) and is smaller crouched, the whole kick a
// little stronger on the move and weaker crouched. Units: rad and m.
struct ShotKick
{
    float pitch, yaw, roll, z, y, x;
};
inline ShotKick ShotKickPeaks(float amp, float level, bool crouch, const float rnd[6])
{
    const float lv = (std::min)((std::max)(level, 0.f), 1.f);
    const float spread = (1.f + 0.6f * lv) * (crouch ? 0.7f : 1.f);
    const float a = amp * (1.f + 0.2f * lv) * (crouch ? 0.85f : 1.f);
    ShotKick k{};
    k.pitch = 1.5f * kDegToRad * a * (1.f + 0.3f * rnd[0] * spread);
    k.yaw = 0.6f * kDegToRad * a * rnd[1] * spread;
    k.roll = 2.0f * kDegToRad * a * rnd[2] * spread;
    k.z = 0.020f * a * (1.f + 0.3f * rnd[3]);
    k.y = 0.004f * a * (1.f + 0.3f * rnd[4]);
    k.x = 0.002f * a * rnd[5] * spread;
    return k;
}

// Strength of the visual kick from the weapon's camera recoil per shot (cam_dispersion, degrees):
// sqrt(deg / 0.5), kept within 0.6..1.6, so light rifles still kick a little and heavy ones not wildly.
inline float PipKickRecoilScale(float camDispersionDeg)
{
    const float s = std::sqrt((std::max)(camDispersionDeg, 0.f) / 0.5f);
    return (std::min)((std::max)(s, 0.6f), 1.6f);
}

// Aim-in mount (any sight): as the weapon leaves the hip it also goes forward on the arms, then comes back in one
// smooth move until the stock beds at the shoulder and the eyepiece is at the eye -- no hold, no back-and-forth.
// Offset over time = push * AimMountDecay(t / time), shown as the weapon comes up (x the aim factor), so it rises
// with the move from the hip. Per aim, from the instant kinetics of the actor and the actor-weapon pair:
//  - move: actor velocity in camera axes [m/s] (x right, z forward); walking/running pushes further and takes longer,
//  - turn: camera turn speed [rad/s] (yaw right +); the weapon comes from the side of the turn (x, the sign of
//    AimApproachError) and takes a little longer,
//  - crouch: less and shorter,
//  - aimAtClick: how far the weapon already is in its aim pose (0 = at the hip, 1 = at the eye); with the stock
//    still at the shoulder (a quick re-aim) there is almost no push,
//  - weight: hook for a per-weapon term (1 = the same for every weapon; heavier would push as far but take longer),
//  - rnd[0..2] in -1..1: per-aim variation (push, time, side).
// Units: m (hands frame, +z away from the eye, +x right), s.
struct AimMount
{
    float push, side, time;
};
constexpr float kMountPush = 0.045f; // [m] still, standing, from the hip
constexpr float kMountTime = 0.5f;   // [s] from the click until the stock is bedded
inline AimMount AimMountProfile(float move_x, float move_z, float turn_yaw, float turn_pitch, bool crouch, float aimAtClick, float weight, const float rnd[3])
{
    auto c01 = [](float v) { return (std::min)((std::max)(v, 0.f), 1.f); };
    const float mv = c01(std::sqrt(move_x * move_x + move_z * move_z) / 2.5f);
    const float tv = c01(std::sqrt(turn_yaw * turn_yaw + turn_pitch * turn_pitch) / 2.5f);
    const float ty = (std::min)((std::max)(turn_yaw / 2.5f, -1.f), 1.f);
    const float st = crouch ? 0.7f : 1.f;
    const float from_hip = 1.f - c01(aimAtClick);
    const float w = (std::max)(weight, 0.1f);
    AimMount m{};
    m.push = kMountPush * (1.f + 0.35f * mv + 0.15f * tv) * (1.f + 0.15f * rnd[0]) * st * from_hip * from_hip;
    m.side = -0.010f * ty * (1.f + 0.2f * rnd[2]) * st * from_hip;
    m.time = kMountTime * (1.f + 0.4f * mv + 0.25f * tv) * (1.f + 0.12f * rnd[1]) * (crouch ? 0.8f : 1.f) * w;
    return m;
}

// Share of the mount push left at u = t / time: 1 at the click, falling smoothly (smootherstep) to 0 at u = 1,
// with no slope at either end -- the weapon starts forward with the move from the hip and beds without a bump.
inline float AimMountDecay(float u)
{
    const float x = (std::min)((std::max)(u, 0.f), 1.f);
    return 1.f - x * x * x * (x * (x * 6.f - 15.f) + 10.f);
}

// Exit-pupil model (r_3dss_pip_pupil_tunnel 2), after the GAMMA reference. The centre stays clear for small moves; the
// image goes from the sides the weapon moves to. Glass point q (1 = glass radius), all vectors in glass axes:
//  - M: eye offset against the aim pose in exit-pupil radii -- the soft side: the field circle (radius 1 / (1 + |k|),
//    k = (eye distance / aim-pose distance - 1) / depth, a tunnel for a wrong distance) moves half of M away from the
//    eye, so the eye's side fades over a gradient `soft` wide (glass radii),
//  - C: centre of the far tube end (glass radii), from the eye offset and the scope tilt against the aim pose (the
//    renderer: ring * M - tilt * T) -- a sharp crescent over the edge width on the side away from C,
//  - lose: the eye out of the exit pupil altogether -- the whole image goes between lose / 2 and lose (a kick).
// So a translation of the weapon gives a gradient, a turn a crescent, a move along the line of sight a tunnel, and
// the mix of the three -- where the weapon is on the arms -- shapes each shadow. Mirrored in pip_pupil_visibility.
inline float SmoothStep(float a, float b, float x)
{
    const float t = (std::min)((std::max)((x - a) / (std::max)(b - a, 1e-6f), 0.f), 1.f);
    return t * t * (3.f - 2.f * t);
}
inline float PupilVisibility(float qx, float qy, float mx, float my, float k, float lose, float cx, float cy, float edge, float soft)
{
    const float rho = 1.f / (1.f + std::fabs(k));
    const float sx = qx + 0.5f * mx, sy = qy + 0.5f * my;
    const float vsoft = 1.f - SmoothStep(rho, rho + (std::max)(soft, 0.01f), std::sqrt(sx * sx + sy * sy));
    const float rx = qx - cx, ry = qy - cy;
    const float vsharp = 1.f - SmoothStep(1.f, 1.f + (std::max)(edge, 1e-3f), std::sqrt(rx * rx + ry * ry));
    const float l = (std::max)(lose, 0.05f);
    const float vall = 1.f - SmoothStep(0.5f * l, l, std::sqrt(mx * mx + my * my));
    return vsoft * vsharp * vall;
}

// Tor modelu HUD w PiP. Czas faz jest niezalezny od FOV kamery i od liczby prezentacji.
// Osie w ukladzie rak, metry i radiany. Odcinki opisane w docs/migracja/07_PROBA_PIP.md.
struct RomeoPose
{
    float x{}, y{}, z{}, roll{};
};

inline float RomeoLobe(float t, float peak, float end)
{
    return SmoothStep(0.f, peak, t) * (1.f - SmoothStep(peak, end, t));
}

inline RomeoPose RomeoPath(bool entering, float u)
{
    if (!entering)
    {
        // Najpierw odjazd w prawo. Dolne polozenie i powrot wystepuja pozniej.
        const float side = RomeoLobe(u, 0.26f, 0.93f);
        const float dip = RomeoLobe(u, 0.58f, 1.f);
        return {0.005f * side, -0.036f * dip, 0.017f * side, 0.024f * side};
    }
    const float sweep = RomeoLobe(u, 0.18f, 0.85f);
    const float lift = RomeoLobe(u, 0.44f, 0.76f);
    const float lower = RomeoLobe(u, 0.13f, 0.37f);
    const float reach = RomeoLobe(u, 0.43f, 0.84f);
    const float settle = SmoothStep(0.72f, 0.86f, u) * (1.f - SmoothStep(0.86f, 1.f, u));
    return {-0.0105f * sweep + 0.001f * settle, 0.004f * lift - 0.012f * lower - 0.0015f * settle,
            0.042f * reach - 0.001f * settle, -0.032f * sweep + 0.002f * settle};
}

// Zegar animacji jest niezalezny od stanu logicznego zoomu.
inline float RomeoPhaseStep(bool entering, float dt, float timeScale)
{
    const float duration = (entering ? 0.72f : 0.52f) * (std::max)(timeScale, 0.1f);
    return (std::max)(dt, 0.f) / duration;
}

struct RomeoHudMix
{
    float lateral, vertical, depth, size;
};

// Wagi od pozy przejetej w chwili zmiany kierunku do aktualnego celu.
// Wczesne dojscie w poziomie, pozniejsze w pionie, koncowy przyrost skali szkla.
inline RomeoHudMix RomeoHudWeights(bool entering, float u)
{
    if (!entering)
        return {SmoothStep(0.f, 0.49f, u), SmoothStep(0.f, 0.61f, u),
                SmoothStep(0.f, 0.45f, u), SmoothStep(0.f, 0.44f, u)};
    return {SmoothStep(0.f, 0.23f, u), SmoothStep(0.f, 0.43f, u),
            SmoothStep(0.f, 0.31f, u), 0.80f * SmoothStep(0.f, 0.32f, u) + 0.20f * SmoothStep(0.58f, 0.94f, u)};
}

struct RomeoTransition
{
    RomeoPose pose{}, start{};
    float u{1.f}, travel{}, origin{}, amplitude{};
    bool entering{};

    void Step(bool aim, float dt, float scale, float timeScale)
    {
        if (aim != entering)
        {
            // Zmiana kierunku przejmuje biezaca poze. Krotkie odpuszczenie nie odtwarza pelnego wejscia.
            start = pose;
            origin = travel;
            amplitude = (aim ? 1.f - origin : origin) * scale;
            entering = aim;
            u = 0.f;
        }
        u = (std::min)(1.f, u + RomeoPhaseStep(entering, dt, timeScale));
        const float carry = 1.f - SmoothStep(0.f, 0.14f, u);
        travel = origin + ((entering ? 1.f : 0.f) - origin) * SmoothStep(0.f, 0.55f, u);
        const RomeoPose arc = RomeoPath(entering, u);
        // Wygaszanie przejetej pozy i nowa krzywa tworza ograniczona mieszanke przy serii nawrotow.
        const float gain = amplitude * (1.f - carry);
        pose = {start.x * carry + arc.x * gain, start.y * carry + arc.y * gain,
                start.z * carry + arc.z * gain, start.roll * carry + arc.roll * gain};
    }
};

// W czasie luku duze przesuniecie moze calkowicie zgasic obraz. Ogranicz jego wplyw
// na pole tylko podczas wejscia. Po dojsciu do pozy pozostaje pelna reakcja na obroty.
inline float RomeoEntryBlend(const RomeoTransition& state, float zoom)
{
    if (!state.entering)
        return 0.f;
    return SmoothStep(0.24f, 0.50f, zoom) * (1.f - SmoothStep(0.81f, 0.99f, state.u)) *
           (std::min)(1.f, state.amplitude);
}

inline float RomeoEntryGain(float dx, float dy, float exitRadius, float lose, float blend)
{
    const float limit = 0.10f * exitRadius * lose;
    const float offset = std::sqrt(dx * dx + dy * dy);
    if (offset <= limit || offset <= 1e-6f)
        return 1.f;
    return 1.f - blend * (1.f - limit / offset);
}

// Zredukowany wplyw zmiany skali na widocznosc podczas wejscia.
inline float RomeoFieldDepth(float depth, float entry)
{
    return depth * (1.f - 0.82f * entry);
}

// Aiming kinetics on the arms (ADS, both before the springs), in the frame of the hands, +z away from the eye:
// the support hand pushes the front the way the weapon swings -- yaw to the right (+) also pushes it forward, to the
// left pulls it back, less (a right-handed hold) -- and a pitch slides the stock along the shoulder (-pitch_k * pitch).
// yaw/pitch: the weapon's sway angles [rad]; returns z [m].
inline float AdsPushZ(float yaw, float pitch, float push, float pitch_k)
{
    return push * ((yaw > 0.f ? 0.45f : 0.30f) * yaw - pitch_k * 0.30f * pitch);
}
// Breathing while aiming: a slow cycle (phase in cycles) along the line of sight, up/down and in pitch, larger after
// moving (level 0..1, MotionLevel). Returns z [m], y [m], pitch [rad].
struct AdsBreath
{
    float z, y, pitch;
};
inline AdsBreath AdsBreathing(float phase, float level, float amount)
{
    const float a = amount * (1.f + 1.5f * (std::min)((std::max)(level, 0.f), 1.f));
    const float w = 6.2831853f * phase;
    return {0.0012f * a * std::sin(w), 0.0005f * a * std::sin(w + 1.2f), 0.0026f * a * std::sin(w + 0.4f)};
}

// Dark share of the glass with PupilVisibility (n x n grid inside the unit disk).
inline float PupilCoverage(float mx, float my, float k, float lose, float cx, float cy, float edge, float soft, int n)
{
    double acc = 0.0;
    int cnt = 0;
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i)
        {
            const float qx = -1.f + (2.f * float(i) + 1.f) / float(n), qy = -1.f + (2.f * float(j) + 1.f) / float(n);
            if (qx * qx + qy * qy > 1.f)
                continue;
            acc += 1.0 - double(PupilVisibility(qx, qy, mx, my, k, lose, cx, cy, edge, soft));
            ++cnt;
        }
    return cnt ? float(acc / cnt) : 0.f;
}

// Hip and aiming spring settings blended by the aim factor zm (0 = hip, 1 = full aim).
inline float BlendHipAds(float hip, float ads, float zm)
{
    return hip + (ads - hip) * (std::min)((std::max)(zm, 0.f), 1.f);
}

// Aim-in lerp factors for a PiP scope: sideways/up-down position and rotation converge `align` times
// faster than the distance, so the scope reaches the eye axis first and then comes to the eye.
// base = the vanilla per-frame factor (2 * dt / zoom_rotate_time); both results are clamped to 1.
inline void PipAimInFactors(float base, float align, float& lateral, float& depth)
{
    depth = (std::min)((std::max)(base, 0.f), 1.f);
    lateral = (std::min)(depth * (std::max)(align, 1.f), 1.f);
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
