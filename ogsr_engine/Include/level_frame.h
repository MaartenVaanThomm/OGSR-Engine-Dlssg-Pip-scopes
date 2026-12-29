#pragma once
// Portable, API-independent per-view frame record and sequencer (N8 M1 1A).
// Self-contained (C++ standard library only). No D3D/DXGI/Vulkan/engine types.
// A Record is filled by the producer for one presented view (main or PiP) and
// carries the frame identity, generation, camera matrices, jitter phase,
// history ownership and exposure that the temporal batches (1B-1I) consume.
// The Sequencer owns the per-view monotonic state: a view may miss frames
// (PiP cadence), but frames never go backwards, a cut/resize/reload bumps the
// generation and invalidates history, and a record carrying another view's ID
// or a stale generation is rejected instead of silently accepted.

#include <cmath>
#include <cstdint>
#include <string>

namespace level_frame {

enum class ViewId : uint8_t { Main = 0, Pip = 1 };

inline ViewId viewId(bool pip) { return pip ? ViewId::Pip : ViewId::Main; }

constexpr uint32_t kHistorySlotsPerView = 3;
constexpr uint32_t kDefaultJitterPeriod = 8;

struct Record {
    ViewId viewId = ViewId::Main;
    uint64_t frame = 0;
    uint32_t play = 0;
    uint32_t generation = 0;
    uint32_t exposureGeneration = 0; // equals generation unless cuts keep exposure
    uint32_t width = 0;
    uint32_t height = 0;
    float view[16]{};
    float projection[16]{};
    float viewProjection[16]{};
    float jitterX = 0.f;
    float jitterY = 0.f;
    uint32_t jitterPhase = 0;
    uint32_t jitterPeriod = kDefaultJitterPeriod;
    uint32_t historySlot = 0;
    bool historyValid = false;
    bool cameraCut = false; // a camera cut dropped the history this frame would have used
    bool aaEnabled = true;
    float exposure = 1.f;
    bool exposureRecorded = false;
};

inline bool finite16(const float m[16]) {
    for (int i = 0; i < 16; ++i)
        if (!std::isfinite(m[i])) return false;
    return true;
}

inline bool validateRecord(const Record& r, std::string& error) {
    if (r.width == 0 || r.height == 0) { error = "frame_non_positive_dimensions"; return false; }
    if (!finite16(r.view) || !finite16(r.projection) || !finite16(r.viewProjection)) {
        error = "frame_non_finite_matrix"; return false;
    }
    if (!std::isfinite(r.jitterX) || !std::isfinite(r.jitterY) ||
        r.jitterX < -0.5f || r.jitterX > 0.5f || r.jitterY < -0.5f || r.jitterY > 0.5f) {
        error = "frame_jitter_out_of_range"; return false;
    }
    if (r.jitterPeriod == 0 || r.jitterPhase >= r.jitterPeriod) {
        error = "frame_jitter_phase_out_of_range"; return false;
    }
    if (!r.aaEnabled && (r.jitterPhase != 0 || r.jitterX != 0.f || r.jitterY != 0.f)) {
        error = "frame_aa_off_jitter_not_identity"; return false;
    }
    if (r.historySlot >= kHistorySlotsPerView) { error = "frame_history_slot_out_of_range"; return false; }
    if (r.exposureRecorded && (!std::isfinite(r.exposure) || r.exposure <= 0.f)) {
        error = "frame_exposure_invalid"; return false;
    }
    return true;
}

inline bool temporalResolveEnabled(const Record& r) {
    return r.viewId == ViewId::Main && r.aaEnabled;
}

// FFX FSR3 jitter, matching r4_R_render.cpp:539-544: the phase count is
// 8 * (display/render)^2 and the offset is the Halton(2,3) sequence minus
// 0.5, indexed by the device frame. History cuts invalidate history but
// never restart this sequence; it is a pure function of the frame index.
inline float halton(uint32_t index, uint32_t base) {
    float f = 1.f, r = 0.f;
    while (index > 0) {
        f /= static_cast<float>(base);
        r += f * static_cast<float>(index % base);
        index /= base;
    }
    return r;
}

inline uint32_t jitterPhaseCountFFX(uint32_t renderWidth, uint32_t displayWidth) {
    if (renderWidth == 0 || displayWidth == 0) return kDefaultJitterPeriod;
    const float scale = static_cast<float>(displayWidth) / static_cast<float>(renderWidth);
    const int32_t count = static_cast<int32_t>(8.f * scale * scale);
    return count < 1 ? 1u : static_cast<uint32_t>(count);
}

inline void jitterOffsetFFX(uint64_t frameIndex, uint32_t renderWidth,
                            uint32_t displayWidth, float& x, float& y,
                            uint32_t& phase, uint32_t& period) {
    period = jitterPhaseCountFFX(renderWidth, displayWidth);
    phase = period == 0 ? 0 : static_cast<uint32_t>(frameIndex % period);
    x = halton(phase + 1, 2) - 0.5f;
    y = halton(phase + 1, 3) - 0.5f;
}

// Jitter offset for an already-known phase/period (Halton table form).
inline void jitterOffset(uint32_t phase, uint32_t period, float& x, float& y) {
    const uint32_t p = period == 0 ? 0 : phase % period;
    x = halton(p + 1, 2) - 0.5f;
    y = halton(p + 1, 3) - 0.5f;
}

// Sub-pixel raster jitter in clip space, through the w column of a row-major
// row-vector matrix: the matrix form of R4's get_taa_jitter.
inline void jitterClip(float m[16], float ndcX, float ndcY) {
    for (int i = 0; i < 4; ++i) {
        m[i * 4 + 0] += ndcX * m[i * 4 + 3];
        m[i * 4 + 1] += ndcY * m[i * 4 + 3];
    }
}

class Sequencer {
public:
    // Starts one presented frame for a view. Fills identity, generation,
    // jitter phase/offset and history slot/validity. Frames must increase
    // per view; gaps are allowed (a PiP view may present less often).
    bool begin(ViewId view, uint64_t frame, uint32_t width, uint32_t height,
               Record& out, std::string& error, uint32_t displayWidth = 0,
               bool aaEnabled = true) {
        ViewState& s = state_[index(view)];
        if (s.hasFrame && frame <= s.lastFrame) { error = "frame_not_monotonic"; return false; }
        bool newGeneration = false;
        bool newExposure = false;
        if (s.hasSize && (width != s.width || height != s.height)) {
            // A resize is a generation change: history from the old size dies.
            newGeneration = true;
            newExposure = true;
            s.historyValid = false;
        }
        if (s.hasFrame && s.aaEnabled != aaEnabled) {
            // AA transitions cut history; the device-frame phase continues.
            newGeneration = true;
            newExposure = newExposure || !keepExposure_;
            s.historyValid = false;
        }
        if (newGeneration) ++s.generation;
        if (newExposure) ++s.exposureGeneration;
        s.aaEnabled = aaEnabled;
        s.hasSize = true;
        s.width = width;
        s.height = height;
        out.viewId = view;
        out.frame = frame;
        out.generation = s.generation;
        out.exposureGeneration = s.exposureGeneration;
        out.width = width;
        out.height = height;
        out.aaEnabled = aaEnabled;
        jitterOffsetFFX(frame, width, displayWidth == 0 ? width : displayWidth,
            out.jitterX, out.jitterY, out.jitterPhase, out.jitterPeriod);
        if (!aaEnabled) {
            out.jitterPhase = 0;
            out.jitterX = 0.f;
            out.jitterY = 0.f;
        }
        s.jitterPeriod = out.jitterPeriod;
        out.historySlot = static_cast<uint32_t>(frame % kHistorySlotsPerView);
        out.historyValid = aaEnabled && s.historyValid;
        out.cameraCut = aaEnabled && s.cameraCut && !newGeneration;
        s.cameraCut = false;
        out.exposure = s.exposure;
        out.exposureRecorded = s.exposureRecorded;
        if (!validateRecord(out, error)) return false;
        s.hasFrame = true;
        s.lastFrame = frame;
        return true;
    }

