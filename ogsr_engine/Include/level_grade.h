#pragma once
// Portable grading, display mapping, encoding and UI order contract
// (N8 M1 1I). Self-contained (C++ standard library only). Models the end
// of the measured R4 combine order: the combined scene (with the lens
// already composited by level_lens.h in linear space) is graded, display-
// mapped once and encoded for presentation; HUD/UI is drawn after that,
// in display space, and is never display-mapped
// (ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:
// phase_lut :427, phase_pp into the base RT :489-493). The order is
// checked by validateOrder(): a duplicate display map, a UI stage before
// display mapping, or a grading stage after encoding is rejected, which
// is the negative control for double mapping and reordered overlays. The
// N8 HDR readiness rule (docs/DX12_NATIVE_PLAN.md, "N8 temporal state
// and presentation") additionally requires the presentation format to be
// selectable independently of the scene format; selectFormats() keeps
// the two choices separate by construction.

#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace level_grade {

// Scene values are linear HDR. displayMap is the single tone curve of the
// pipeline: monotonic, 0 at 0, saturating smoothly toward 1.
inline float displayMap(float linear, float exposureScale) {
    if (!(linear > 0.f) || !std::isfinite(linear)) return 0.f;
    const float x = linear * (std::isfinite(exposureScale) && exposureScale > 0.f ? exposureScale : 1.f);
    return x / (1.f + x);
}

inline float encodeSrgb(float v) {
    if (!(v > 0.f)) return 0.f;
    if (v > 1.f) v = 1.f;
    return v <= 0.0031308f ? 12.92f * v : 1.055f * std::pow(v, 1.f / 2.4f) - 0.055f;
}

// Trilinear 3D LUT sample. lut holds size^3 RGB entries, index
// ((b*size)+g)*size+r per channel triplet, colours in 0..1.
inline bool applyLut(const float* lut, int size, float r, float g, float b,
                     float out[3], std::string& error) {
    if (!lut || size < 2 || !out) { error = "grade_bad_lut"; return false; }
    const float in[3] = {r, g, b};
    float lo[3], hi[3], f[3];
    for (int c = 0; c < 3; ++c) {
        float v = in[c];
        if (!std::isfinite(v)) { error = "grade_non_finite_input"; return false; }
        // Precondition: inputs are display-referred (0..1). Feeding linear
        // HDR here would clamp highlights before display mapping; the HDR
        // path uses shadePixel(), never this LUT stage.
        v = v < 0.f ? 0.f : (v > 1.f ? 1.f : v);
        const float p = v * static_cast<float>(size - 1);
        lo[c] = std::floor(p);
        hi[c] = lo[c] + 1.f > static_cast<float>(size - 1) ? lo[c] : lo[c] + 1.f;
        f[c] = p - lo[c];
    }
    auto at = [&](int ri, int gi, int bi, int ch) {
        return lut[((static_cast<size_t>(bi) * size + gi) * size + ri) * 3 + ch];
    };
    for (int ch = 0; ch < 3; ++ch) {
        const float c000 = at(int(lo[0]), int(lo[1]), int(lo[2]), ch);
        const float c100 = at(int(hi[0]), int(lo[1]), int(lo[2]), ch);
        const float c010 = at(int(lo[0]), int(hi[1]), int(lo[2]), ch);
        const float c110 = at(int(hi[0]), int(hi[1]), int(lo[2]), ch);
        const float c001 = at(int(lo[0]), int(lo[1]), int(hi[2]), ch);
        const float c101 = at(int(hi[0]), int(lo[1]), int(hi[2]), ch);
        const float c011 = at(int(lo[0]), int(hi[1]), int(hi[2]), ch);
        const float c111 = at(int(hi[0]), int(hi[1]), int(hi[2]), ch);
        const float x00 = c000 + (c100 - c000) * f[0];
        const float x10 = c010 + (c110 - c010) * f[0];
        const float x01 = c001 + (c101 - c001) * f[0];
        const float x11 = c011 + (c111 - c011) * f[0];
        const float y0 = x00 + (x10 - x00) * f[1];
        const float y1 = x01 + (x11 - x01) * f[1];
        out[ch] = y0 + (y1 - y0) * f[2];
    }
    return true;
}

