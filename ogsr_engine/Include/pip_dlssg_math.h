#pragma once

// Pure, dependency-free helpers shared by the engine and the unit tests (tests/).
// Standard library only: no xrCore, no D3D, no Windows headers. Keep it that way,
// the test runner compiles this file without the engine.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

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

// The old input angle is also cached through the lowering animation.
// Static SoC scopes encode M as 60/M degrees and then apply the 0.75
// viewport factor. Optical zoom already divides the half-angle tangent.
// Recover M before applying the common vertical reference at 1x.
inline float PipGlassFov(float input, float mainFov, bool optical, float reference)
{
    if (!(input > 1.f) || !(reference > 0.f) || !std::isfinite(reference))
        return input;
    const float power = optical ?
        std::tan(mainFov*kHalfDegToRad)/std::tan(input*kHalfDegToRad) : 45.f/input;
    if (!(power > 0.f) || !std::isfinite(power)) return input;
    return ClampScopeFov(FovFromOpticalZoom((std::min)(reference,110.f),(std::max)(1.f,power)),110.f);
}

// ---------------------------------------------------------------------------------------------
// The standard 3DSS image shader used to enlarge a crop by this factor.
// Move that zoom into the view, so a display pixel can still fetch one scene texel.
inline float PipAdsImageZoom(bool optical, float zoom, bool startsAtOne, float ads,
    float firstFov, float lastFov, float viewFov)
{
    if (optical || !(zoom > 0.f) || !std::isfinite(zoom))
        return 1.f;
    float part = std::clamp(ads, 0.f, 1.f);
    if (startsAtOne)
        part *= firstFov == lastFov ? 0.f : std::max(0.f, (viewFov-firstFov)/(lastFov-firstFov));
    return std::max(.01f, 1.f + .2f*(zoom-1.f)*part);
}

// At native scale the PiP texel pitch is independent of the primary upscaler.
// A smaller raster covers a smaller angular window at the same sample density.
struct PipAdsRaster
{
    float tanY, aspect;
    float sourceU, sourceV, stepU, stepV;
};

inline PipAdsRaster PipAdsWindow(float baseTan, float zoom, float scale, float aspect,
    float w, float h, float displayW, float displayH, float targetW, float targetH)
{
    const float x = w/displayW, y = h/displayH;
    return {baseTan*y/(zoom*scale), aspect*y/x,
        .5f*w/targetW, .5f*h/targetH, displayW/targetW, displayH/targetH};
}

// Use a copy of the material for the current ordinary ADS pass only.
// Preserve the script's original tint, dust and settings for other modes.
struct PipTemporalAxis
{
    unsigned origin;
    float ratio;       // input texels per output pixel
    float centre;      // projection centre in output pixels
};
inline PipTemporalAxis PipTemporalCrop(unsigned raster, unsigned input, unsigned output)
{
    if (!input || input > raster || !output) return {};
    const unsigned origin = (raster-input+1u)/2u;
    const float ratio = float(input)/float(output);
    // Round origin up so the symmetric clamp remains inside odd inputs.
    return {origin, ratio, (.5f*float(raster)-float(origin))/ratio};
}

inline void PipTemporalProjection(float& tanY, float& aspect, float sx, float sy)
{
    tanY /= sy;
    aspect *= sx/sy;
}

// Part of the scope scene that is drawn for the Classic optics, in capture pixels around the aim point.
// out is the temporal pass and stays fixed while aiming, because a new size means a new NGX feature
// and an empty history. draw is the raster inside it: small while the glass sits still around the mark,
// the whole of out as soon as it travels. Lengths are in screen heights.
struct PipAdsCropInput
{
    unsigned owner{};            // weapon
    float radius{};              // half size of the drawn glass, 0 = not measured this frame
    float needX{}, needY{};      // farthest glass edge from the mark
    float guess{};               // half size to assume for a weapon that was never measured
    bool seated{};
    float margin{.3f};           // extra scene around the glass, in glass radii
    float throwY{.75f};          // largest walking shift of the image, in glass radii
    float scale{};               // capture pixels per screen height
    unsigned limit{};            // largest side
    float dt{};
};
struct PipAdsCropSize
{
    unsigned outW{}, outH{}, drawW{}, drawH{};
};
class PipAdsCrop
{
    struct Known { unsigned owner{}; float radius{}; };
    Known known[8]{};
    unsigned next{}, owner{}, limit{};
    float fit{}, margin{}, throwY{}, scale{};
    float still{}, hold{};
    unsigned steady{}, blind{};

    Known* Find(unsigned id)
    {
        for (auto& k : known)
            if (k.radius > 0.f && k.owner == id) return &k;
        return nullptr;
    }
    // A band, not one size. Scopes of similar size share the feature.
    bool Fits(float radius) const
    {
        const float have = fit*(1.f+margin);
        return have >= radius*(1.f+.8f*margin) && have <= radius*(1.f+2.5f*margin);
    }
    unsigned Side(float radius, float extra) const
    {
        const float px = std::ceil(2.f*radius*scale*(1.f+extra));
        const unsigned side = px < float(limit) ? (unsigned(px)+31u)/32u*32u : limit;
        return std::clamp(side, (std::min)(256u,limit), limit);
    }

public:
    static constexpr unsigned steadyFrames = 12, blindFrames = 12;
    static constexpr float holdSeconds = .6f;

    PipAdsCropSize Update(const PipAdsCropInput& in)
    {
        if (!in.limit || !(in.scale > 0.f) || !(in.guess > 0.f)) return {};
        const bool refit = !(fit > 0.f) || in.margin != margin || in.throwY != throwY || in.scale != scale || in.limit != limit;
        margin = in.margin; throwY = in.throwY; scale = in.scale; limit = in.limit;
        const bool measured = in.radius > 0.f && std::isfinite(in.radius);
        Known* k = Find(in.owner);
        if (refit || in.owner != owner)
        {
            const float radius = k ? k->radius : in.guess;
            if (refit || !Fits(radius)) fit = 1.05f*radius;
            owner = in.owner;
            steady = blind = 0;
        }
        // Two glasses or an unusual mesh may never give a measurement. Do not trust the estimate then.
        if (measured) blind = 0;
        else if (in.seated) blind = (std::min)(blind+1u, blindFrames);
        if (blind == blindFrames) return {limit, limit, limit, limit};
        if (measured && in.seated && std::abs(in.radius-still) <= .03f*still)
            steady = (std::min)(steady+1u, steadyFrames);
        else
        {
            steady = 0;
            still = measured ? in.radius : 0.f;
        }
        if (steady == steadyFrames)
        {
            if (!k)
            {
                k = &known[next++%8u];
                k->owner = in.owner;
            }
            k->radius = still;
            if (!Fits(still)) fit = 1.05f*still; // room for the next measurement on both sides
        }
        else if (!k && measured && in.radius > fit)
            fit = 1.05f*in.radius; // larger than assumed: never cut the glass itself

        // Side steps and turns move the image little sideways. Each stride throws it up and down.
        PipAdsCropSize out;
        out.outW = Side(fit, margin+.13f*throwY);
        out.outH = Side(fit, margin+.7f*throwY);
        const float radius = k ? k->radius : fit;
        // Turning carries the eye sideways by a few mm and the pupil closes before the glass edge leaves the
        // small raster. A stride or a kick moves the image much faster, so leave early for those.
        const bool calm = measured && in.seated && k &&
            in.needX <= radius*(1.f+1.2f*margin) && in.needY <= radius*(1.f+.5f*margin);
        hold = calm ? (std::max)(0.f, hold-(std::max)(0.f,in.dt)) : holdSeconds;
        const unsigned around = Side(radius, margin);
        out.drawW = hold > 0.f ? out.outW : (std::min)(out.outW,around);
        out.drawH = hold > 0.f ? out.outH : (std::min)(out.outH,around);
        return out;
    }
};

struct PipTemporalStamp
{
    unsigned frame{};
    float owner{}, session{}, projX{}, projY{}, scale{};
    bool fireView{};
    bool Continues(const PipTemporalStamp& last, float distanceSq, float forwardDot) const
    {
        return session > 0 && session == last.session && owner == last.owner &&
            frame == last.frame+1u && fireView == last.fireView && scale == last.scale &&
            distanceSq <= 25.f && forwardDot >= .25f &&
            std::abs(projX-last.projX) < .001f*projX &&
            std::abs(projY-last.projY) < .001f*projY;
    }
};

enum class PipLensSlot { Other, Projection, Surface, Tint };

inline void PipAdsMaterial(PipLensSlot slot, bool nativeAds, float& x, float& y, float& z)
{
    if (!nativeAds) return;
    if (slot == PipLensSlot::Projection) y = 2.f;
    if (slot == PipLensSlot::Surface) z = 0.f;
    if (slot == PipLensSlot::Tint) x = y = z = 1.f;
}

// PiP tight lens bounds (r_3dss_pip_opt_lens_bounds, RenderPipScopePass)
// Screen UV: (0,0) is the top-left, (0.5,0.5) the screen center, matching the PiP scissor mapping.
// Return path of the tight-bounds attempt (Tracy plot pip_lens_bounds_reason).
enum class PipLensReason : int
{
    Tight = 0,         // tight rect taken
    NoRegistration = 1, // no lens registration yet, or the last registration holds no lens disc
    InvalidFit = 2,    // a lens mesh could not be bounded (bad plane fit, non-rigid skinning)
    Overflow = 3,      // more than kPipLensMaxDiscs PiP-sampling meshes in one frame
    SetChanged = 4,    // lens set signature or a per-disc extent changed (hold-off, see below)
    Behind = 5,        // lens center behind the camera
    NotAllowed = 6,    // caller gate: not fully aimed, engine zoom, or weapon not settled
    NearPlane = 7,     // disc crosses the near plane
    Unsteady = 8,      // registration or history not from the previous frame, zoom/res change, fast motion
    Rejected = 9,      // PipLensTight: degenerate, off-screen, or cull wider than the formula one
    EyecupMismatch = 10, // fresh eyecup calibration matches no registered lens disc (invalid set -> formula)
};

