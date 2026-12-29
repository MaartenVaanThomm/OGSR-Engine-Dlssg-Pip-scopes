#pragma once
// Portable, API-independent exposure and luminance history (N8 M1 batch 1D).
// Self-contained (C++ standard library only). No D3D/DXGI/Vulkan/engine types.
//
// Models the R4 luminance chain and its per-frame adaptation state:
//   - R4 downsamples the scene to 64x64, then 8x8, then a 1x1 log-average
//     (ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_luminance.cpp);
//     logAverage() below is the CPU-side 1x1 step: the geometric mean of the
//     finest samples. The adapted luminance persists and is updated once per
//     frame.
//   - Defaults match the R4 console values ps_r2_tonemap_middlegray=1,
//     low_lum=0.0001, adaptation=1, amount=0.7 (xrRender_console.cpp:265-268).
//   - The R4 LUM pool swaps src/dest each frame
//     (ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:501),
//     so consecutive scales are only comparable within one generation: like
//     level_frame.h Sequencer::setExposure, History rejects stale generations
//     and records unity (exactly 1.0) when unscaled.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace level_exposure {

struct Params {
    float middleGray = 1.f;
    float lowLum = 0.0001f;
    float adaptation = 1.f;
    float amount = 0.7f;
};

// R4's reading of the console values: r2_tonemap off means amount 0
// (r4_rendertarget_phase_luminance.cpp:161-164).
inline Params r4Params(bool tonemap, float middleGray, float amount, float adaptation, float lowLum) {
    return {middleGray, lowLum, adaptation, tonemap ? amount : 0.f};
}

// Floor applied to every sample before the log, matching the R4 low_lum default.
constexpr float kMinLuminance = 0.0001f;

// Geometric mean of per-pixel luminance: exp(mean(log(clamped sample))).
// Each sample is clamped to >= kMinLuminance before the log so black pixels
// cannot drag the mean to zero. count == 0 (or a null pointer) returns 0.
inline float logAverage(const float* luminance, size_t count) {
    if (count == 0 || luminance == nullptr) return 0.f;
    double sum = 0.0;
    for (size_t i = 0; i < count; ++i) {
        float v = luminance[i];
        if (!(v >= kMinLuminance)) v = kMinLuminance; // zeros, negatives and NaN hit the floor
        sum += std::log(static_cast<double>(v));
    }
    return static_cast<float>(std::exp(sum / static_cast<double>(count)));
}

// Arithmetic mean of the reduced luminance grid: R4's luminance chain
// averages at 64x64 -> 8x8 -> 1x1 (bloom_luminance_1/2/3.ps), it never
// takes a geometric mean. count == 0 (or null) returns 0.
inline float arithmeticMean(const float* luminance, size_t count) {
    if (count == 0 || luminance == nullptr) return 0.f;
    double sum = 0.0;
    for (size_t i = 0; i < count; ++i) sum += static_cast<double>(luminance[i]);
    return static_cast<float>(sum / static_cast<double>(count));
}

// R4's SRGBToLinear in the active GA shader tree (srgb.h): pow(v, 2.2).
inline float srgbToLinearPow22(float v) {
    return v > 0.f ? std::pow(v, 2.2f) : 0.f;
}

// One pixel through R4's bloom-input chain, starting from a native
// LINEAR scene sample (round 5 input parity, measured against the
// ex74 reference dumps): the R4 generic0 sample is the sRGB-encoded
// form, so tonemap_high (bloom_build.ps) computes
// pow(linear * prevScale, 1/2.2) / def_hdr(9); bloom_build then
// averages 4 taps with ((s0+s1)+(s2+s3)) / 2 (a factor 2 over the
// mean) into the R8G8B8A8_UNORM $user$bloom1 (quantized here), and
// bloom_luminance_1 takes dot(q, LUMINANCE_VECTOR * def_hdr).
// The GPU reduction shader applies this per pixel before averaging.
inline float bloomLuminanceSample(float r, float g, float b, float prevScale) {
    auto channel = [prevScale](float c) {
        float v = c > 0.f ? std::pow(c * prevScale, 0.45454545f) * (2.f / 9.f) : 0.f;
        v = v > 1.f ? 1.f : v;
        return std::floor(v * 255.f + 0.5f) / 255.f;
    };
    return (channel(r) * 0.2125f + channel(g) * 0.7154f + channel(b) * 0.0721f) * 9.f;
}

// R4 target exposure scale for one reduced mean luminance:
// MiddleGray constants are interpolated BEFORE the division
// (r4_rendertarget_phase_luminance.cpp:161-170): with amount a,
// (x, y, z) = lerp((1, 0, 1), (middleGray, 1, lowLum), a), and
// scale = x / (srgbToLinear(mean) * y + z). At the GA defaults
// (1, 1, 0.0001, 0.7) the ceiling is 1/0.30007 = 3.33256.
inline float targetScale(float measuredMean, const Params& p) {
    const float result = srgbToLinearPow22(measuredMean);
    const float mgX = 1.f + (p.middleGray - 1.f) * p.amount;
    const float mgY = p.amount;
    const float mgZ = 1.f + (p.lowLum - 1.f) * p.amount;
    return mgX / (result * mgY + mgZ);
}

class History {
public:
    // Starts a new generation: the next update is a first frame again.
    void reset(uint32_t generation) {
        generation_ = generation;
        hasValue_ = false;
        adapted_ = 0.f;
        adaptFactor_ = 0.f;
    }