    // Marks the view's next frame as usable history (called after a frame
    // was actually presented with this generation). AA-off never arms it.
    void commitPresented(ViewId view, bool aaEnabled) {
        ViewState& s = state_[index(view)];
        s.aaEnabled = aaEnabled;
        s.historyValid = aaEnabled;
    }

    // Cut, reload or explicit reset: next frame starts a new generation and
    // history is invalid until that frame is presented.
    void cut(ViewId view) {
        // History dies; the device-frame jitter sequence does not restart.
        ViewState& s = state_[index(view)];
        ++s.generation;
        ++s.exposureGeneration;
        s.historyValid = false;
        s.cameraCut = false;
    }

    // R4's luminance adapts on through camera cuts and AA changes. Strict
    // native sets this; hybrid restarts exposure with every generation.
    void keepExposure(bool keep) { keepExposure_ = keep; }

    // Camera jump: temporal history dies as in cut(). Exposure survives when
    // keepExposure is set.
    void cameraCut(ViewId view) {
        ViewState& s = state_[index(view)];
        ++s.generation;
        if (!keepExposure_) ++s.exposureGeneration;
        s.cameraCut = s.cameraCut || s.historyValid;
        s.historyValid = false;
    }

    // A presented stretch without a scene (menu, load): the history predates
    // it. R4 resets its temporal history there and keeps adapting exposure.
    void dropHistory(ViewId view) {
        cameraCut(view);
        state_[index(view)].cameraCut = false;
    }

    // Records the exposure scale for the current generation only. A stale
    // generation is rejected (1D compares consecutive scales; a stale one
    // must never be applied). Unity is recorded when unscaled.
    bool setExposure(ViewId view, uint32_t generation, float scale, std::string& error) {
        ViewState& s = state_[index(view)];
        if (generation != s.generation) { error = "frame_exposure_stale_generation"; return false; }
        if (!std::isfinite(scale) || scale <= 0.f) { error = "frame_exposure_invalid"; return false; }
        s.exposure = scale;
        s.exposureRecorded = true;
        return true;
    }

    // Rejects records that do not belong to the expected view or generation:
    // swapped view IDs and stale generations fail here, never downstream.
    bool check(const Record& r, ViewId expected, std::string& error) const {
        if (r.viewId != expected) { error = "frame_view_mismatch"; return false; }
        const ViewState& s = state_[index(r.viewId)];
        if (r.generation != s.generation) { error = "frame_stale_generation"; return false; }
        return validateRecord(r, error);
    }

    uint32_t generation(ViewId view) const { return state_[index(view)].generation; }
    bool historyValid(ViewId view) const { return state_[index(view)].historyValid; }

private:
    struct ViewState {
        bool hasFrame = false;
        uint64_t lastFrame = 0;
        bool hasSize = false;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t generation = 1;
        uint32_t exposureGeneration = 1;
        bool cameraCut = false;
        uint32_t jitterPeriod = kDefaultJitterPeriod;
        bool historyValid = false;
        bool aaEnabled = true;
        float exposure = 1.f;
        bool exposureRecorded = false;
    };
    static size_t index(ViewId v) { return static_cast<size_t>(v); }
    ViewState state_[2]{};
    bool keepExposure_ = false;
};

} // namespace level_frame