struct PipLensUvRect
{
    float u0 = 0.f, v0 = 0.f, u1 = 0.f, v1 = 0.f;
};
// Safety pad added on each side of the projected lens disc, in screen UV. It covers every
// outward PiP-RT sample offset of the lens shaders (3dss_reticle.ps / 3dss_reticle_pso.ps /
// 3dss_reticle_susat.ps in true-optical mode), expressed in RT UV and divided by resScale:
//   - NVG blur kernel (blur_sample: taps at 0.006 plus dither at 0.006, i.e. 0.009 per axis,
//     bounded by 0.012 RT UV) and the thick-glass tangential jitter (PIP_GLASS_SOFTNESS
//     0.004 in lens-tc units, sub-pixel in RT UV);
//   - thick-glass bend and dispersion (pip_thick_glass_sample, PIP_GLASS_BEND 0.38) only move
//     samples inward; the tube-wall reflection (pip_tube_wall_reflection) and the liquid-
//     glass back sample (lg_back_sample, LG_DISPERSION 0.18) stay within ~0.01 of the glass
//     diameter past the glass edge;
//   - the NVG term dominates: 0.012 RT UV = 0.012 / resScale screen UV, at most ~0.034 at
//     resScale 0.35, inside this pad at every res scale.
// The Specter X shift (0.20 screen UV) and the chromatic spread (PipLensChromaPadRt, both
// axes) are added on top by the engine when those shader paths are active. The engine also
// adds the last observed 1-frame center shift on top of this pad (see PipTryTightLensBounds),
// since the disc is projected from the previous frame's registration.
constexpr float kPipLensPadUv = 0.04f;
// RT_SPECTER shift in the same shaders (3dss_reticle_pso.ps:1051, susat likewise): scope_tc.x
// moves by up to 0.20 * resScale in PiP RT UV, i.e. 0.20 in screen UV, before the thick-glass
// / direct sample. The reticle type is the custom shader param s3ds_param_3.y (set by the scope
// script from 3d_reticle_type), which the engine reads back, so the X pad carries this bound on
// top of kPipLensPadUv only for that type.
constexpr float kPipLensSpecterShiftUv = 0.20f;
constexpr int kPipLensReticleSpecter = 4; // RT_SPECTER in 3dss_reticle*.ps
// reticleType = s3ds_param_3.y; the shader truncates it to int, so the engine pads the
// whole [4,5) range. (3,4) truncates to 3 (not Specter) but pads too: conservative and
// fine, the X pad only widens the rect. A non-finite value pads.
inline float PipLensSpecterPad(float reticleType)
{
    const bool notSpecter = std::isfinite(reticleType) && (reticleType <= float(kPipLensReticleSpecter - 1) || reticleType >= float(kPipLensReticleSpecter + 1));
    return notSpecter ? 0.f : kPipLensSpecterShiftUv;
}
// Chromatic aberration spread of the lens shaders (3dss_reticle.ps chroma_sample, same in
// _pso/_susat): a fragment at glass offset d = lens_tc - 0.5 samples back_tc +
// (step-0.5)*delta with delta = sign(d)*|d|^3.5*(2*power+zoomMul), step in [0,1].
// Glass fragments have |d| <= 0.5 (the bezel path returns past the glass edge), so one
// sample reaches at most 0.5*0.5^3.5*|2*power+zoomMul| past back_tc in PiP
// render-target UV (zoomMul = min(1, 0.004*(180/fovDeg)) <= 1, from the same per-frame
// main-view FOV the shader reads as ogse_c_screen.x, including the power-0 FOV term).
// power = s3ds_param_3.w, zeroed by the shader when the ST_CHROMATISM setting bit is
// off; the engine only calls this when that bit is set. The shader mirrors the offset
// for a negative power, so the pad bounds the absolute value. A non-finite power pads 0
// here; the engine treats non-finite chroma inputs as unboundable and falls back to the
// formula instead. A non-finite or non-positive FOV falls back to zoomMul 1.
inline float PipLensChromaPadRt(float chromaPower, float fovDeg)
{
    if (!std::isfinite(chromaPower))
        return 0.f;
    float zoomMul = 1.f;
    if (std::isfinite(fovDeg) && fovDeg > 0.f)
        zoomMul = std::min(1.f, 0.004f * (180.f / fovDeg));
    return 0.5f * 0.0884f * std::fabs(2.f * chromaPower + zoomMul); // 0.5^3.5 = 0.0884
}
// Clamp rect for the lens shaders (pip_lens_clamp.h): the PiP render-target UV rect that
// was actually rendered this frame (tight scissor, or the full PiP rect on formula
// frames), inset by half a texel so bilinear taps never read outside the rendered area.
// The shader does a plain clamp; the inset here keeps its min/max ordered even for a
// sub-texel rect. At cvar 0 the input is the full (formula) PiP rect, so the shader
// clamp is a no-op there apart from the half-texel edge inset.
// ---------------------------------------------------------------------------------------------
// Fix round 8 (J1): conservative 3D projection envelope for the tight bounds. The expanded
// extent (gsE + S*gsD around the fit center, plus the plane residual folded into `fit`)
// is a 3D radius: an expanded vertex can sit off the lens plane, nearer the camera, and
// then projects outside the flat in-plane ring. The envelope below bounds the sphere
// around the disc center instead and reports failure when it can cross the near plane
// (the caller falls back to the formula).
constexpr float kPipLensNearW = 1e-4f; // same clip-space w threshold as the engine project()
// Largest radius of the ellipse {U * cos a + V * sin a}: the in-plane extent of the
// drawn glass. uu/vv/uv are |U|^2, |V|^2 and U.V (HUD world units). Zero on invalid
// input (the caller falls back).
inline float PipLensEllipseMax(float uu, float vv, float uv)
{
    if (!std::isfinite(uu) || !std::isfinite(vv) || !std::isfinite(uv) || uu < 0.f || vv < 0.f)
        return 0.f;
    const float mid = 0.5f * (uu + vv);
    const float half = 0.5f * (uu - vv);
    const float disc = half * half + uv * uv;
    if (!std::isfinite(disc) || disc < 0.f)
        return 0.f;
    return std::sqrt(std::max(mid + std::sqrt(disc), 0.f));
}
struct PipLensSphereUv
{
    float u0 = 0.f, u1 = 0.f, v0 = 0.f, v1 = 0.f;
};
// Corner box of the (N, w) image of a convex set around (nu, nv, w) with per-row
// half-extents (eu, ev, ew). N/w is monotonic in each argument while w stays
// positive, so the min/max over the four corners provably contain every point.
// False when the box can reach w <= kPipLensNearW (the set may cross the near
// plane): the caller falls back to the formula. `out` is written only on success.
inline bool PipLensCornerBox(float nu, float nv, float w, float eu, float ev, float ew, PipLensSphereUv& out)
{
    if (!std::isfinite(nu) || !std::isfinite(nv) || !std::isfinite(w) ||
        !std::isfinite(eu) || !std::isfinite(ev) || !std::isfinite(ew))
        return false;
    if (!(w - ew > kPipLensNearW))
        return false;
    const float ua = 0.5f + 0.5f * (nu - eu) / (w - ew);
    const float ub = 0.5f + 0.5f * (nu - eu) / (w + ew);
    const float uc = 0.5f + 0.5f * (nu + eu) / (w - ew);
    const float ud = 0.5f + 0.5f * (nu + eu) / (w + ew);
    const float va = 0.5f - 0.5f * (nv - ev) / (w - ew);
    const float vb = 0.5f - 0.5f * (nv - ev) / (w + ew);
    const float vc = 0.5f - 0.5f * (nv + ev) / (w - ew);
    const float vd = 0.5f - 0.5f * (nv + ev) / (w + ew);
    if (!std::isfinite(ua) || !std::isfinite(ub) || !std::isfinite(uc) || !std::isfinite(ud) ||
        !std::isfinite(va) || !std::isfinite(vb) || !std::isfinite(vc) || !std::isfinite(vd))
        return false;
    out.u0 = std::min(std::min(ua, ub), std::min(uc, ud));
    out.u1 = std::max(std::max(ua, ub), std::max(uc, ud));
    out.v0 = std::min(std::min(va, vb), std::min(vc, vd));
    out.v1 = std::max(std::max(va, vb), std::max(vc, vd));
    return true;
}
// Conservative screen-UV bounds of the sphere around (cx, cy, cz) with `radius` under
// the HUD projection (u/v numerator rows ru/rv and the w row rw passed explicitly).
// The sphere image in (N, w) space sits inside the corner box (see PipLensCornerBox).
// False when the box can reach w <= kPipLensNearW (the sphere may cross the near
// plane): the caller falls back to the formula.
inline bool PipLensProjectSphere(
    float ru0, float ru1, float ru2, float ru3,
    float rv0, float rv1, float rv2, float rv3,
    float rw0, float rw1, float rw2, float rw3,
    float cx, float cy, float cz, float radius, PipLensSphereUv& out)
{
    if (!(radius > 0.f) || !std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(cz))
        return false;
    const float nu = ru0 * cx + ru1 * cy + ru2 * cz + ru3;
    const float nv = rv0 * cx + rv1 * cy + rv2 * cz + rv3;
    const float w = rw0 * cx + rw1 * cy + rw2 * cz + rw3;
    const float eu = radius * std::sqrt(ru0 * ru0 + ru1 * ru1 + ru2 * ru2);
    const float ev = radius * std::sqrt(rv0 * rv0 + rv1 * rv1 + rv2 * rv2);
    const float ew = radius * std::sqrt(rw0 * rw0 + rw1 * rw1 + rw2 * rw2);
    return PipLensCornerBox(nu, nv, w, eu, ev, ew, out);
}
// Fix round 10 (L1): conservative screen-UV bounds of a lens slab under the HUD
// projection (same row convention as PipLensProjectSphere): an in-plane disc of
// radius `rDisc` around (cx, cy, cz) in the lens plane spanned by the glass axes
// (aux, auy, auz) / (avx, avy, avz), plus an off-plane half-thickness `thick` along
// the lens normal. The drawn glass of a planar, face-on lens has almost no depth
// extent, so this drops the sphere envelope's depth inflation while still bounding
// tilted glass and tube walls through `thick`.
//
// The per-row support of the slab is e_row = rDisc * |(row.û, row.v̂)| + thick *
// |row.n|, where (û, v̂, n) is an orthonormal basis of the lens plane (û along
// axisU, n along axisU x axisV, v̂ = n x û); the in-plane norm is basis-independent
// (it is the length of the row's in-plane projection), so any orthonormal basis of
// the same plane gives the same bound. The slab image in (N, w) space sits inside
// the corner box (see PipLensCornerBox). False when no bound can be proven:
// non-positive or non-finite radius, negative (missing) or non-finite thickness,
// degenerate (parallel or zero-length) or non-finite axes, or the box reaching
// w <= kPipLensNearW. The caller keeps the sphere envelope or the formula then,
// never a smaller rect.
inline bool PipLensProjectSlab(
    float ru0, float ru1, float ru2, float ru3,
    float rv0, float rv1, float rv2, float rv3,
    float rw0, float rw1, float rw2, float rw3,
    float cx, float cy, float cz, float rDisc, float thick,
    float aux, float auy, float auz, float avx, float avy, float avz,
    PipLensSphereUv& out)
{
    if (!(rDisc > 0.f) || !(thick >= 0.f) || !std::isfinite(thick))
        return false;
    if (!std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(cz) ||
        !std::isfinite(aux) || !std::isfinite(auy) || !std::isfinite(auz) ||
        !std::isfinite(avx) || !std::isfinite(avy) || !std::isfinite(avz))
        return false;
    const float ulen2 = aux * aux + auy * auy + auz * auz;
    if (!(ulen2 > 0.f) || !std::isfinite(ulen2))
        return false;
    const float vlen2 = avx * avx + avy * avy + avz * avz;
    if (!(vlen2 > 0.f) || !std::isfinite(vlen2))
        return false;
    const float ulen = std::sqrt(ulen2);
    // û along axisU.
    const float uh0 = aux / ulen, uh1 = auy / ulen, uh2 = auz / ulen;
    // n along axisU x axisV. The sine of the axis angle must clear 1e-3: a
    // near-parallel pair spans no stable plane (a 1-ulp cross product of exactly
    // parallel axes points anywhere), so the slab has no proven normal there and
    // the caller keeps the sphere envelope instead.
    const float nx = auy * avz - auz * avy;
    const float ny = auz * avx - aux * avz;
    const float nz = aux * avy - auy * avx;
    const float nlen2 = nx * nx + ny * ny + nz * nz;
    if (!(nlen2 > ulen2 * vlen2 * 1e-6f) || !std::isfinite(nlen2))
        return false;
    const float nlen = std::sqrt(nlen2);
    const float nh0 = nx / nlen, nh1 = ny / nlen, nh2 = nz / nlen;
    // v̂ = n x û (unit: n and û are orthonormal).
    const float vh0 = nh1 * uh2 - nh2 * uh1;
    const float vh1 = nh2 * uh0 - nh0 * uh2;
    const float vh2 = nh0 * uh1 - nh1 * uh0;
    if (!std::isfinite(uh0) || !std::isfinite(uh1) || !std::isfinite(uh2) ||
        !std::isfinite(vh0) || !std::isfinite(vh1) || !std::isfinite(vh2) ||
        !std::isfinite(nh0) || !std::isfinite(nh1) || !std::isfinite(nh2))
        return false;
    const float nu = ru0 * cx + ru1 * cy + ru2 * cz + ru3;
    const float nv = rv0 * cx + rv1 * cy + rv2 * cz + rv3;
    const float w = rw0 * cx + rw1 * cy + rw2 * cz + rw3;
    // Per-row support of the slab: in-plane disc radius times the row's in-plane
    // length, plus the half-thickness times the row's off-plane component.
    const float ruu = ru0 * uh0 + ru1 * uh1 + ru2 * uh2;
    const float ruv = ru0 * vh0 + ru1 * vh1 + ru2 * vh2;
    const float run = ru0 * nh0 + ru1 * nh1 + ru2 * nh2;
    const float rvu = rv0 * uh0 + rv1 * uh1 + rv2 * uh2;
    const float rvv = rv0 * vh0 + rv1 * vh1 + rv2 * vh2;
    const float rvn = rv0 * nh0 + rv1 * nh1 + rv2 * nh2;
    const float rwu = rw0 * uh0 + rw1 * uh1 + rw2 * uh2;
    const float rwv = rw0 * vh0 + rw1 * vh1 + rw2 * vh2;
    const float rwn = rw0 * nh0 + rw1 * nh1 + rw2 * nh2;
    const float eui = std::sqrt(ruu * ruu + ruv * ruv);
    const float evi = std::sqrt(rvu * rvu + rvv * rvv);
    const float ewi = std::sqrt(rwu * rwu + rwv * rwv);
    const float eu = rDisc * eui + thick * std::fabs(run);
    const float ev = rDisc * evi + thick * std::fabs(rvn);
    const float ew = rDisc * ewi + thick * std::fabs(rwn);
    return PipLensCornerBox(nu, nv, w, eu, ev, ew, out);
}
inline PipLensUvRect PipLensClampInset(float u0, float v0, float u1, float v1, float texW, float texH)
{
    const float hx = (texW > 0.f && std::isfinite(texW)) ? 0.5f / texW : 0.f;
    const float hy = (texH > 0.f && std::isfinite(texH)) ? 0.5f / texH : 0.f;
    float au0 = u0 + hx, au1 = u1 - hx, av0 = v0 + hy, av1 = v1 - hy;
    if (au1 < au0)
        au0 = au1 = 0.5f * (au0 + au1);
    if (av1 < av0)
        av0 = av1 = 0.5f * (av0 + av1);
    return PipLensUvRect{au0, av0, au1, av1};
}
// Largest accepted 1-frame motion of one lens disc (current projection vs the last valid
// observation), in screen UV per edge. Larger shifts fall back to the formula (fast flicks,
// recoil kicks); the fallback is always safe, only slower.
constexpr float kPipLensMaxShiftUv = 0.02f;
// Max number of PiP-sampling lens discs tracked in one frame (mirrors kPipMaxLensDiscs in
// PipEyecup.h; the engine static_asserts they match).
constexpr std::uint32_t kPipLensMaxDiscs = 4;
// Identity of the active lens set: FNV-1a over the disc count, the weapon key and the lens
// visual pointers, sorted so a registration order swap does not restart the hold (discs
// are matched by visual identity, below). HUD visuals are per weapon instance, so the
// same set also implies the same weapon; the weapon key is belt and braces (null when
// unarmed).
inline std::uint64_t PipLensSetSignature(std::uint32_t count, const std::uint64_t* ids, std::uint64_t weaponKey)
{
    std::uint64_t h = 1469598103934665603ull;
    const auto mix = [&h](std::uint64_t v) {
        for (int i = 0; i < 8; ++i)
        {
            h ^= (v >> (i * 8)) & 0xFFull;
            h *= 1099511628211ull;
        }
    };
    mix(count);
    mix(weaponKey);
    // Insertion sort (count <= kPipLensMaxDiscs = 4): order-free signature.
    std::uint64_t sorted[kPipLensMaxDiscs]{};
    for (std::uint32_t i = 0; i < count && i < kPipLensMaxDiscs; ++i)
        sorted[i] = ids[i];
    for (std::uint32_t i = 1; i < count && i < kPipLensMaxDiscs; ++i)
    {
        const std::uint64_t v = sorted[i];
        std::uint32_t j = i;
        while (j > 0 && sorted[j - 1] > v)
        {
            sorted[j] = sorted[j - 1];
            --j;
        }
        sorted[j] = v;
    }
    for (std::uint32_t i = 0; i < count && i < kPipLensMaxDiscs; ++i)
        mix(sorted[i]);
    return h;
}
// Registration outcome (pure decision behind PipLensPrevDiscs): the whole generic set is
// validated first (overflow or any invalid entry yields no disc even with a fresh eyecup
// calibration), and a fresh eyecup calibration with no matching generic disc makes the
// set invalid instead of being silently dropped.
enum class PipLensFrameDecision
{
    None,           // no lens registration yet
    Overflow,       // more than kPipLensMaxDiscs PiP-sampling meshes in one frame
    Invalid,        // a lens mesh could not be bounded (bad fit, non-rigid skinning)
    EyecupMismatch, // fresh eyecup calibration matches no registered lens disc
    Ready           // every registered disc is bounded (count may still be 0: overlays only)
};
inline PipLensFrameDecision PipLensFrameResolve(bool hasFrame, bool overflow, bool invalid, bool eyecupFresh, bool eyecupMatched)
{
    if (!hasFrame)
        return PipLensFrameDecision::None;
    if (overflow)
        return PipLensFrameDecision::Overflow;
    if (invalid)
        return PipLensFrameDecision::Invalid;
    if (eyecupFresh && !eyecupMatched)
        return PipLensFrameDecision::EyecupMismatch;
    return PipLensFrameDecision::Ready;
}
// Last valid lens-set observation. The engine records one on EVERY frame that has a fresh
// disc projection, before deciding tight vs formula, so the steady test below depends on the
// last valid observation and never on a previous tight frame: the first observed frame falls
// back, the second steady frame can go tight, and a fallback frame does not break the chain.
// Per-disc projected extents (not a mean center): opposite changes in two discs, or a newly
// visible disc, must not slip through. A changed set falls back for kPipHudHoldFrames frames
// (engine hold-off); a too-small rect would otherwise expose old pixels with combine_direct,
// drop sun casters with sun_frustum and narrow the light_faces receiver volume.
struct PipLensSetPrev
{
    bool hasObs = false; // a valid observation was recorded (any outcome, tight or fallback)
    unsigned frame = 0;  // Device.dwFrame of that observation
    std::uint64_t sig = 0; // PipLensSetSignature of that observation
    std::uint32_t count = 0;
    std::uint64_t id[kPipLensMaxDiscs] = {}; // visual identity per slot (order-swap matching)
    float u0[kPipLensMaxDiscs] = {}, u1[kPipLensMaxDiscs] = {};
    float v0[kPipLensMaxDiscs] = {}, v1[kPipLensMaxDiscs] = {};
    float centerU = 0.5f, centerV = 0.5f; // union center (motion prediction only, not steadiness)
    float scopeTan = 0.f;   // tan(scope_fov / 2) of that frame (zoom-change detection)
    float resScale = 0.f;   // r_3dss_pip_res_scale of that frame
};
// Per-disc extent comparison, matched by visual identity (not stored index): an order swap
// or a visibility-only change must not slip through, and a new or lost disc never matches.
// Every edge of every matched disc within kPipLensMaxShiftUv.
inline bool PipLensSetExtentsSame(const PipLensSetPrev& prev, std::uint32_t count, const std::uint64_t* ids,
    const float* u0, const float* u1, const float* v0, const float* v1)
{
    if (count > kPipLensMaxDiscs || prev.count > kPipLensMaxDiscs)
        return false; // overflow: the engine falls back before this is consulted
    for (std::uint32_t i = 0; i < count; ++i)
    {
        std::uint32_t j = 0;
        while (j < prev.count && prev.id[j] != ids[i])
            ++j;
        if (j >= prev.count)
            return false; // new disc (or a lost one on the other side): not steady
        if (std::fabs(u0[i] - prev.u0[j]) > kPipLensMaxShiftUv || std::fabs(u1[i] - prev.u1[j]) > kPipLensMaxShiftUv ||
            std::fabs(v0[i] - prev.v0[j]) > kPipLensMaxShiftUv || std::fabs(v1[i] - prev.v1[j]) > kPipLensMaxShiftUv)
            return false;
    }
    return true;
}
// Continuity gate: steady when the last valid observation is from the immediately previous
// frame, the disc registration is from the previous frame, the set signature and count are
// unchanged, zoom and res scale are unchanged, and every per-disc extent edge (matched by
// visual identity) moved by at most kPipLensMaxShiftUv. Plain inputs only, so the engine
// keeps its per-frame state and this stays unit-testable.
inline bool PipLensSetSteady(unsigned discFrame, unsigned frame, const PipLensSetPrev& prev, std::uint64_t sig, std::uint32_t count,
    const std::uint64_t* ids, const float* u0, const float* u1, const float* v0, const float* v1, float scopeTan, float resScale)
{
    if (!prev.hasObs || prev.frame + 1 != frame || discFrame + 1 != frame)
        return false;
    if (prev.sig != sig || prev.count != count)
        return false;
    if (prev.scopeTan != scopeTan || prev.resScale != resScale)
        return false;
    return PipLensSetExtentsSame(prev, count, ids, u0, u1, v0, v1);
}
// Records the current frame's observation. Called unconditionally (before the tight/formula
// decision) whenever a fresh disc projection exists, so history survives fallback frames.
inline void PipLensSetRecord(PipLensSetPrev& prev, unsigned frame, std::uint64_t sig, std::uint32_t count,
    const std::uint64_t* ids, const float* u0, const float* u1, const float* v0, const float* v1,
    float centerU, float centerV, float scopeTan, float resScale)
{
    prev.hasObs = true;
    prev.frame = frame;
    prev.sig = sig;
    prev.count = count > kPipLensMaxDiscs ? kPipLensMaxDiscs : count;
    for (std::uint32_t i = 0; i < prev.count; ++i)
    {
        prev.id[i] = ids[i];
        prev.u0[i] = u0[i];
        prev.u1[i] = u1[i];
        prev.v0[i] = v0[i];
        prev.v1[i] = v1[i];
    }
    prev.centerU = centerU;
    prev.centerV = centerV;
    prev.scopeTan = scopeTan;
    prev.resScale = resScale;
}
// Center predicted for the frame being rendered: current union projection plus the last
// observed 1-frame shift, clamped to kPipLensMaxShiftUv. Covers continuous sway/turn motion
// during the one frame the registration lags behind; a kick that starts this frame is
// instead caught by the settled gate in the engine and by PipLensSetSteady on the next frame.
inline void PipLensSetPredict(const PipLensSetPrev& prev, float centerU, float centerV, float& predU, float& predV)
{
    float du = centerU - prev.centerU, dv = centerV - prev.centerV;
    const float len = std::sqrt(du * du + dv * dv);
    if (len > kPipLensMaxShiftUv)
    {
        du *= kPipLensMaxShiftUv / len;
        dv *= kPipLensMaxShiftUv / len;
    }
    predU = centerU + du;
    predV = centerV + dv;
}
struct PipLensTightInput
{
    float projU0 = 0.f, projV0 = 0.f, projU1 = 0.f, projV1 = 0.f; // projected disc bounds, main-screen UV
    float centerU = 0.5f, centerV = 0.5f; // projected (predicted) lens center, main-screen UV
    float clipW = 0.f;                    // clip-space w of the center (> 0 means in front)
    float padUv = kPipLensPadUv;
    float padUvX = kPipLensPadUv; // X pad; the engine adds PipLensSpecterPad here
    float resScale = 1.f;                      // r_3dss_pip_res_scale (maps screen UV into PiP RT UV)
    float pipTanHalfY = 1.f, pipTanHalfX = 1.f; // tangents of the actual PiP projection (Device.mProject during the pass)
    float maxCullTanY = 0.f, maxCullTanX = 0.f; // formula cull tangents (the tight cull must stay inside)
    bool steady = false;                        // from PipLensSetSteady
};
struct PipLensTightResult
{
    PipLensUvRect rectUv; // padded + clamped, main-screen UV (edges may exceed [0,1]: the RT clamp bounds them)
    float scHx = 0.f, scHy = 0.f; // scissor half-extents in PiP RT UV (formula-compatible)
    float cullTanY = 0.f, cullTanX = 0.f;
    float centerU = 0.5f, centerV = 0.5f; // store into PipLensSetPrev for the next frame
};
// Builds the tight scissor/cull from the projected lens disc. Returns false when the caller
// must fall back to the formula: unsteady history, degenerate or off-screen projection, or a
// cull frustum that would exceed today's (the cull must stay consistent with the scissor and
// never wider than the formula one).
inline bool PipLensTight(const PipLensTightInput& in, PipLensTightResult& out)
{
    if (!in.steady || !(in.clipW > 0.f) || !std::isfinite(in.centerU) || !std::isfinite(in.centerV) ||
        !std::isfinite(in.projU0) || !std::isfinite(in.projV0) || !std::isfinite(in.projU1) || !std::isfinite(in.projV1))
        return false;
    const float projW = in.projU1 - in.projU0, projH = in.projV1 - in.projV0;
    if (!(projW > 0.f) || !(projH > 0.f) || projW > 1.5f || projH > 1.5f)
        return false;
    if (!(in.resScale > 0.f) || !(in.pipTanHalfY > 0.f) || !(in.pipTanHalfX > 0.f))
        return false;
    const float pad = in.padUv < 0.f ? 0.f : in.padUv;
    const float padX = in.padUvX < 0.f ? 0.f : in.padUvX;
    // Clip the visible aperture (the unpadded projection) to the screen first: off-screen
    // glass reads nothing. Then map to PiP render-target UV, expand by the shader read
    // footprint there (pad_screen * resScale is the pad in RT UV), and clamp to the RT.
    // Clamping the padded rect in screen space instead would clip valid RT samples near the
    // screen edge: at resScale 0.35 a fragment at u = 0.995 maps to RT u = 0.67325 and its
    // blur tap reaches 0.68225, past the screen-clamped scissor edge at 0.675.
    float au0 = in.projU0 < 0.f ? 0.f : in.projU0;
    float au1 = in.projU1 > 1.f ? 1.f : in.projU1;
    float av0 = in.projV0 < 0.f ? 0.f : in.projV0;
    float av1 = in.projV1 > 1.f ? 1.f : in.projV1;
    if (!(au1 > au0) || !(av1 > av0))
        return false; // fully off-screen
    const float rs = in.resScale;
    float su0 = (au0 - 0.5f) * rs + 0.5f - padX * rs;
    float su1 = (au1 - 0.5f) * rs + 0.5f + padX * rs;
    float sv0 = (av0 - 0.5f) * rs + 0.5f - pad * rs;
    float sv1 = (av1 - 0.5f) * rs + 0.5f + pad * rs;
    su0 = su0 < 0.f ? 0.f : su0;
    sv0 = sv0 < 0.f ? 0.f : sv0;
    su1 = su1 > 1.f ? 1.f : su1;
    sv1 = sv1 > 1.f ? 1.f : sv1;
    if (!(su1 > su0) || !(sv1 > sv0))
        return false; // nothing of the RT is covered
    // Cull tangents from the padded rectangle expressed in PiP render-target UV and the
    // actual PiP projection tangents: RT UV (u - 0.5) * resScale + 0.5 maps to NDC
    // (u - 0.5) * 2 * resScale, and a direction at NDC edge e has tangent e * tanHalf.
    // The cull projection stays centered (as the formula one), so the farther RT edge wins;
    // this only ever widens the cull past the scissor, never the other way round, so the
    // cull contains every pixel inside the scissor.
    const float ex = (2.f * su1 - 1.f) > (1.f - 2.f * su0) ? (2.f * su1 - 1.f) : (1.f - 2.f * su0);
    const float ey = (2.f * sv1 - 1.f) > (1.f - 2.f * sv0) ? (2.f * sv1 - 1.f) : (1.f - 2.f * sv0);
    const float cullY = ey * in.pipTanHalfY;
    const float cullX = ex * in.pipTanHalfX;
    if (!(cullY > 0.f) || !(cullX > 0.f))
        return false;
    if (cullY > in.maxCullTanY * 1.001f || cullX > in.maxCullTanX * 1.001f)
        return false; // never wider than today: fall back instead
    // Back to main-screen UV for the caller (the caller applies the res-scale mapping when
    // it builds the scissor). Edges may lie outside [0,1] now: that is the screen-edge fix
    // above, the RT clamp already bounds the scissor.
    out.rectUv = PipLensUvRect{(su0 - 0.5f) / rs + 0.5f, (sv0 - 0.5f) / rs + 0.5f, (su1 - 0.5f) / rs + 0.5f, (sv1 - 0.5f) / rs + 0.5f};
    out.scHx = (su1 - su0) * 0.5f;
    out.scHy = (sv1 - sv0) * 0.5f;
    out.cullTanY = cullY;
    out.cullTanX = cullX;
    out.centerU = in.centerU;
    out.centerV = in.centerV;
    return true;
}