    void setParams(const Params& params) { params_ = params; }
    const Params& params() const { return params_; }

    // Folds one measured arithmetic-mean luminance into the adapted
    // SCALE, R4's ordering (bloom_luminance_3.ps): the target scale
    // comes from targetScale(), then the previous scale lerps toward
    // it by f_luminance_adapt, which itself integrates as
    // 0.9 * a + 0.1 * dt * adaptation
    // (r4_rendertarget_phase_luminance.cpp:161). The first frame
    // after a reset snaps to the target (R4's cleared LUM pool would
    // start from 0; the snap is the recorded deviation). Returns
    // false with error set and no state change when the generation
    // is stale or the inputs are invalid.
    bool update(float measured, float dtSeconds, uint32_t generation, bool scaled,
                float& outScale, std::string& error, bool restartAdaptation = false) {
        if (generation != generation_) { error = "exposure_stale_generation"; return false; }
        if (!std::isfinite(measured) || measured < 0.f ||
            !std::isfinite(dtSeconds) || dtSeconds < 0.f) {
            error = "exposure_invalid_input";
            return false;
        }
        float weight = restartAdaptation ? 0.f : adaptFactor_;
        float next = adapted_;
        const float target = targetScale(measured, params_);
        weight = 0.9f * weight + 0.1f * dtSeconds * params_.adaptation;
        if (!hasValue_ || restartAdaptation)
            next = target;
        else
            next += (target - next) * weight;
        if (!std::isfinite(weight) || !std::isfinite(next)) {
            error = "exposure_invalid_input";
            return false;
        }
        adaptFactor_ = weight;
        adapted_ = next;
        hasValue_ = true;
        outScale = scaled ? adapted_ : 1.f; // unity recorded when unscaled
        return true;
    }

    // The adapted exposure scale (not a luminance).
    float adapted() const { return adapted_; }
    bool hasValue() const { return hasValue_; }
    uint32_t generation() const { return generation_; }

private:
    Params params_{};
    uint32_t generation_ = 0;
    bool hasValue_ = false;
    float adapted_ = 0.f;
    float adaptFactor_ = 0.f;
};

enum class StartupPhase { disabled, ordinary, preplay, shadowed };

// The environment reader supplies a character only for a one-character value.
inline constexpr bool liveOptionEnabled(wchar_t overrideValue) noexcept {
    return overrideValue != L'0';
}

// Snapshot of the options and their inputs for one graded live main view.
struct LiveInputs {
    std::optional<float> deviceDt{};
    StartupPhase startup = StartupPhase::disabled;
    Params params{}; // current tonemap settings; changing them keeps the history

    bool enabled() const { return deviceDt.has_value() || startup != StartupPhase::disabled; }
};

struct FoldTiming {
    float dt = 0.f;
    bool usedDeviceDt = false;
    bool startupReset = false;
};

// Newest valid fold of this exposure generation that is not after latestFrame;
// null when there is none (the frame then uses unity).
template <typename Folds>
inline auto latestFold(const Folds& folds, uint32_t generation, uint32_t latestFrame) -> decltype(folds.data()) {
    decltype(folds.data()) best = nullptr;
    for (const auto& fold : folds) {
        if (!fold.valid || fold.generation != generation || fold.frame > latestFrame) continue;
        if (best == nullptr || fold.frame > best->frame) best = &fold;
    }
    return best;
}

// One state for the main reduction stream, advanced only by successful retired folds.
class RetiredHistory {
public:
    uint32_t generation() const { return history_.generation(); }
    float adapted() const { return history_.adapted(); }

    bool fold(uint32_t frame, uint32_t generation, float measured, bool scaled,
              const LiveInputs& input, float& scale, FoldTiming& timing, std::string& error) {
        if (generation < history_.generation()) {
            error = "exposure_stale_generation";
            return false;
        }
        // Commit the generation and timing only when the sample is usable.
        History next = history_;
        const bool newGeneration = generation != history_.generation();
        if (newGeneration)
            next.reset(generation);
        const bool newerFrame = next.hasValue() && frame > lastFrame_;
        const bool consecutive = newerFrame && frame - lastFrame_ == 1;
        FoldTiming effective{};
        if (newerFrame) {
            // A menu gap is not elapsed adaptation time. Device.fTimeDelta is
            // already bounded by device.cpp; limit the estimate to one step too.
            if (input.deviceDt && std::isfinite(*input.deviceDt) && *input.deviceDt >= 0.f) {
                effective.dt = *input.deviceDt;
                effective.usedDeviceDt = true;
            } else {
                const float estimate = static_cast<float>(frame - lastFrame_) / 60.f;
                effective.dt = estimate > 0.1f ? 0.1f : estimate;
            }
        }
        effective.startupReset = consecutive && startup_ == StartupPhase::preplay &&
            input.startup == StartupPhase::shadowed;

        next.setParams(input.params);
        if (!next.update(measured, effective.dt, generation, scaled, scale, error, effective.startupReset))
            return false;
        history_ = next;
        if (newGeneration)
            startup_ = StartupPhase::disabled;
        lastFrame_ = frame;
        // Only the first accepted shadowed frame in this generation can restart adaptation.
        if (startup_ != StartupPhase::shadowed)
            startup_ = input.startup;
        timing = effective;
        return true;
    }

private:
    History history_{};
    uint32_t lastFrame_ = 0;
    StartupPhase startup_ = StartupPhase::disabled;
};

} // namespace level_exposure
