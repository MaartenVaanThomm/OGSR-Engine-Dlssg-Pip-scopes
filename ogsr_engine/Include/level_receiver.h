#pragma once
// N7 M4 portable level receiver stream (C). Standalone standard C++20 header
// (C++ standard library only): no D3D/DXGI/Vulkan/engine types appear here and
// neither level_view.h nor level_live.h is included by this header.
// level_view.h includes this header and appends one level_receiver::Stream
// receiver{} at the end of level_view::View, so the producer, both render
// adapters and the observer validate the same words. Additive only: every
// earlier mode keeps its exact previous bytes.
//
// Stream carries three view-to-cascade clip matrices (row-major, row-vector
// convention) and three view-to-shadow UVZ matrices. validate() fail-closes
// the stream: inactive streams are valid exactly when generation is zero and
// both matrix arrays are numerically zero; active streams need a nonzero
// generation, all 96 words finite, the clip matrices affine (fourth column
// 0,0,0,1 within 1e-5), first two clip columns xyz lengths matching 2/span
// per {25,60,160} m within 1e-5 relative, third clip column nonzero, clip
// columns mutually orthogonal and normalized (abs dot <= 0.001), and the
// upper 3x3 of each shadow matrix exactly equals the corresponding clip
// matrix's upper 3x3 with columns scaled by x*0.5, y*-0.5, z*1 within 1e-5.
// Translations are not equated (far TSM). Degenerate or nonfinite derived
// lengths are rejected. No exceptions, no allocation.
//
// Author: Nemotron 3 Ultra (NVIDIA, T3 Code)

#include <cmath>
#include <cstdint>
#include <limits>

namespace level_receiver {

constexpr float kCascadeSpans[3] = {25.f, 60.f, 160.f};
constexpr float kColumnLengthTolerance = 1e-5f;
constexpr float kOrthogonalityTolerance = 0.001f;
constexpr float kAffineTolerance = 1e-5f;
constexpr float kShadowScaleTolerance = 1e-5f;

// Native sun quality by GPT-6.3 Astra (Codex). Quality 0 is also the
// strict replay profile. Reject invalid console tokens at both boundaries.
constexpr uint32_t sunSamples(uint32_t quality) noexcept {
    constexpr uint32_t taps[]{1, 8, 12, 20, 32};
    return quality < 5 ? taps[quality] : 0;
}

struct Stream {
    bool active = false;
    uint32_t generation = 0;
    float volume[3][16]{};  // view-to-cascade clip matrices (row-major)
    float shadow[3][16]{};  // view-to-shadow UVZ matrices (row-major)
    uint32_t quality = 0;
};

namespace detail {

inline bool isZeroMatrix(const float m[16]) noexcept {
    for (int i = 0; i < 16; ++i) {
        if (m[i] != 0.f)
            return false;
    }
    return true;
}

inline bool isFinite(const float m[16]) noexcept {
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(m[i]))
            return false;
    }
    return true;
}

inline bool checkAffine(const float m[16]) noexcept {
    return std::fabs(m[3]) <= kAffineTolerance &&
           std::fabs(m[7]) <= kAffineTolerance &&
           std::fabs(m[11]) <= kAffineTolerance &&
           std::fabs(m[15] - 1.f) <= kAffineTolerance;
}

inline float columnLength(const float m[16], int col) noexcept {
    // Row-major: column elements are at indices col, col+4, col+8
    return std::sqrt(m[col] * m[col] + m[col + 4] * m[col + 4] + m[col + 8] * m[col + 8]);
}

inline float columnDot(const float m[16], int colA, int colB) noexcept {
    // Row-major: column elements are at indices col, col+4, col+8
    return m[colA] * m[colB] + m[colA + 4] * m[colB + 4] + m[colA + 8] * m[colB + 8];
}

inline bool checkClipMatrix(const float m[16], float span) noexcept {
    if (!isFinite(m))
        return false;
    if (!checkAffine(m))
        return false;

    const double want = 2.0 / static_cast<double>(span);
    const double tol = static_cast<double>(kColumnLengthTolerance) * want;

    // Check first two columns (0 and 1) have correct length
    const double l0 = static_cast<double>(columnLength(m, 0));
    const double l1 = static_cast<double>(columnLength(m, 1));
    if (std::fabs(l0 - want) > tol || std::fabs(l1 - want) > tol)
        return false;

    // Third column must be nonzero (non-degenerate)
    const double l2 = static_cast<double>(columnLength(m, 2));
    if (!std::isfinite(l2) || l2 == 0.0)
        return false;

    // Columns must be mutually orthogonal and normalized: cosine = dot / (lenA * lenB) <= 0.001
    const double dot01 = static_cast<double>(columnDot(m, 0, 1));
    const double dot02 = static_cast<double>(columnDot(m, 0, 2));
    const double dot12 = static_cast<double>(columnDot(m, 1, 2));
    const double cos01 = std::fabs(dot01) / (l0 * l1);
    const double cos02 = std::fabs(dot02) / (l0 * l2);
    const double cos12 = std::fabs(dot12) / (l1 * l2);
    const double cosTol = static_cast<double>(kOrthogonalityTolerance);
    if (cos01 > cosTol || cos02 > cosTol || cos12 > cosTol)
        return false;

    return true;
}

inline bool checkShadowMatrix(const float clip[16], const float shadow[16]) noexcept {
    if (!isFinite(shadow))
        return false;
    if (!checkAffine(shadow))
        return false;

    // Upper 3x3 of shadow must equal upper 3x3 of clip with column scaling:
    // col 0 * 0.5, col 1 * -0.5, col 2 * 1.0
    for (int row = 0; row < 3; ++row) {
        // Row-major: element (row, col) is at index row*4 + col
        float expected0 = clip[row * 4 + 0] * 0.5f;
        float expected1 = clip[row * 4 + 1] * -0.5f;
        float expected2 = clip[row * 4 + 2] * 1.0f;

        float actual0 = shadow[row * 4 + 0];
        float actual1 = shadow[row * 4 + 1];
        float actual2 = shadow[row * 4 + 2];

        if (std::fabs(actual0 - expected0) > kShadowScaleTolerance)
            return false;
        if (std::fabs(actual1 - expected1) > kShadowScaleTolerance)
            return false;
        if (std::fabs(actual2 - expected2) > kShadowScaleTolerance)
            return false;
    }
    return true;
}

} // namespace detail

inline bool validate(const Stream& s) noexcept {
    if (!s.active) {
        if (s.generation != 0 || s.quality != 0)
            return false;
        for (int c = 0; c < 3; ++c) {
            if (!detail::isZeroMatrix(s.volume[c]))
                return false;
            if (!detail::isZeroMatrix(s.shadow[c]))
                return false;
        }
        return true;
    }

    if (s.generation == 0 || !sunSamples(s.quality))
        return false;

    for (int c = 0; c < 3; ++c) {
        if (!detail::checkClipMatrix(s.volume[c], kCascadeSpans[c]))
            return false;
        if (!detail::checkShadowMatrix(s.volume[c], s.shadow[c]))
            return false;
    }

    return true;
}

} // namespace level_receiver