// ---------------------------------------------------------------------------------------------
// Lens geometry-shader expansion bound (r_3dss_pip_opt_lens_bounds, SkeletonX.cpp fit time)
// The lens GS (3dss_reticle.gs, 3dss_reticle_susat.gs) scales every non-body triangle
// (all three UVs <= 1.5) about the extrapolated lens UV center by S_mesh and the CPU disc
// must bound the expanded positions. A triangle whose UV center extrapolation is
// unstable (tiny determinant, huge barycentric weights) can throw fragments anywhere:
// the mesh is then unboundable and must use the formula path.
constexpr float kPipGsMeshOne = 0.5f / 0.48f; // glass UV radius 0.48 maps to the 0.5 mesh radius
constexpr float kPipGsMinDet = 1e-8f; // GS passes thinner triangles through unscaled (gs:46)
constexpr float kPipGsMaxCenterWeight = 4.f; // bigger |w|: center too far from the triangle
// S_mesh for the lens scale K: the generic bezel wall (1 + bezel_extra, gs:59-62), the
// SUSAT constant wall (0.25 / K, susat gs:62-64), or the eyecup branch (K * fit) while an
// eyecup calibration is active (eyecupFit >= 0). K <= 1.001 passes the GS through
// unscaled. K is clamped to 2.5 (kLensScaleMax, defined below; the engine registers K
// in [1, 2.5]); a non-finite K passes through (the caller falls back on non-finite
// inputs anyway).
inline float PipGsMeshScale(float K, bool susat, float eyecupFit)
{
    if (!std::isfinite(K) || K <= 1.001f)
        return 1.f;
    if (K > 2.5f)
        K = 2.5f;
    if (eyecupFit >= 0.f)
        return K * eyecupFit * kPipGsMeshOne;
    if (susat)
    {
        const float rim_t = std::min(std::max((K - 1.f) / 0.08f, 0.f), 1.f);
        return K * (1.f + 0.25f * rim_t / K) * kPipGsMeshOne;
    }
    const float rim_t = std::min(std::max((K - 1.f) / 0.12f, 0.f), 1.f);
    const float hard_t = std::min(std::max((K - 1.35f) / 0.15f, 0.f), 1.f);
    return K * (1.f + (0.09f + 0.04f * hard_t) * rim_t) * kPipGsMeshOne;
}
// Lens UV-center weights of one glass triangle, replicating the GS extrapolation
// (3dss_reticle.gs:43-59, susat likewise): u0d = uv0 - 0.5, w1/w2 divide by the UV
// determinant, w0 = 1 - w1 - w2, center = w0*P0 + w1*P1 + w2*P2.
// expand=false when |det| is below kPipGsMinDet: the GS passes the triangle through
// unscaled, so the caller bounds its plain positions. ok=false when the extrapolation
// is unbounded (non-finite input or a weight past kPipGsMaxCenterWeight): the mesh must
// use the formula path. A determinant just above the threshold with tiny edges still
// fails here through the weight cap, which is what bounds the expansion.
struct PipGsLensCenterResult
{
    bool ok = false;     // weights usable
    bool expand = false; // the GS expands this triangle (else it passes through unscaled)
    float w0 = 0.f, w1 = 0.f, w2 = 0.f;
};
inline PipGsLensCenterResult PipGsLensCenter(float u0x, float u0y, float u1x, float u1y, float u2x, float u2y)
{
    PipGsLensCenterResult r;
    if (!std::isfinite(u0x) || !std::isfinite(u0y) || !std::isfinite(u1x) || !std::isfinite(u1y) || !std::isfinite(u2x) ||
        !std::isfinite(u2y))
        return r;
    const float du1x = u1x - u0x, du1y = u1y - u0y;
    const float du2x = u2x - u0x, du2y = u2y - u0y;
    const float det = du1x * du2y - du1y * du2x;
    if (!std::isfinite(det))
        return r;
    if (std::fabs(det) < kPipGsMinDet)
    {
        r.ok = true; // GS passthrough: bound the plain positions
        return r;
    }
    const float u0dx = u0x - 0.5f, u0dy = u0y - 0.5f;
    const float w1 = -(u0dx * du2y - u0dy * du2x) / det;
    const float w2 = -(-u0dx * du1y + u0dy * du1x) / det;
    const float w0 = 1.f - w1 - w2;
    if (!std::isfinite(w0) || !std::isfinite(w1) || !std::isfinite(w2))
        return r;
    if (std::fabs(w0) > kPipGsMaxCenterWeight || std::fabs(w1) > kPipGsMaxCenterWeight || std::fabs(w2) > kPipGsMaxCenterWeight)
        return r;
    r.ok = true;
    r.expand = true;
    r.w0 = w0;
    r.w1 = w1;
    r.w2 = w2;
    return r;
}
// Fix round 8 (J2) + round 9 (K2): expanded-bound vs passthrough-bound selection.
// At meshScale <= 1 the GS passes every triangle through unscaled
// (3dss_reticle.gs / susat likewise), so the plain-positions bound applies even when
// the expansion analysis failed; above 1 the caller passes a validated expansion. A
// non-positive or non-finite scale counts as passthrough: never an expansion the CPU
// verified. Above 1 the bound is the wider of the two: a passthrough triangle
// (near-zero UV determinant) still draws at its plain positions, which the expanded
// shape alone can underestimate.
inline float PipGsBoundRadius(float passR, float expE, float expD, float meshScale)
{
    if (!(meshScale > 1.f))
        return passR;
    return std::max(passR, expE + meshScale * expD);
}