enum class Stage { Grade, DisplayMap, Encode, Ui };

// The one legal order: grade (linear) -> display map -> encode -> UI.
// Anything else, including a second DisplayMap (double tone map) or UI
// before DisplayMap (reordered overlay), is rejected with the named error.
inline bool validateOrder(const std::vector<Stage>& stages, std::string& error) {
    int displayMaps = 0;
    size_t displayPos = stages.size(), uiPos = stages.size(), encodePos = stages.size();
    for (size_t i = 0; i < stages.size(); ++i) {
        if (stages[i] == Stage::DisplayMap) { ++displayMaps; displayPos = i; }
        if (stages[i] == Stage::Ui && uiPos == stages.size()) uiPos = i;
        if (stages[i] == Stage::Encode && encodePos == stages.size()) encodePos = i;
        if (stages[i] == Stage::Grade && displayPos != stages.size()) {
            error = "grade_after_display_map"; return false;
        }
    }
    if (displayMaps == 0) { error = "grade_missing_display_map"; return false; }
    if (displayMaps > 1) { error = "grade_double_display_map"; return false; }
    if (uiPos != stages.size() && uiPos < displayPos) {
        error = "grade_ui_before_display_map"; return false;
    }
    if (uiPos != stages.size() && encodePos != stages.size() && uiPos < encodePos) {
        error = "grade_ui_before_encode"; return false;
    }
    if (encodePos != stages.size() && encodePos < displayPos) {
        error = "grade_encode_before_display_map"; return false;
    }
    return true;
}

// Scene grade + single display map + encode for one pixel.
inline void shadePixel(const float linear[3], float exposureScale, float display[3]) {
    for (int c = 0; c < 3; ++c) display[c] = encodeSrgb(displayMap(linear[c], exposureScale));
}

// UI composite in display space, after encoding: straight alpha over.
// UI values pass through exactly where alpha is 1; they are never graded
// or display-mapped, so a reordered pipeline is visible in the output.
inline bool compositeUi(float* displayImage, const float* uiImage, const float* uiAlpha,
                        int width, int height) {
    if (!displayImage || !uiImage || !uiAlpha || width <= 0 || height <= 0) return false;
    const int count = width * height;
    for (int i = 0; i < count; ++i) {
        float a = uiAlpha[i];
        a = a < 0.f ? 0.f : (a > 1.f ? 1.f : a);
        for (int c = 0; c < 3; ++c) {
            float& d = displayImage[i * 3 + c];
            d = uiImage[i * 3 + c] * a + d * (1.f - a);
        }
    }
    return true;
}

enum class Format { R16G16B16A16Float, R8G8B8A8Unorm, R10G10B10A2Unorm, B8G8R8A8Unorm };

struct FormatChoice {
    Format scene = Format::R16G16B16A16Float;        // scene stays FP16 HDR
    Format presentation = Format::R8G8B8A8Unorm;     // SDR presentation
};

// Independent selection: the presentation choice never rewrites the scene
// choice and vice versa. Returns false only on an impossible scene format
// (an 8-bit scene target cannot carry the HDR chain).
inline bool selectFormats(Format scene, Format presentation, FormatChoice& out, std::string& error) {
    // Only FP16 carries linear values above 1.0; every UNORM scene format
    // (8-bit or 10-bit alike) would clamp highlights at scene-write time.
    if (scene != Format::R16G16B16A16Float) {
        error = "grade_scene_format_loses_hdr"; return false;
    }
    out.scene = scene;
    out.presentation = presentation;
    return true;
}

} // namespace level_grade
