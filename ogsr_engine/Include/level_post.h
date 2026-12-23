#pragma once
// Portable post-pass contract (N8 M1 1H). Self-contained (C++ standard
// library only). Models the enabled R4 post chain as separable CPU passes
// over float RGB images, in the order the combine phase runs them:
// bloom (phase_bloom inside the PiP branch, "HDR RT invalidated here",
// ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:242),
// then after the lens, phase_blur (:417), the SSFX bloom flag-gated pass
// (:420-421), DOF and LUT (:423-427). Values are linear HDR throughout:
// nothing in this contract clamps to 1.0, because the N7 HDR readiness
// rule requires a highlight above 1.0 to survive to display mapping and a
// deliberately clamped intermediate to fail the comparison
// (docs/DX12_NATIVE_PLAN.md, HDR readiness at phase review). Conditional
// passes that are disabled leave the image untouched and are recorded as
// skipped, never silently dropped from the log.

#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace level_post {

using Image = std::vector<float>; // RGB, width*height*3, linear HDR

inline bool validImage(const Image& img, int width, int height) {
    return width > 0 && height > 0 &&
           img.size() == static_cast<size_t>(width) * static_cast<size_t>(height) * 3;
}

// Bright-pass: keeps the part of each channel above the threshold, scaled
// so the pass is continuous at the threshold (soft knee of one unit).
inline bool brightPass(const Image& in, int width, int height, float threshold,
                       Image& out, std::string& error) {
    if (!validImage(in, width, height) || !std::isfinite(threshold) || threshold < 0.f) {
        error = "post_bad_brightpass"; return false;
    }
    out.assign(in.size(), 0.f);
    for (size_t i = 0; i < in.size(); ++i) {
        const float v = in[i];
        if (!std::isfinite(v)) { error = "post_non_finite_input"; return false; }
        out[i] = v > threshold ? v - threshold : 0.f;
    }
    return true;
}

// Separable box blur, edge-clamped. Radius 0 is an exact copy.
inline bool boxBlur(const Image& in, int width, int height, int radius,
                    Image& out, std::string& error) {
    if (!validImage(in, width, height) || radius < 0) {
        error = "post_bad_blur"; return false;
    }
    for (float v : in) if (!std::isfinite(v)) { error = "post_non_finite_input"; return false; }
    Image tmp(in.size(), 0.f);
    out.assign(in.size(), 0.f);
    const int span = 2 * radius + 1;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            for (int c = 0; c < 3; ++c) {
                float sum = 0.f;
                for (int o = -radius; o <= radius; ++o) {
                    int sx = x + o; if (sx < 0) sx = 0; if (sx >= width) sx = width - 1;
                    sum += in[(static_cast<size_t>(y) * width + sx) * 3 + c];
                }
                tmp[(static_cast<size_t>(y) * width + x) * 3 + c] = sum / static_cast<float>(span);
            }
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            for (int c = 0; c < 3; ++c) {
                float sum = 0.f;
                for (int o = -radius; o <= radius; ++o) {
                    int sy = y + o; if (sy < 0) sy = 0; if (sy >= height) sy = height - 1;
                    sum += tmp[(static_cast<size_t>(sy) * width + x) * 3 + c];
                }
                out[(static_cast<size_t>(y) * width + x) * 3 + c] = sum / static_cast<float>(span);
            }
    return true;
}

// One bloom pass: bright-pass, blur, add back scaled. The highlight peak
// stays above 1.0 when the input peak does; no stage saturates.
inline bool bloom(const Image& in, int width, int height, float threshold,
                  int radius, float strength, Image& out, std::string& error) {
    if (!std::isfinite(strength) || strength < 0.f) { error = "post_bad_bloom_strength"; return false; }
    Image bright, blurred;
    if (!brightPass(in, width, height, threshold, bright, error)) return false;
    if (!boxBlur(bright, width, height, radius, blurred, error)) return false;
    out.assign(in.size(), 0.f);
    for (size_t i = 0; i < in.size(); ++i) out[i] = in[i] + blurred[i] * strength;
    return true;
}

// The enabled-pass chain for one frame. Each flag mirrors an R4 gate
// (ps_r2_ls_flags R2FLAG_SSFX_BLOOM for SsfxBloom; heatvision suppresses
// DOF and LUT, combine :423-427). run() applies the passes in order and
// appends one log line per pass: "run:<name>" or "skip:<name>", so a
// conditional skip is accounted for, not invisible.
struct Chain {
    bool useBloom = true;
    bool useBlur = true;
    bool useSsfxBloom = false;
    bool useDofBlur = true;

    float bloomThreshold = 1.f;
    int bloomRadius = 1;
    float bloomStrength = 0.5f;
    int blurRadius = 1;

    bool run(Image& image, int width, int height, std::vector<std::string>& log,
             std::string& error) const {
        if (!validImage(image, width, height)) { error = "post_bad_chain_input"; return false; }
        Image next;
        if (useBloom) {
            if (!bloom(image, width, height, bloomThreshold, bloomRadius, bloomStrength, next, error)) return false;
            image = next; log.push_back("run:bloom");
        } else log.push_back("skip:bloom");
        if (useBlur) {
            if (!boxBlur(image, width, height, blurRadius, next, error)) return false;
            image = next; log.push_back("run:blur");
        } else log.push_back("skip:blur");
        if (useSsfxBloom) {
            if (!bloom(image, width, height, bloomThreshold, bloomRadius, bloomStrength, next, error)) return false;
            image = next; log.push_back("run:ssfx_bloom");
        } else log.push_back("skip:ssfx_bloom");
        if (useDofBlur) {
            if (!boxBlur(image, width, height, blurRadius, next, error)) return false;
            image = next; log.push_back("run:dof");
        } else log.push_back("skip:dof");
        return true;
    }
};

inline float maxValue(const Image& img) {
    float m = 0.f;
    for (float v : img) if (v > m) m = v;
    return m;
}

} // namespace level_post