// Fix round 9 (K1, Gershgorin tightening): upper bound on how much a bind-space
// radius widens in HUD-world units under a mesh-to-world matrix. The linear 3x3
// part (row-major m00..m22, no translation) stretches any distance by at most its
// largest singular value, i.e. sqrt of the largest eigenvalue of B = A'A. B is
// symmetric, so its spectral radius is bounded by the largest absolute row sum
// (Gershgorin circle theorem). This is exact (1.0) for rotations and s for uniform
// scale s, unlike the Frobenius norm (sqrt(3) at identity). Non-finite input
// yields a non-finite result (the caller falls back); a zero matrix yields 0.
inline float PipStretchBoundGershgorin(
    float m00, float m01, float m02, float m10, float m11, float m12, float m20, float m21, float m22)
{
    // B = A'A (symmetric): b_ij = dot of columns i and j of A.
    const float b00 = m00 * m00 + m10 * m10 + m20 * m20;
    const float b01 = m00 * m01 + m10 * m11 + m20 * m21;
    const float b02 = m00 * m02 + m10 * m12 + m20 * m22;
    const float b11 = m01 * m01 + m11 * m11 + m21 * m21;
    const float b12 = m01 * m02 + m11 * m12 + m21 * m22;
    const float b22 = m02 * m02 + m12 * m12 + m22 * m22;
    const float r0 = std::fabs(b00) + std::fabs(b01) + std::fabs(b02);
    const float r1 = std::fabs(b01) + std::fabs(b11) + std::fabs(b12);
    const float r2 = std::fabs(b02) + std::fabs(b12) + std::fabs(b22);
    return std::sqrt(std::max(r0, std::max(r1, r2)));
}

