#pragma once
// Portable scope lens geometry, mask and composite contract (N8 M1 1G).
// Self-contained (C++ standard library only). Models the measured R4/GA
// lens path: the scope view (level_pip.h) is composited into the main image
// by the 3DSS reticle/lens pass, which runs after temporal upscaling on the
// display-sized postprocess target with no depth bound
// (ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:398-414;
// scene depth is render-sized and cannot be bound there, :402-403). PiP
// bullets are drawn into that same target immediately before the lens
// (:382-396), so bullets are part of the lens-side input here, not of the
// scene. Measured tonemap placement (Grok audit of the R4/GA path): the
// scope picture is tonemapped once in its own PiP combine
// (combine_tonemap into rt_Generic_combine_scope,
// r4_rendertarget_phase_combine.cpp:249-291,316-328), and the lens pass
// composites it display-referred over the already-tonemapped main image;
// the lens shader's local tonemap() touches reticle/dirt layers and the
// thermal image only, never the scope picture again
// (3dss_reticle.ps:467-476,998-1005). A shared blend_soft remap follows
// over lens and surround together (combine_2_naa.ps:64-81). So both
// inputs to composite() below are display-referred, and running a second
// tone curve on the lens input alone — the double-tonemap failure —
// darkens only the glass. Grading (level_grade.h) still runs once.

#include <cmath>
#include <cstdint>
#include <string>

namespace level_lens {

// Lens circle in normalised display coordinates (x right, y down, both
// nominally 0..1). The centre moves with parallax/aim shift and the radius
// with zoom, so geometry is recomputed per frame, never cached across a
// zoom change.
struct Circle {
    float centerX = 0.5f;
    float centerY = 0.5f;
    float radius = 0.25f; // in units of image height, aspect-corrected by caller
    float feather = 0.01f; // soft edge width, same units
};

// Per-view lens packet carried across the bridge (Rest-of-M1): the
// producer fills the final circle for this frame's PiP view (projected
// lens discs, scissor-rect fallback), so the GPU composite never has
// to guess aim/zoom. Inactive means no lens composite this frame.
struct Packet {
    bool active = false;
    Circle circle{};
    float eyecupShade = 1.f;
};

inline bool validCircle(const Circle& c) {
    return std::isfinite(c.centerX) && std::isfinite(c.centerY) &&
           std::isfinite(c.radius) && c.radius > 0.f &&
           std::isfinite(c.feather) && c.feather >= 0.f;
}

inline bool validPacket(const Packet& p) {
    return validCircle(p.circle) && std::isfinite(p.eyecupShade) &&
           p.eyecupShade >= 0.f && p.eyecupShade <= 1.f;
}

// Coverage of the lens at one normalised position: 1 well inside the
// circle, 0 well outside, smooth across the feather band. Aspect is the
// caller's job: pass positions already corrected so the circle is round.
inline float maskAt(const Circle& c, float x, float y) {
    const float dx = x - c.centerX;
    const float dy = y - c.centerY;
    const float d = std::sqrt(dx * dx + dy * dy);
    if (c.feather <= 0.f) return d <= c.radius ? 1.f : 0.f;
    const float t = (c.radius - d) / c.feather + 0.5f;
    return t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
}

// Moves the lens with aim/parallax shift and zoom. Zoom above 1 grows the
// radius toward the eyecup limit; the centre follows the shift but is
// clamped so the circle never leaves the image entirely.
inline Circle updateCircle(Circle base, float shiftX, float shiftY, float zoom) {
    Circle c = base;
    if (std::isfinite(shiftX)) c.centerX += shiftX;
    if (std::isfinite(shiftY)) c.centerY += shiftY;
    if (std::isfinite(zoom) && zoom > 0.f) {
        const float grown = base.radius * (0.75f + 0.25f * zoom);
        if (std::isfinite(grown) && grown > 0.f) c.radius = grown < 0.5f ? grown : 0.5f;
    }
    if (c.centerX < 0.f) c.centerX = 0.f;
    if (c.centerX > 1.f) c.centerX = 1.f;
    if (c.centerY < 0.f) c.centerY = 0.f;
    if (c.centerY > 1.f) c.centerY = 1.f;
    return c;
}

// Composites one frame. scene and lens are RGB float images of the same
// size in the same (pre-grading) space; mask selects the lens inside the
// circle. Outside the lens the scene is shaded by eyecupShade (0 = the
// scope body blacks out the surround, 1 = unscoped scene). Hands and other
// first-person content live in `scene`, so they shade with the surround
// and are never sampled from the lens input. Returns false on bad input.
inline bool composite(const float* scene, const float* lens, const Circle& circle,
                      float eyecupShade, float* out, int width, int height,
                      std::string& error) {
    if (!scene || !lens || !out || width <= 0 || height <= 0) {
        error = "lens_bad_input"; return false;
    }
    if (!validCircle(circle)) { error = "lens_bad_circle"; return false; }
    if (!std::isfinite(eyecupShade) || eyecupShade < 0.f || eyecupShade > 1.f) {
        error = "lens_bad_eyecup_shade"; return false;
    }
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const int px = y * width + x;
            // Normalised position with x corrected by aspect so the mask
            // circle is round on a wide image; y is in image-height units.
            const float nx = ((static_cast<float>(x) + 0.5f) / static_cast<float>(width) - circle.centerX) * aspect + circle.centerX;
            const float ny = (static_cast<float>(y) + 0.5f) / static_cast<float>(height);
            const float m = maskAt(circle, nx, ny);
            for (int c = 0; c < 3; ++c) {
                const float s = scene[px * 3 + c];
                const float l = lens[px * 3 + c];
                if (!std::isfinite(s) || !std::isfinite(l)) {
                    error = "lens_non_finite_input"; return false;
                }
                out[px * 3 + c] = l * m + (s * eyecupShade) * (1.f - m);
            }
        }
    }
    return true;
}

} // namespace level_lens
