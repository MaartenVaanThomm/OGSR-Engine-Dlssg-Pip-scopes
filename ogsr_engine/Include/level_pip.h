#pragma once
// Portable scope/PiP view resolve contract (N8 M1 1F). Self-contained (C++
// standard library only). Models the measured R4 scope path, which is NOT
// main-view TAA: PiP has no temporal history (phase_combine.cpp noteView
// records history -1 for PiP and the velocity slot is unbound), equal sizes
// are copied into rt_Generic_combine_scope, different sizes go through the
// single s_temporal_resolve pass (r4_rendertarget_phase_combine.cpp:316-329;
// the shader itself is one linear SampleLevel of the whole source). The
// scope view renders every frame while zoomed (one PiP view per Calculate,
// r2_R_calculate.cpp:942-954); there is no frame-skip counter. R4 bounds
// lens samples with a clamp rect published after a tight pass
// (r2_R_calculate.cpp:905-913); this contract is stricter and clamps the
// resolve itself to the scissor rect. Nothing here ever blends a previous
// PiP frame.

#include <cmath>
#include <cstdint>
#include <string>

namespace level_pip {

struct Rect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

// Per-view sampling bounds carried across the bridge (Rest-of-M1):
// the PiP render's scissor rect in source pixels, filled by the
// producer from the renderer's own rect. Inactive means the whole
// source, exactly as before this packet existed.
struct Sampling {
    bool active = false;
    Rect bounds{};
};

inline bool validRect(const Rect& r, int imageWidth, int imageHeight) {
    return r.width > 0 && r.height > 0 && r.x >= 0 && r.y >= 0 &&
           r.x + r.width <= imageWidth && r.y + r.height <= imageHeight;
}

enum class Mode { Copy, Direct, Resolve };

// Mirrors the R4 choice: a tight direct path when the scope target is a
// drop-in replacement, a plain copy at equal sizes, and the resolve pass
// when the sizes differ.
inline Mode chooseMode(int srcWidth, int srcHeight, int dstWidth, int dstHeight, bool tightDirect) {
    if (srcWidth == dstWidth && srcHeight == dstHeight)
        return tightDirect ? Mode::Direct : Mode::Copy;
    return Mode::Resolve;
}

// Bilinear sample of a single-channel image, with the sample position
// clamped into `bounds` (pixel-centre coordinates). Positions outside the
// rect therefore read the rect edge, never pixels outside it: content
// outside the scissor can be poisoned without leaking into the lens.
inline bool sampleBilinear(const float* src, int width, int height, const Rect& bounds,
                           float pixelX, float pixelY, float& out, std::string& error) {
    if (!src || width <= 0 || height <= 0 || !validRect(bounds, width, height)) {
        error = "pip_bad_sampling_bounds"; return false;
    }
    if (!std::isfinite(pixelX) || !std::isfinite(pixelY)) { error = "pip_non_finite_sample"; return false; }
    const float minX = static_cast<float>(bounds.x);
    const float maxX = static_cast<float>(bounds.x + bounds.width - 1);
    const float minY = static_cast<float>(bounds.y);
    const float maxY = static_cast<float>(bounds.y + bounds.height - 1);
    const float cx = pixelX < minX ? minX : (pixelX > maxX ? maxX : pixelX);
    const float cy = pixelY < minY ? minY : (pixelY > maxY ? maxY : pixelY);
    const int x0 = static_cast<int>(std::floor(cx));
    const int y0 = static_cast<int>(std::floor(cy));
    const int x1 = x0 + 1 > static_cast<int>(maxX) ? x0 : x0 + 1;
    const int y1 = y0 + 1 > static_cast<int>(maxY) ? y0 : y0 + 1;
    const float fx = cx - static_cast<float>(x0);
    const float fy = cy - static_cast<float>(y0);
    const float v00 = src[y0 * width + x0];
    const float v10 = src[y0 * width + x1];
    const float v01 = src[y1 * width + x0];
    const float v11 = src[y1 * width + x1];
    out = (v00 * (1.f - fx) + v10 * fx) * (1.f - fy) + (v01 * (1.f - fx) + v11 * fx) * fy;
    return true;
}

// Spatial-only resolve: every destination pixel maps into the scissor rect
// of the source and is bilinearly sampled. No history input exists, so the
// output is exactly this sampling of the current source (zoom in or out).
inline bool resolve(const float* src, int srcWidth, int srcHeight, const Rect& scissor,
                    float* dst, int dstWidth, int dstHeight, std::string& error) {
    if (!dst || dstWidth <= 0 || dstHeight <= 0) { error = "pip_bad_destination"; return false; }
    for (int y = 0; y < dstHeight; ++y)
        for (int x = 0; x < dstWidth; ++x) {
            const float sx = static_cast<float>(scissor.x) +
                (static_cast<float>(x) + 0.5f) * static_cast<float>(scissor.width) / static_cast<float>(dstWidth) - 0.5f;
            const float sy = static_cast<float>(scissor.y) +
                (static_cast<float>(y) + 0.5f) * static_cast<float>(scissor.height) / static_cast<float>(dstHeight) - 0.5f;
            float v = 0.f;
            if (!sampleBilinear(src, srcWidth, srcHeight, scissor, sx, sy, v, error)) return false;
            dst[y * dstWidth + x] = v;
        }
    return true;
}

// Update cadence for the scope view. Measured R4 renders the scope every
// frame while zoomed (interval 1, the default); an interval above 1 is a
// native budgeting option R4 does not use. Entering the scope or changing
// zoom always updates and reports a reset: the per-pass clamp rect starts
// inactive (r2_R_calculate.cpp:665-674), so the first lens samples after
// entry or a zoom change cannot trust a stale bound.
class Cadence {
public:
    void setInterval(uint32_t frames) { interval_ = frames == 0 ? 1 : frames; }

    // Returns true when the scope view must render this frame. `reset` is
    // set when that render must start from a clean target (entry, re-entry
    // after exit, or zoom change).
    bool updateDue(uint64_t frame, bool active, bool entered, bool zoomChanged, bool& reset) {
        reset = false;
        if (!active) { wasActive_ = false; return false; }
        if (entered || !wasActive_ || zoomChanged) {
            wasActive_ = true;
            hasUpdate_ = true;
            lastUpdate_ = frame;
            reset = true;
            return true;
        }
        if (!hasUpdate_ || frame - lastUpdate_ >= interval_) {
            hasUpdate_ = true;
            lastUpdate_ = frame;
            return true;
        }
        return false;
    }

private:
    uint32_t interval_ = 1;
    bool wasActive_ = false;
    bool hasUpdate_ = false;
    uint64_t lastUpdate_ = 0;
};

} // namespace level_pip