// A mesh lifetime identifies the fitted geometry. The texture selects its GS scale.
struct PipLensKey
{
    std::uint64_t meshId;
    bool susat;

    bool operator==(const PipLensKey& other) const { return meshId == other.meshId && susat == other.susat; }
};

// Fix round 9 (K2): a fit whose index traversal failed early bounds nothing at any
// scale. Its partial passR covered only the prefix walked so far, so even the
// S == 1 passthrough path must not use it: the mesh is formula-only.
inline bool PipLensFitUsable(bool discOk, bool traversed)
{
    return discOk && traversed;
}

// ---------------------------------------------------------------------------------------------
// PiP sun tight frustum (r_3dss_pip_opt_sun_frustum, render_phase_sun.cpp)
// The PiP sun cascades add tight-view caster-culling planes only when the opt is on, this
// is the PiP pass, the main-view sun maps are not shared, and item 1's tight path was
// actually taken this frame. Cascade fitting, chaining and snapping always keep the full
// rays; anything else keeps today's path entirely.
inline bool PipSunUseTightFrustum(bool optEnabled, bool renderingPip, bool shareSun, bool tightTaken)
{
    return optEnabled && renderingPip && !shareSun && tightTaken;
}

// compute_caster_model_fixed appends `cuboidPlanes` light-cuboid side planes after the view
// edge / near planes. The tight pass must add only the edge / near part: the cuboid planes of
// the throwaway tight cuboid bound a differently aligned box than the one the cascade is
// rendered with. Returns how many leading planes of `total` to keep (0 when the call returned
// early with no planes).
inline int PipSunTightExtraPlaneCount(int total, int cuboidPlanes)
{
    return total > cuboidPlanes ? total - cuboidPlanes : 0;
}

// The caster query frustum (CFrustum) holds `capacity` planes (FRUSTUM_MAXPLANES). The extra
// tight planes are appended only if they all fit next to the original ones; otherwise the
// extra cull is skipped entirely (today's behavior). Never a partial append.
inline bool PipSunCanAppendPlanes(int existing, int extra, int capacity)
{
    return extra > 0 && existing >= 0 && existing + extra <= capacity;
}

// ---------------------------------------------------------------------------------------------
// PiP HUD motion gate (r_3dss_pip_opt_lens_bounds, Weapon.cpp / player_hud.cpp)
// The tight lens bounds project the PREVIOUS frame's lens registration, so any HUD motion that
// starts this frame (bobbing, inertia, strafe/jump/lookout/crouch offsets, movement and script
// animation layers, z shift) is invisible to PipLensSetSteady on its first frame. The gate keeps
// the weapon "unsettled" (formula path) while the HUD moves relative to the camera, while the
// actor moves or changes movement state, and for kPipHudHoldFrames frames afterwards.
constexpr int kPipHudHoldFrames = 4;
// Per-frame HUD transform change (relative to the camera) that counts as motion. A rotation of
// 0.0008 rad moves a lens ~0.4 m from the weapon origin by ~0.3 mm; both limits stay well
// inside kPipLensPadUv at HUD distances.
constexpr float kPipHudMaxDeltaPos = 0.0003f; // metres
constexpr float kPipHudMaxDeltaRot = 0.0008f; // radians (max axis difference of the rotation)
// Actor speed (m/s) from which the actor counts as moving; the engine itself treats
// GetVelocityActual() < 0.2 as "not moving" (Actor_Movement.cpp).
constexpr float kPipActorMoveSpeed = 0.2f;

inline bool PipHudMotionExceeds(float deltaPos, float deltaRot)
{
    return !(deltaPos <= kPipHudMaxDeltaPos) || !(deltaRot <= kPipHudMaxDeltaRot); // NaN counts as motion
}
// Change between two rigid transforms stored as row-major 4x4 float blocks (Fmatrix layout: rows
// i, j, k, c; the 4th float of every row is padding and ignored). dPos and dRot are running
// maxima: the translation row difference (metres) and the largest basis row difference
// (max over i, j, k; radians for small angles). A NaN in either input makes the result NaN, and
// it stays NaN, so PipHudMotionExceeds reports motion. Used for the final weapon attachment
// transform and for every bone of the weapon model (bone-driven lens motion).
inline void PipTransformDelta(const float* a, const float* b, float& dPos, float& dRot)
{
    auto rowDiff = [a, b](int row) {
        const float dx = a[row * 4] - b[row * 4], dy = a[row * 4 + 1] - b[row * 4 + 1], dz = a[row * 4 + 2] - b[row * 4 + 2];
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    };
    auto accum = [](float& acc, float d) {
        if (std::isnan(acc) || std::isnan(d))
            acc = std::nanf("");
        else if (d > acc)
            acc = d;
    };
    accum(dPos, rowDiff(3));
    for (int row = 0; row < 3; ++row)
        accum(dRot, rowDiff(row));
}
// Per-frame hold-off counter: motion (or an unsettled weapon) re-arms it, quiet frames count it
// down. The weapon is settled for the lens bounds only when it reaches 0.
inline int PipHudHoldNext(int hold, bool motion)
{
    if (motion)
        return kPipHudHoldFrames;
    return hold > 0 ? hold - 1 : 0;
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
    // The support hand meets the weapon at this point of the closing motion.
    static constexpr float contact = .5f;

    bool menuReady() const { return opening && phase >= .8f; }
    bool closing() const { return !opening && phase < 1.f; }
    bool caught() const { return !closing() || phase >= contact; }

    // Return to a lowered stance, 0..1. It starts when the weapon has swung most of the way back, so the
    // toss, the fall and the catch stay visible and the path mirrors the opening from the same stance.
    // After a short tap there is little to swing back, so it starts sooner.
    float lowering() const
    {
        const float begin = .33f * std::clamp(start.turn, 0.f, 1.f);
        return closing() ? ease(phase, begin, begin + .55f) : 1.f;
    }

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

// ---------------------------------------------------------------------------------------------
// PiP bench (docs/optimization/P0_SPEC.md, "Statistics (P0a)")
// ---------------------------------------------------------------------------------------------

constexpr float kBenchStartDelayS  = 8.f;
constexpr float kBenchWarmupS      = 5.f;
constexpr float kBenchSegmentS     = 20.f;
constexpr float kBenchSettleS      = 1.f;
constexpr int   kBenchSegments     = 6;      // off,on,off,on,off,on
constexpr int   kBenchMaxRetries   = 2;
constexpr float kBenchMinAimedFrac  = 0.9f;
constexpr float kBenchAimK         = 0.999f;
constexpr float kBenchArmTimeoutS = 60.f;   // R3: arming wait (real seconds) for actor + 3D scope weapon

inline bool BenchSegmentPipOn(int seg) { return (seg % 2) != 0; } // seg odd -> true

// Aimed frame: Is3dssZoomed && (!pipOn || g_3dss_pip_aim_k >= 0.999f)
inline bool BenchFrameAimed(bool zoomed, bool pipOn, float aimK)
{
    return zoomed && (!pipOn || aimK >= kBenchAimK);
}

// R5 counted rule: a segment frame is counted only when the sequencer already counts it
// (in a segment, past the settle time, aimed per the render snapshot) AND the render snapshot
// matches the frame the delta measures (snapOk) AND the PiP pass actually ran iff the segment
// wants PiP on (pipRan == segPipOn) - cvar-toggle/transition frames are excluded this way.
inline bool BenchFrameCounted(bool sequencerCounted, bool snapOk, bool pipRan, bool segPipOn)
{
    return sequencerCounted && snapOk && (pipRan == segPipOn);
}

struct BenchStats
{
    size_t frames = 0;      // counted frames
    size_t discarded = 0;   // not counted (settle or not aimed)
    double avgFps = 0, low1Fps = 0, meanMs = 0, p95Ms = 0, p99Ms = 0, pipCpuMs = 0;
};

// Nearest-rank percentile, p in [0,100]; empty -> 0. Takes a copy (sorts it).
inline double BenchPercentile(std::vector<float> v, double p)
{
    if (v.empty())
        return 0.0;
    std::sort(v.begin(), v.end());
    if (p <= 0.0)
        return v.front();
    if (p >= 100.0)
        return v.back();
    const double rank = std::ceil(p / 100.0 * static_cast<double>(v.size())); // >= 1 for p > 0
    return v[static_cast<size_t>(rank) - 1];
}

// 1% low FPS: 1000 / mean of the slowest ceil(1% of n) frame times (at least 1 frame); empty -> 0.
inline double BenchLow1Fps(const std::vector<float>& frameMs)
{
    const size_t n = frameMs.size();
    if (n == 0)
        return 0.0;
    std::vector<float> v(frameMs);
    std::sort(v.begin(), v.end());
    size_t k = static_cast<size_t>(std::ceil(0.01 * static_cast<double>(n)));
    if (k < 1)
        k = 1;
    double sum = 0.0;
    for (size_t i = n - k; i < n; ++i)
        sum += v[i];
    const double meanMs = sum / static_cast<double>(k);
    return meanMs > 0.0 ? 1000.0 / meanMs : 0.0;
}

// frameMs and pipCpuMs are the counted frames only (same length); discarded is passed through.
inline BenchStats BenchComputeStats(const std::vector<float>& frameMs, const std::vector<float>& pipCpuMs, size_t discarded)
{
    BenchStats s;
    s.frames = frameMs.size();
    s.discarded = discarded;
    if (!frameMs.empty())
    {
        double sum = 0.0;
        for (float ms : frameMs)
            sum += ms;
        s.meanMs = sum / static_cast<double>(frameMs.size());
        if (sum > 0.0)
            s.avgFps = 1000.0 * static_cast<double>(frameMs.size()) / sum;
        s.low1Fps = BenchLow1Fps(frameMs);
        s.p95Ms = BenchPercentile(frameMs, 95.0);
        s.p99Ms = BenchPercentile(frameMs, 99.0);
    }
    if (!pipCpuMs.empty())
    {
        double sum = 0.0;
        for (float ms : pipCpuMs)
            sum += ms;
        s.pipCpuMs = sum / static_cast<double>(pipCpuMs.size());
    }
    return s;
}

// PiP cost and noise from per-segment means of valid segments. Returns false if there is no
// valid on or no valid off segment.
inline bool BenchCostAndNoise(const std::vector<double>& offSegMeans, const std::vector<double>& onSegMeans, double& costMs, double& noiseMs)
{
    if (offSegMeans.empty() || onSegMeans.empty())
        return false;
    auto meanOf = [](const std::vector<double>& v)
    {
        double s = 0.0;
        for (double x : v)
            s += x;
        return s / static_cast<double>(v.size());
    };
    auto rangeOf = [](const std::vector<double>& v)
    {
        const auto mm = std::minmax_element(v.begin(), v.end());
        return *mm.second - *mm.first; // one segment -> 0
    };
    costMs = meanOf(onSegMeans) - meanOf(offSegMeans);
    noiseMs = std::max(rangeOf(onSegMeans), rangeOf(offSegMeans));
    return true;
}

// R8: the summary "cost" row is valid only for a run that completed all kBenchSegments segments
// (not stopped/aborted) and has a valid segment on each side (kBenchSegments/2 of each).
inline bool BenchCostRowValid(bool runCompleted, size_t validOffSegments, size_t validOnSegments)
{
    return runCompleted && validOffSegments == static_cast<size_t>(kBenchSegments / 2) &&
           validOnSegments == static_cast<size_t>(kBenchSegments / 2);
}

// Sequencer: pure state machine; the engine feeds it dt and the aimed flag each frame.
// The frame crossing a stage boundary belongs to the stage it started in; the next frame
// starts the next stage at t = 0. WantsPip() looks through a pending transition, so it already
// reports the pip of the *next* segment on the first frame of that segment (R5: the bench
// applies the r_3dss_pip toggle on the first frame of the new segment, before its render).
enum class BenchStage { Idle, StartDelay, Warmup, Segment, Done };

struct BenchFrameInfo
{
    BenchStage stage;   // stage this frame belongs to
    int seg;            // -1 outside segments
    int attempt;        // 0..kBenchMaxRetries
    bool pipOn;         // desired r_3dss_pip for this frame
    bool counted;       // segment frame after settle and aimed
    float tInStageS;    // time since stage/segment start, before adding dt
};

struct BenchRenderSnapshot
{
    std::uint32_t frame = 0;
    bool pipCvar = false;
    bool zoomed = false;
    float aimK = 0.f;
    bool ran = false;
    float cpuMs = 0.f;
    float fov = 0.f;
    bool screenshot = false; // the render contained a bench screenshot; its frame time is excluded
};

class BenchSequencer
{
public:
    void Start() // -> StartDelay, all counters reset
    {
        stage_ = BenchStage::StartDelay;
        tInStage_ = 0.0;
        seg_ = 0;
        attempt_ = 0;
        postSettle_ = 0;
        aimedPostSettle_ = 0;
        pendingTransition_ = false;
        segmentEnded_ = false;
        lastSeg_ = -1;
        lastAttempt_ = 0;
        lastValid_ = false;
        lastWillRepeat_ = false;
    }

    BenchFrameInfo Update(float dtS, bool aimed)
    {
        if (pendingTransition_)
        {
            pendingTransition_ = false;
            segmentEnded_ = false;
            advance_();
        }

        BenchFrameInfo info;
        info.stage = stage_;
        info.tInStageS = static_cast<float>(tInStage_);
        info.seg = -1;
        info.attempt = 0;
        info.pipOn = false;
        info.counted = false;
        if (stage_ == BenchStage::Segment)
        {
            info.seg = seg_;
            info.attempt = attempt_;
            info.pipOn = BenchSegmentPipOn(seg_);
            if (tInStage_ >= kBenchSettleS) // post-settle frame
            {
                ++postSettle_;
                if (aimed)
                    ++aimedPostSettle_;
                info.counted = aimed;
            }
        }

        tInStage_ += dtS;
        if (stage_ != BenchStage::Idle && stage_ != BenchStage::Done && tInStage_ >= stageDuration_())
        {
            if (stage_ == BenchStage::Segment)
            {
                const double frac = postSettle_ > 0 ? static_cast<double>(aimedPostSettle_) / static_cast<double>(postSettle_) : 0.0;
                lastSeg_ = seg_;
                lastAttempt_ = attempt_;
                lastValid_ = frac >= kBenchMinAimedFrac;
                lastWillRepeat_ = !lastValid_ && attempt_ < kBenchMaxRetries;
                segmentEnded_ = true;
            }
            pendingTransition_ = true; // takes effect on the next Update
        }
        return info;
    }

    BenchStage stage() const { return stage_; }
    bool segmentEnded() const { return segmentEnded_; } // a segment finished on the last Update
    int lastSegment() const { return lastSeg_; }
    int lastAttempt() const { return lastAttempt_; }
    bool lastSegmentValid() const { return lastValid_; }
    bool lastSegmentWillRepeat() const { return lastWillRepeat_; }

    // State that will be reported by the next Update. A pending transition is previewed
    // because that is the state of the render occurring after the current callback.
    BenchFrameInfo NextFrameInfo() const
    {
        BenchStage stage = stage_;
        int seg = seg_;
        int attempt = attempt_;
        double tInStage = tInStage_;
        if (pendingTransition_)
        {
            nextStage_(stage, seg);
            attempt = stage == BenchStage::Segment && stage_ == BenchStage::Segment
                ? (lastWillRepeat_ ? attempt_ + 1 : 0)
                : 0;
            tInStage = 0.0;
        }

        BenchFrameInfo info;
        info.stage = stage;
        info.seg = stage == BenchStage::Segment ? seg : -1;
        info.attempt = attempt;
        info.pipOn = stage == BenchStage::Segment && BenchSegmentPipOn(seg);
        info.counted = false;
        info.tInStageS = static_cast<float>(tInStage);
        return info;
    }

    // desired r_3dss_pip for the frame the last/next Update reports: when a stage transition is
    // pending (the previous Update crossed a boundary), the next Update starts the next stage,
    // so report that stage's pip. Warm-up -> true; segment -> its pip; otherwise unchanged
    // (Idle/StartDelay/Done -> returns false).
    bool WantsPip(bool& pipOn) const
    {
        BenchStage s = stage_;
        int seg = seg_;
        if (pendingTransition_)
            nextStage_(s, seg);
        if (s == BenchStage::Warmup)
        {
            pipOn = true;
            return true;
        }
        if (s == BenchStage::Segment)
        {
            pipOn = BenchSegmentPipOn(seg);
            return true;
        }
        return false;
    }

private:
    double stageDuration_() const
    {
        switch (stage_)
        {
        case BenchStage::StartDelay: return kBenchStartDelayS;
        case BenchStage::Warmup:     return kBenchWarmupS;
        case BenchStage::Segment:    return kBenchSegmentS;
        default:                     return 0.0;
        }
    }

    // The stage/segment the next Update starts (stage_ itself when no transition is pending;
    // a repeat keeps the same segment, only the attempt counter grows).
    void nextStage_(BenchStage& s, int& seg) const
    {
        s = stage_;
        seg = seg_;
        switch (stage_)
        {
        case BenchStage::StartDelay: s = BenchStage::Warmup; break;
        case BenchStage::Warmup:     s = BenchStage::Segment; seg = 0; break;
        case BenchStage::Segment:
            if (!lastWillRepeat_ && seg_ + 1 < kBenchSegments)
                ++seg; // s stays Segment
            else if (!lastWillRepeat_)
                s = BenchStage::Done;
            // lastWillRepeat_: same stage and segment (repeat)
            break;
        default:
            break;
        }
    }

    void advance_()
    {
        tInStage_ = 0.0;
        BenchStage s;
        int seg;
        nextStage_(s, seg);
        if (s == BenchStage::Segment)
        {
            if (stage_ == BenchStage::Segment && lastWillRepeat_)
                ++attempt_;  // repeat the same segment
            else
                attempt_ = 0; // enter the first or advance to the next segment
            resetSegmentCounters_();
        }
        stage_ = s;
        seg_ = seg;
    }

    void resetSegmentCounters_()
    {
        postSettle_ = 0;
        aimedPostSettle_ = 0;
    }

    BenchStage stage_ = BenchStage::Idle;
    double tInStage_ = 0.0;
    int seg_ = 0;
    int attempt_ = 0;
    size_t postSettle_ = 0;
    size_t aimedPostSettle_ = 0;
    bool pendingTransition_ = false;
    bool segmentEnded_ = false;
    int lastSeg_ = -1;
    int lastAttempt_ = 0;
    bool lastValid_ = false;
    bool lastWillRepeat_ = false;
};

struct BenchFrameRow
{
    BenchFrameInfo frame{};
    float frameMs = 0.f;
    bool aimed = false;
    bool counted = false;
    bool snapOk = false;
    bool pipRan = false;
    float pipCpuMs = 0.f;
    float pipFov = 0.f;
    float aimK = 0.f;
};

struct BenchDriverUpdate
{
    bool hasRow = false;
    BenchFrameRow row;
    BenchFrameInfo next{};
    bool setPip = false;
    bool pipOn = false;
};

// Pairs callback F's real delta and frame F-1 snapshot with the render state chosen at
// callback F-1. The returned next state/toggle is for render F, after this pairing completes.
class BenchFrameDriver
{
public:
    void Start()
    {
        seq_.Start();
        pendingFrame_ = seq_.NextFrameInfo();
        completed_ = false;
    }

    BenchDriverUpdate Update(float dtS, std::uint32_t measuredFrame, const BenchRenderSnapshot& snap)
    {
        const BenchFrameInfo renderFrame = pendingFrame_;
        const bool aimed = BenchFrameAimed(snap.zoomed, snap.pipCvar, snap.aimK);
        const bool snapOk = snap.frame == measuredFrame;
        const bool qualityOk = snapOk && aimed &&
            snap.ran == (renderFrame.stage == BenchStage::Segment && renderFrame.pipOn);

        const BenchFrameInfo finished = seq_.Update(dtS, qualityOk);
        // qualityOk above keeps the screenshot frame aimed for validity; only its frame time is
        // excluded from the statistics.
        const bool counted = finished.counted && !snap.screenshot;
        BenchDriverUpdate out;
        out.hasRow = finished.stage == BenchStage::Segment;
        if (out.hasRow)
        {
            out.row.frame = renderFrame;
            out.row.frame.counted = counted;
            out.row.frameMs = dtS * 1000.f;
            out.row.aimed = aimed;
            out.row.counted = counted;
            out.row.snapOk = snapOk;
            out.row.pipRan = snap.ran;
            out.row.pipCpuMs = snapOk ? snap.cpuMs : 0.f;
            out.row.pipFov = snap.fov;
            out.row.aimK = snap.aimK;
        }

        pendingFrame_ = seq_.NextFrameInfo();
        out.next = pendingFrame_;
        out.setPip = seq_.WantsPip(out.pipOn);
        if (seq_.segmentEnded() && !seq_.lastSegmentWillRepeat() && pendingFrame_.stage == BenchStage::Done)
            completed_ = true;
        return out;
    }

    BenchStage stage() const { return pendingFrame_.stage; }
    const BenchFrameInfo& nextFrame() const { return pendingFrame_; }
    bool completed() const { return completed_; }
    bool segmentEnded() const { return seq_.segmentEnded(); }
    int lastSegment() const { return seq_.lastSegment(); }
    int lastAttempt() const { return seq_.lastAttempt(); }
    bool lastSegmentValid() const { return seq_.lastSegmentValid(); }
    bool lastSegmentWillRepeat() const { return seq_.lastSegmentWillRepeat(); }
    bool WantsPip(bool& pipOn) const { return seq_.WantsPip(pipOn); }

private:
    BenchSequencer seq_;
    BenchFrameInfo pendingFrame_{};
    bool completed_ = false;
};

// Formatting helpers (pure, used for the CSV and log lines).
inline std::string BenchFrameCsvHeader() // "seg,attempt,pip,t_ms,frame_ms,pip_cpu_ms,aimed,counted,pip_fov,aim_k,snap_ok,pip_ran"
{
    return "seg,attempt,pip,t_ms,frame_ms,pip_cpu_ms,aimed,counted,pip_fov,aim_k,snap_ok,pip_ran";
}

inline std::string BenchSummaryCsvHeader() // "tag,row,pip,frames,discarded,valid,avg_fps,low1_fps,mean_ms,p95_ms,p99_ms,pip_cpu_ms"
{
    return "tag,row,pip,frames,discarded,valid,avg_fps,low1_fps,mean_ms,p95_ms,p99_ms,pip_cpu_ms";
}

inline std::string BenchFormatF4(double v) // floats with 4 decimals
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.4f", v);
    return buf;
}

inline std::string BenchSummaryCsvRow(const std::string& tag, const std::string& row, int pip, const BenchStats& s, bool valid)
{
    return tag + "," + row + "," + std::to_string(pip) + "," + std::to_string(s.frames) + "," + std::to_string(s.discarded) + "," + (valid ? "1" : "0") + "," +
           BenchFormatF4(s.avgFps) + "," + BenchFormatF4(s.low1Fps) + "," + BenchFormatF4(s.meanMs) + "," + BenchFormatF4(s.p95Ms) + "," + BenchFormatF4(s.p99Ms) + "," +
           BenchFormatF4(s.pipCpuMs);
}

inline bool BenchTagValid(const std::string& tag) // [A-Za-z0-9_-]{1,32}
{
    if (tag.empty() || tag.size() > 32)
        return false;
    for (char ch : tag)
    {
        const bool ok = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
        if (!ok)
            return false;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------
// PiP bench replay mode (issue #10, step 3): "pip_bench replay" as a leading cmd line of an
// ImmersionReplay .imr script. The replay owns input and timing; the script's markers delimit
// the measured segments:
//   marker seg:<name>   starts segment <name> ([A-Za-z0-9_-]{1,32}) on this frame, closing the open one
//   marker seg_end      closes the open segment on this frame
// Every other marker is only copied to the "marker" column. Frames outside a segment, flash
// frames and frames without a matching render snapshot are written but never counted.
// ---------------------------------------------------------------------------------------------

// Bench tag for a replay: the script's file stem with every character outside the tag alphabet
// replaced by '_', cut to 32 characters; "replay" when nothing is left.
inline std::string BenchReplayTagFromStem(const std::string& stem)
{
    std::string tag;
    for (char ch : stem)
    {
        const bool ok = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
        tag += ok ? ch : '_';
        if (tag.size() == 32)
            break;
    }
    return tag.empty() ? std::string("replay") : tag;
}

// Bench CSV beside the replay CSV: foo.csv -> foo.bench.csv (a path without ".csv" gets the suffix appended).
inline std::string BenchReplayCsvPath(const std::string& replayCsvPath)
{
    std::string base = replayCsvPath;
    if (base.size() >= 4)
    {
        const std::string tail = base.substr(base.size() - 4);
        if ((tail[0] == '.') && (tail[1] == 'c' || tail[1] == 'C') && (tail[2] == 's' || tail[2] == 'S') &&
            (tail[3] == 'v' || tail[3] == 'V'))
            base.resize(base.size() - 4);
    }
    return base + ".bench.csv";
}

enum class BenchSegMarkerKind { None, Begin, End, Invalid };

// Classifies one marker label; `name` receives the segment name for Begin (cleared otherwise).
inline BenchSegMarkerKind BenchParseSegmentMarker(const std::string& label, std::string& name)
{
    name.clear();
    if (label == "seg_end")
        return BenchSegMarkerKind::End;
    if (label.compare(0, 4, "seg:") != 0)
        return BenchSegMarkerKind::None;
    const std::string n = label.substr(4);
    if (!BenchTagValid(n))
        return BenchSegMarkerKind::Invalid;
    name = n;
    return BenchSegMarkerKind::Begin;
}

// A replay-mode frame is counted only inside a segment, while the replay is delivering a real
// (non-flash) frame, when the render snapshot belongs to the measured frame and the delta is usable.
inline bool BenchReplayFrameCounted(bool inSegment, bool replayActive, bool flash, bool snapOk, bool dtValid)
{
    return inSegment && replayActive && !flash && snapOk && dtValid;
}

// State of the replay frame that is about to be rendered, read in the seqFrame callback.
struct BenchReplayFrameState
{
    bool active = false;             // the replay is delivering this frame (not paused, not idle)
    bool flash = false;              // sync flash frame
    int playFrame = -1;              // 0-based index among non-flash frames, -1 for flash frames
    std::uint32_t replayFrame = 0;   // replay CSV "frame" column
};

struct BenchReplayRow
{
    int seg = -1;                    // segment index in marker order, -1 outside segments
    int attempt = 0;                 // always 0 (no repeats in replay mode)
    bool pip = false;                // r_3dss_pip in the measured render's snapshot (false without a snapshot)
    float tMs = 0.f;                 // ms since segment start (segment rows) or since replay start (other rows)
    float frameMs = 0.f;             // real, unsmoothed frame time of the measured render
    float pipCpuMs = 0.f;
    bool aimed = false;
    bool counted = false;
    float pipFov = 0.f;
    float aimK = 0.f;
    bool snapOk = false;
    bool pipRan = false;
    std::uint32_t replayFrame = 0;
    int playFrame = -1;
    std::string segName;
    std::string marker;              // markers processed on this frame, joined with '+'
    bool flash = false;
    bool zoomed = false;
    bool lastSample = false;         // dt measured at the end of the final present, not at the next frame
};

inline std::string BenchReplayCsvHeader()
{
    return BenchFrameCsvHeader() + ",replay_frame,play_frame,seg_name,marker,flash,zoomed,last_sample";
}

inline std::string BenchCsvField(const std::string& text)
{
    if (text.find_first_of(",\"\r\n") == std::string::npos)
        return text;
    std::string out = "\"";
    for (char ch : text)
    {
        if (ch == '"')
            out += '"';
        out += ch;
    }
    return out + "\"";
}

// First 12 columns are exactly BenchFrameCsvHeader(); the rest are replay-mode extras.
inline std::string BenchReplayCsvRow(const BenchReplayRow& r)
{
    return std::to_string(r.seg) + "," + std::to_string(r.attempt) + "," + (r.pip ? "1" : "0") + "," +
           BenchFormatF4(r.tMs) + "," + BenchFormatF4(r.frameMs) + "," + BenchFormatF4(r.pipCpuMs) + "," +
           (r.aimed ? "1" : "0") + "," + (r.counted ? "1" : "0") + "," + BenchFormatF4(r.pipFov) + "," +
           BenchFormatF4(r.aimK) + "," + (r.snapOk ? "1" : "0") + "," + (r.pipRan ? "1" : "0") + "," +
           std::to_string(r.replayFrame) + "," + std::to_string(r.playFrame) + "," + BenchCsvField(r.segName) + "," +
           BenchCsvField(r.marker) + "," + (r.flash ? "1" : "0") + "," + (r.zoomed ? "1" : "0") + "," +
           (r.lastSample ? "1" : "0");
}

struct BenchReplaySegment
{
    std::string name;
    std::vector<float> frameMs;      // counted frames only
    std::vector<float> pipCpuMs;     // same frames
    size_t discarded = 0;            // rows inside the segment that were not counted
    size_t aimedFrames = 0;          // counted frames that were aimed
    size_t pipRanFrames = 0;         // counted frames in which the PiP pass ran
    double elapsedMs = 0.0;          // real time of the rows consumed so far (segment-relative t_ms)
};

// Pure replay-mode recorder. Attribution follows the static bench's frame pairing: at callback F
// (Device.fTimeDeltaReal / g_pip_bench_snap describe render F-1) the row for F-1 is built from the
// attribution captured at callback F-1, then the state of the replay frame rendered next is captured.
// Markers must be reported (OnMarker) while the replay processes frame F, i.e. before callback F.
class BenchReplayRecorder
{
public:
    struct Step
    {
        bool hasRow = false;
        BenchReplayRow row;
    };

    void Start() { *this = BenchReplayRecorder{}; }

    BenchSegMarkerKind OnMarker(const std::string& label)
    {
        std::string name;
        const BenchSegMarkerKind kind = BenchParseSegmentMarker(label, name);
        if (kind == BenchSegMarkerKind::Begin)
        {
            BenchReplaySegment s;
            s.name = name;
            segments_.push_back(std::move(s));
            current_ = static_cast<int>(segments_.size()) - 1;
        }
        else if (kind == BenchSegMarkerKind::End)
            current_ = -1;
        if (!markerText_.empty())
            markerText_ += '+';
        markerText_ += label;
        return kind;
    }

    // dtS/measuredFrame/snap: the previous render. cur: the replay frame that renders next.
    Step OnCallback(float dtS, std::uint32_t measuredFrame, const BenchRenderSnapshot& snap, const BenchReplayFrameState& cur)
    {
        Step step = consume_(dtS, measuredFrame, snap, false);
        pending_.valid = true;
        pending_.active = cur.active;
        pending_.flash = cur.flash;
        pending_.playFrame = cur.playFrame;
        pending_.replayFrame = cur.replayFrame;
        pending_.seg = cur.active && !cur.flash ? current_ : -1;
        pending_.segName = pending_.seg >= 0 ? segments_[static_cast<size_t>(pending_.seg)].name : std::string();
        pending_.marker = markerText_;
        markerText_.clear();
        return step;
    }

    // The last rendered frame (replay finishing): dtS is measured at the end of its present,
    // snap/renderedFrame are that frame's own. Consumes the pending attribution.
    Step OnLastFrame(float dtS, std::uint32_t renderedFrame, const BenchRenderSnapshot& snap)
    {
        return consume_(dtS, renderedFrame, snap, true);
    }

    const std::vector<BenchReplaySegment>& segments() const { return segments_; }
    size_t rows() const { return rows_; }
    size_t countedRows() const { return countedRows_; }
    bool hasPending() const { return pending_.valid; }

private:
    struct Pending
    {
        bool valid = false;
        bool active = false;
        bool flash = false;
        int seg = -1;
        int playFrame = -1;
        std::uint32_t replayFrame = 0;
        std::string segName;
        std::string marker;
    };

    Step consume_(float dtS, std::uint32_t renderedFrame, const BenchRenderSnapshot& snap, bool last)
    {
        Step step;
        if (!pending_.valid)
            return step;
        const Pending p = pending_;
        pending_.valid = false;

        const bool snapOk = snap.frame == renderedFrame;
        const bool dtValid = std::isfinite(dtS) && dtS > 0.f;
        const float ms = dtValid ? dtS * 1000.f : 0.f;
        const bool counted = BenchReplayFrameCounted(p.seg >= 0, p.active, p.flash, snapOk, dtValid);

        BenchReplayRow& r = step.row;
        step.hasRow = true;
        r.seg = p.seg;
        r.segName = p.segName;
        r.marker = p.marker;
        r.replayFrame = p.replayFrame;
        r.playFrame = p.playFrame;
        r.flash = p.flash;
        r.frameMs = ms;
        r.snapOk = snapOk;
        // A snapshot written by another frame says nothing about this one: report it as absent.
        if (snapOk)
        {
            r.pip = snap.pipCvar;
            r.zoomed = snap.zoomed;
            r.aimed = BenchFrameAimed(snap.zoomed, snap.pipCvar, snap.aimK);
            r.aimK = snap.aimK;
            r.pipRan = snap.ran;
            r.pipCpuMs = snap.cpuMs;
            r.pipFov = snap.fov;
        }
        r.counted = counted;
        r.lastSample = last;
        r.tMs = static_cast<float>(p.seg >= 0 ? segments_[static_cast<size_t>(p.seg)].elapsedMs : totalMs_);

        if (dtValid)
        {
            totalMs_ += ms;
            if (p.seg >= 0)
                segments_[static_cast<size_t>(p.seg)].elapsedMs += ms;
        }
        if (p.seg >= 0)
        {
            BenchReplaySegment& s = segments_[static_cast<size_t>(p.seg)];
            if (counted)
            {
                s.frameMs.push_back(ms);
                s.pipCpuMs.push_back(r.pipCpuMs);
                if (r.aimed)
                    ++s.aimedFrames;
                if (r.pipRan)
                    ++s.pipRanFrames;
            }
            else
                ++s.discarded;
        }
        ++rows_;
        if (counted)
            ++countedRows_;
        return step;
    }

    std::vector<BenchReplaySegment> segments_;
    int current_ = -1;
    std::string markerText_;
    Pending pending_;
    double totalMs_ = 0.0;
    size_t rows_ = 0;
    size_t countedRows_ = 0;
};
// ---------------------------------------------------------------------------------------------
// PiP omni-face culling (r_3dss_pip_opt_light_faces, render_lights_shadowed)
// ---------------------------------------------------------------------------------------------
// A shadowed POINT light is exported as 6 OMNIPART faces. Face f shades exactly the pixels
// covered by its drawn volume: the light sphere (radius = range) clipped to the face's own
// 90-degree pyramid (the du_sphere_part geometry, drawn per face with that face's shadow
// matrix, so there is no cross-face sampling). A face whose volume cannot cover a PiP pixel
// is skipped before atlas packing: no slot, no shadow map and no accumulation draw, so no
// stale data from an earlier frame or the main pass can be sampled through it.
struct PipOmniFaceBound
{
    float cx = 0.f, cy = 0.f, cz = 0.f; // light pos + face dir * range / 2
    float r = 0.f; // covers the whole pyramid cap: kPipOmniFaceBoundR * range
};
// Max distance from the bound center to any volume point: the pyramid corners
// (|R*(1,1,1)/sqrt(3) - (0,0,R/2)| = R*sqrt(2/3 + (1/sqrt(3)-1/2)^2) ~= 0.8202*R).
// Apex and cap center are R/2 away, edge midpoints ~0.766*R; the extra 0.001 covers float error.
constexpr float kPipOmniFaceBoundR = 0.821f;

// Conservative bound of one face volume from light position, face direction and range.
// The direction is normalized defensively (the engine stores a unit vector); a zero vector
// falls back to +Z. The caller keeps the face on degenerate input (see PipBoundMayBeVisible).
inline PipOmniFaceBound PipOmniFaceBoundFromDir(
    float px, float py, float pz, float dx, float dy, float dz, float range)
{
    float len = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (!(len > 1e-6f))
    {
        dx = 0.f;
        dy = 0.f;
        dz = 1.f;
        len = 1.f;
    }
    const float h = range * 0.5f / len;
    PipOmniFaceBound b;
    b.cx = px + dx * h;
    b.cy = py + dy * h;
    b.cz = pz + dz * h;
    b.r = range * kPipOmniFaceBoundR;
    return b;
}

// One frustum plane in CFrustum convention: outside where a*x + b*y + c*z + d > 0
// (mirrors CFrustum::testSphere_dirty, whose planes CreateFromMatrix normalizes).
struct PipFrustumPlane
{
    float a = 0.f, b = 0.f, c = 0.f, d = 0.f;
};

// Cull tangent for one axis of the PiP light-face frustum: the farthest scissor edge in
// NDC (0..1), expanded by a relative plus an absolute margin (the sampled margin: shadow
// texel footprint and the few extra pixels ApplyPipScissorScaled draws), clamped to the
// full PiP frustum edge, times the actual PiP projection tangent for that axis.
inline float PipScissorCullTan(float ndcEdge, float projTan, float marginFrac, float marginAbs)
{
    float e = ndcEdge * (1.f + marginFrac) + marginAbs;
    e = e > 1.f ? 1.f : e;
    return e * projTan;
}

// True when the bound may cover a pixel inside the frustum: only false when fully outside
// one plane. Degenerate input (empty frustum, non-positive radius, non-finite distance)
// keeps the face: never wrongly reject.
inline bool PipBoundMayBeVisible(const PipOmniFaceBound& b, const PipFrustumPlane* planes, int planeCount)
{
    if (!planes || planeCount <= 0 || !(b.r > 0.f))
        return true;
    for (int i = 0; i < planeCount; ++i)
    {
        const float dist =
            planes[i].a * b.cx + planes[i].b * b.cy + planes[i].c * b.cz + planes[i].d;
        if (!std::isfinite(dist))
            return true;
        if (dist > b.r)
            return false;
    }
    return true;
}

// View-space metres. A single rigid transform carries both wrists, the weapon
// anchor and the ocular. The same basis is consumed by the HUD and CPU tests.
struct StockPoint
{
    float x{}, y{}, z{};
    StockPoint operator+(StockPoint q) const { return {x+q.x,y+q.y,z+q.z}; }
    StockPoint operator-(StockPoint q) const { return {x-q.x,y-q.y,z-q.z}; }
    StockPoint operator*(float s) const { return {x*s,y*s,z*s}; }
    float Dot(StockPoint q) const { return x*q.x+y*q.y+z*q.z; }
    float Length() const { return std::sqrt(Dot(*this)); }
};

struct StockFrame
{
    StockPoint i{1,0,0}, j{0,1,0}, k{0,0,1}, c{};
    StockPoint Rotate(StockPoint p) const { return i*p.x+j*p.y+k*p.z; }
    StockPoint Move(StockPoint p) const { return Rotate(p)+c; }
};

// Bank about the line of support first. Swing the assembly about the
// shoulder in the horizontal and vertical planes of the displayed view.
inline StockFrame StockArc(StockPoint shoulder, StockPoint front, StockPoint travel,
                           float yaw, float pitch, float roll)
{
    StockFrame frame;
    const auto offset = front-shoulder;
    const float span = offset.Length();
    if (!(span > .001f) || !std::isfinite(span)) return frame;
    const auto n = offset*(1.f/span);
    const float cy = std::cos(yaw), sy = std::sin(yaw);
    const float cp = std::cos(pitch), sp = std::sin(pitch);
    const float cr = std::cos(roll), sr = std::sin(roll);
    const auto turn = [&](StockPoint p) {
        const StockPoint cross{n.y*p.z-n.z*p.y,n.z*p.x-n.x*p.z,n.x*p.y-n.y*p.x};
        const auto v = p*cr+cross*sr+n*((1.f-cr)*n.Dot(p));
        const float z = v.y*sp+v.z*cp;
        return StockPoint{v.x*cy+z*sy,v.y*cp-v.z*sp,z*cy-v.x*sy};
    };
    frame.i = turn({1,0,0});
    frame.j = turn({0,1,0});
    frame.k = turn({0,0,1});
    frame.c = shoulder-frame.Rotate(shoulder)+travel;
    return frame;
}

// Apply the new angular motion *after* the unmodified gait/recoil pose.
// The instantaneous centre is the point carried by the base, not the wrist.
struct SupportedStock
{
    StockFrame base{}, swing{}, rifle{};
    StockPoint seat{};
};

inline SupportedStock SeatStock(const StockFrame& base, StockPoint shoulder, StockPoint front,
                                float yaw, float pitch, float roll)
{
    const auto seat = base.Move(shoulder);
    const auto swing = StockArc(seat,base.Move(front),{},yaw,pitch,roll);
    const StockFrame rifle{swing.Rotate(base.i),swing.Rotate(base.j),swing.Rotate(base.k),swing.Move(base.c)};
    return {base,swing,rifle,seat};
}

// Follow a point just behind the rear grip. Retain all three components:
// ignoring depth lets an off-axis shoulder drive the grip up and down in
// perspective even during pure yaw. Bound travel on unusual skeletons.
inline StockPoint FollowStock(const StockFrame& swing, StockPoint wrist)
{
    wrist.z -= (std::clamp)(.20f*wrist.z,.012f,.030f);
    const auto follow = swing.Move(wrist)-wrist;
    const float d = follow.Length();
    const float k = d > .014f ? (.014f+.008f*std::tanh((d-.014f)/.008f))/d : 1.f;
    return follow*k;
}

// Move the outer end of the clavicle towards the wrist without lengthening
// it. The arm solver can still translate the whole girdle if reach runs out.
inline StockPoint ClavicleTip(StockPoint root, StockPoint tip, StockPoint wristDelta, float share)
{
    const auto bone = tip-root;
    const float length = bone.Length();
    const auto goal = bone+wristDelta*share;
    const float distance = goal.Length();
    if (!(length > .001f && distance > .001f)) return tip;
    return root+goal*(length/distance);
}

// Smoothstepped inspect-pose fade from ADS zoom factor: 1 at hip-fire (zoom 0), 0 at full zoom.
inline float InspectPoseZoomFade(float zoomFactor)
{
    const float z = std::clamp(zoomFactor, 0.f, 1.f);
    const float s = z * z * (3.f - 2.f * z);
    return 1.f - s;
}

// The inspect pose belongs to the hip. It gives way to ADS and canted aim. zoom is the gameplay aim
// ramp, mount the visible approach of the scoped and iron rigs.
inline float InspectPoseFade(float zoom, float mount, float cant)
{
    return InspectPoseZoomFade((std::max)(zoom, mount)) * (1.f - std::clamp(cant, 0.f, 1.f));
}

// Share of the inspect pose on a weapon that comes from, or goes back to, the lowered stance.
// Opening: the pose grows while the weapon rises. Closing: the motion ends at zero by itself, so it plays
// in full. Fading it there as well cut the whole return down to a quick drop.
struct InspectStance
{
    float weight{1.f}, rest{};
    bool opening{}, idle{true};

    void Step(const InspectMotion& motion, float lowered, float dt)
    {
        const float rule = motion.opening ? 1.f - std::clamp(lowered, 0.f, 1.f) : 1.f;
        if (motion.opening != opening)
        {
            opening = motion.opening;
            // Carry the displayed share through a reversal. At rest there is no pose to keep continuous.
            rest = idle ? 0.f : weight - rule;
        }
        else
            rest *= std::exp(-10.f * (std::max)(0.f, dt));
        idle = !motion.opening && !motion.closing();
        if (idle) rest = 0.f;
        weight = std::clamp(rule + rest, 0.f, 1.f);
    }
};

// Q = T * M * T^-1 in world space, from pre-pose transform T and local pose matrix M.
// Generic on a matrix type providing identity(), invert() and mul(A, B).
template <class Mat>
Mat ConjugateByTransform(const Mat& T, const Mat& M)
{
    Mat t_inv, tmp, q;
    t_inv.invert(T);
    tmp.mul(M, t_inv);
    q.mul(T, tmp);
    return q;
}

// Removes an outer pose tag Q and then an outer sway tag W: clean = W^-1 * Q^-1 * item,
// using identity for whichever tag is absent. Travels with the transform's tags, never live state.
template <class Mat>
Mat UnapplyWorldTags(const Mat& itemTransform, const Mat& swayWorld, bool hasSway, const Mat& poseWorld, bool hasPose)
{
    Mat identity;
    identity.identity();
    const Mat& S = hasSway ? swayWorld : identity;
    const Mat& Q = hasPose ? poseWorld : identity;
    Mat s_inv, q_inv, unposed, clean;
    s_inv.invert(S);
    q_inv.invert(Q);
    unposed.mul(q_inv, itemTransform);
    clean.mul(s_inv, unposed);
    return clean;
}

// Records a world-space motion D applied outside everything already tagged: D * Q * W * clean.
// UnapplyWorldTags undoes Q before W, so with a pose present D cannot be stored in the sway tag
// alone (these transforms do not commute). Express both tags in the moved frame instead:
// W' = D * W and Q' = D * Q * D^-1, hence W'^-1 * Q'^-1 * (D * Q * W * clean) = clean.
template <class Mat>
void TagOuterMotion(const Mat& motion, Mat& swayWorld, bool& hasSway, Mat& poseWorld, bool hasPose)
{
    if (hasSway)
    {
        const Mat sway = swayWorld;
        swayWorld.mul(motion, sway);
    }
    else
        swayWorld = motion;
    hasSway = true;
    if (hasPose)
        poseWorld = ConjugateByTransform(motion, poseWorld);
}
} // namespace pipdlssg
