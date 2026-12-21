#include "mini_test.h"

#include "../ogsr_engine/Include/level_exposure.h"

#include <cmath>
#include <limits>
#include <string>

// CPU tests for the N8 M1 1D exposure history, R4 scale ordering:
// arithmetic-mean reduction, SRGBToLinear (pow 2.2), MiddleGray
// interpolated before division, previous scale lerped by the
// integrated adapt factor.

namespace {
using level_exposure::History;
using level_exposure::Params;

// Independent R4 target reference in double precision.
double r4Target(double measured) {
    const double result = std::pow(measured, 2.2);
    return 1.0 / (0.7 * result + 0.30007);
}

TEST(LevelExposure, LogAverageMatchesGeometricMean) {
    const float kVals[] = {0.0f, 0.02f, 0.5f, 1.0f, 3.0f, 8.0f};
    constexpr size_t kCount = sizeof(kVals) / sizeof(kVals[0]);
    double product = 1.0;
    for (float v : kVals) product *= v < 1e-4f ? 1e-4 : static_cast<double>(v);
    const double expected = std::pow(product, 1.0 / static_cast<double>(kCount));
    const float got = level_exposure::logAverage(kVals, kCount);
    CHECK(expected > 0.0);
    CHECK(std::fabs(static_cast<double>(got) - expected) / expected < 1e-4);
    CHECK_EQ(level_exposure::logAverage(kVals, 0), 0.f);
    CHECK_EQ(level_exposure::logAverage(nullptr, 0), 0.f);
}

TEST(LevelExposure, ArithmeticMeanMatchesR4Reduction) {
    const float kVals[] = {0.0f, 0.02f, 0.5f, 1.0f, 3.0f, 8.0f};
    constexpr size_t kCount = sizeof(kVals) / sizeof(kVals[0]);
    CHECK_NEAR(level_exposure::arithmeticMean(kVals, kCount),
               (0.0f + 0.02f + 0.5f + 1.0f + 3.0f + 8.0f) / 6.f, 1e-6);
    CHECK_EQ(level_exposure::arithmeticMean(kVals, 0), 0.f);
}

TEST(LevelExposure, FirstFrameScaleIsR4Target) {
    History h;
    h.reset(1);
    float out = -1.f;
    std::string error;
    CHECK(h.update(2.0f, 1.f / 60.f, 1, true, out, error));
    CHECK(h.hasValue());
    CHECK_NEAR(out, r4Target(2.0), 1e-5);
    CHECK_NEAR(h.adapted(), r4Target(2.0), 1e-5);
    // Black frame: scale ceiling 1/0.30007 = 3.33256.
    h.reset(2);
    CHECK(h.update(0.0f, 1.f / 60.f, 2, true, out, error));
    CHECK_NEAR(out, 1.0 / 0.30007, 1e-4);
}

TEST(LevelExposure, RepeatedBrighterMeasuredConvergesScaleDown) {
    History h;
    h.reset(1);
    constexpr float kDt = 1.f / 60.f;
    float out = 0.f;
    std::string error;
    CHECK(h.update(1.0f, kDt, 1, true, out, error));
    CHECK_NEAR(out, r4Target(1.0), 1e-5);
    float prev = out;
    for (int i = 0; i < 600; ++i) {
        CHECK(h.update(4.0f, kDt, 1, true, out, error));
        CHECK(out <= prev);
        prev = out;
    }
    CHECK(prev < 1.0f);
    CHECK_NEAR(out, r4Target(4.0), 1e-3);
    CHECK_NEAR(h.adapted(), r4Target(4.0), 1e-3);
}

TEST(LevelExposure, ResetMakesNextUpdateFirstFrame) {
    History h;
    h.reset(7);
    float out = 0.f;
    std::string error;
    CHECK(h.update(2.0f, 1.f / 60.f, 7, true, out, error));
    const float first = out;
    CHECK(h.update(8.0f, 1.f / 60.f, 7, true, out, error));
    CHECK(out < first); // eased toward the brighter target, not snapped
    h.reset(7);
    CHECK(!h.hasValue());
    CHECK(h.update(5.0f, 1.f / 60.f, 7, true, out, error));
    CHECK_NEAR(h.adapted(), r4Target(5.0), 1e-5); // first frame snaps to target
    CHECK_NEAR(out, r4Target(5.0), 1e-5);
}

TEST(LevelExposure, StaleGenerationRejectedAdaptedUnchanged) {
    History h;
    h.reset(3);
    float out = -1.f;
    std::string error;
    CHECK(h.update(2.0f, 1.f / 60.f, 3, true, out, error));
    const float before = out;
    float stale = -1.f;
    CHECK(!h.update(4.0f, 1.f / 60.f, 4, true, stale, error));
    CHECK_EQ(error, "exposure_stale_generation");
    CHECK_NEAR(h.adapted(), r4Target(2.0), 1e-5);
    CHECK_EQ(h.generation(), 3u);
    CHECK(h.hasValue());
    CHECK_EQ(stale, -1.f);
    CHECK(h.update(4.0f, 1.f / 60.f, 3, true, out, error));
    CHECK(out < before);
    History fresh;
    fresh.reset(9);
    float ignored = -1.f;
    CHECK(!fresh.update(1.0f, 1.f / 60.f, 10, true, ignored, error));
    CHECK_EQ(error, "exposure_stale_generation");
    CHECK(!fresh.hasValue());
}

TEST(LevelExposure, UnscaledRecordsExactlyOne) {
    History h;
    h.reset(1);
    float out = -1.f;
    std::string error;
    CHECK(h.update(2.0f, 1.f / 60.f, 1, false, out, error));
    CHECK_EQ(out, 1.f);
    CHECK_NEAR(h.adapted(), r4Target(2.0), 1e-5); // scale still adapts
    Params p;
    p.amount = 0.f;
    h.setParams(p);
    // Amount 0 makes the R4 target exactly 1; the adapted scale
    // eases toward it like R4's previous-scale lerp, then reaches it.
    const float beforeZero = h.adapted();
    CHECK(h.update(2.0f, 1.f / 60.f, 1, true, out, error));
    CHECK(out > beforeZero && out < 1.f);
    for (int i = 0; i < 2000; ++i)
        CHECK(h.update(2.0f, 1.f / 60.f, 1, true, out, error));
    CHECK_NEAR(out, 1.f, 1e-3);
}

TEST(LevelExposure, InvalidInputsRejected) {
    History h;
    h.reset(1);
    float out = -1.f;
    std::string error;
    CHECK(h.update(2.0f, 1.f / 60.f, 1, true, out, error));
    const float goodOut = out;
    const float kBadMeasured[] = {std::nanf(""), -1.0f, std::numeric_limits<float>::infinity()};
    for (float bad : kBadMeasured) {
        out = -1.f;
        CHECK(!h.update(bad, 1.f / 60.f, 1, true, out, error));
        CHECK_EQ(error, "exposure_invalid_input");
    }
    const float kBadDt[] = {-1.f / 60.f, std::nanf(""), std::numeric_limits<float>::infinity()};
    for (float dt : kBadDt) {
        out = -1.f;
        CHECK(!h.update(2.0f, dt, 1, true, out, error));
        CHECK_EQ(error, "exposure_invalid_input");
    }
    CHECK_NEAR(h.adapted(), r4Target(2.0), 1e-5);
    CHECK(h.hasValue());
    CHECK(h.update(2.0f, 1.f / 60.f, 1, true, out, error));
    CHECK_NEAR(out, goodOut, 1e-5);
}

TEST(LevelExposure, BloomLuminanceSampleMatchesR4Chain) {
    // prevScale 1, linear 1: b = 2/9, quantized 57/255, luminance
    // dot * 9 with weights summing to 1 -> 57/255*9.
    CHECK_NEAR(level_exposure::bloomLuminanceSample(1.f, 1.f, 1.f, 1.f),
               57.0 / 255.0 * 9.0, 1e-5);
    CHECK_EQ(level_exposure::bloomLuminanceSample(0.f, 0.f, 0.f, 2.37f), 0.f);
    // Brighter previous scale raises the measured luminance (the
    // feedback that keeps R4's target below the ceiling), unlike a
    // raw linear mean.
    const float lo = level_exposure::bloomLuminanceSample(0.1f, 0.1f, 0.1f, 1.f);
    const float hi = level_exposure::bloomLuminanceSample(0.1f, 0.1f, 0.1f, 2.37f);
    CHECK(hi > lo);
    // Saturated bloom texel clamps like the RGBA8 target.
    CHECK_NEAR(level_exposure::bloomLuminanceSample(100.f, 100.f, 100.f, 1.f), 9.f, 1e-5);
}

TEST(LevelExposure, LiveOptionsDefaultOnWithExactZeroOptOut) {
    using level_exposure::liveOptionEnabled;
    CHECK(liveOptionEnabled(L'\0'));
    CHECK(liveOptionEnabled(L'1'));
    CHECK(liveOptionEnabled(L'x'));
    CHECK(!liveOptionEnabled(L'0'));
}

TEST(LevelExposure, RetiredOptionsAreIndependent) {
    using namespace level_exposure;
    for (bool useDeviceDt : {false, true}) {
        for (bool resetAtStart : {false, true}) {
            RetiredHistory history;
            float scale = 0.f;
            FoldTiming timing;
            std::string error;
            LiveInputs input;
            if (useDeviceDt)
                input.deviceDt = 0.01f;
            if (resetAtStart)
                input.startup = StartupPhase::preplay;
            CHECK_EQ(input.enabled(), useDeviceDt || resetAtStart);

            CHECK(history.fold(10, 2, 0.4f, true, input, scale, timing, error));
            CHECK_EQ(timing.dt, 0.f);
            CHECK(!timing.usedDeviceDt);
            CHECK(!timing.startupReset);
            if (resetAtStart)
                input.startup = StartupPhase::shadowed;

            CHECK(history.fold(11, 2, 0.2f, true, input, scale, timing, error));
            const float dt = useDeviceDt ? 0.01f : 1.f / 60.f;
            CHECK_EQ(timing.dt, dt);
            CHECK_EQ(timing.usedDeviceDt, useDeviceDt);
            CHECK_EQ(timing.startupReset, resetAtStart);
            const double preplay = r4Target(0.4);
            const double target = r4Target(0.2);
            const double expected = resetAtStart ? target : preplay + (target - preplay) * 0.1 * dt;
            CHECK_NEAR(scale, expected, 1e-5);

            CHECK(history.fold(12, 2, 0.8f, true, input, scale, timing, error));
            CHECK(!timing.startupReset);
            CHECK(scale > r4Target(0.8));
            // An ordinary sun-off/on change on active playback also adapts normally.
            if (resetAtStart)
                input.startup = StartupPhase::ordinary;
            CHECK(history.fold(13, 2, 0.8f, true, input, scale, timing, error));
            if (resetAtStart)
                input.startup = StartupPhase::shadowed;
            CHECK(history.fold(14, 2, 0.8f, true, input, scale, timing, error));
            CHECK(!timing.startupReset);
            CHECK(scale > r4Target(0.8));
        }
    }
}

TEST(LevelExposure, StartupResetRequiresAdjacentPreplayInSameGeneration) {
    using namespace level_exposure;
    const LiveInputs preplay{{}, StartupPhase::preplay};
    const LiveInputs shadowed{{}, StartupPhase::shadowed};
    const LiveInputs ordinary{{}, StartupPhase::ordinary};
    RetiredHistory history;
    float scale = 0.f;
    FoldTiming timing;
    std::string error;
    CHECK(history.fold(9, 2, 0.4f, true, preplay, scale, timing, error));
    CHECK(history.fold(10, 3, 0.2f, true, shadowed, scale, timing, error));
    CHECK(!timing.startupReset);
    CHECK_NEAR(scale, r4Target(0.2), 1e-5); // Existing generation reset.

    CHECK(history.fold(11, 3, 0.8f, true, preplay, scale, timing, error));
    CHECK(history.fold(12, 3, 0.8f, true, shadowed, scale, timing, error));
    CHECK(!timing.startupReset); // A later unavailable interval cannot restart this generation.

    CHECK(history.fold(20, 4, 0.4f, true, preplay, scale, timing, error));
    CHECK(history.fold(22, 4, 0.2f, true, shadowed, scale, timing, error));
    CHECK(!timing.startupReset); // A gap cannot establish adjacency.

    CHECK(history.fold(30, 5, 0.4f, true, preplay, scale, timing, error));
    CHECK(history.fold(31, 5, 0.4f, true, ordinary, scale, timing, error));
    CHECK(history.fold(32, 5, 0.2f, true, shadowed, scale, timing, error));
    CHECK(!timing.startupReset);
}

TEST(LevelExposure, RejectedRetiredFoldCannotConsumeStartupReset) {
    using namespace level_exposure;
    const LiveInputs preplay{0.01f, StartupPhase::preplay};
    const LiveInputs shadowed{0.01f, StartupPhase::shadowed};
    RetiredHistory history;
    float scale = 0.f;
    FoldTiming timing;
    std::string error;
    CHECK(history.fold(10, 2, 0.4f, true, preplay, scale, timing, error));
    const float prior = history.adapted();
    CHECK(!history.fold(11, 1, 0.2f, true, shadowed, scale, timing, error));
    CHECK_EQ(error, "exposure_stale_generation");
    CHECK(!history.fold(11, 2, std::nanf(""), true, shadowed, scale, timing, error));
    CHECK_EQ(error, "exposure_invalid_input");
    CHECK_EQ(history.adapted(), prior);
    CHECK_EQ(scale, prior);
    CHECK(!timing.startupReset);

    CHECK(history.fold(11, 2, 0.2f, false, shadowed, scale, timing, error));
    CHECK(timing.startupReset);
    CHECK_EQ(scale, 1.f);
    CHECK_NEAR(history.adapted(), r4Target(0.2), 1e-5);
}

TEST(LevelExposure, RetiredDeviceTimingRequiresFiniteConsecutiveInput) {
    using namespace level_exposure;
    RetiredHistory history;
    float scale = 0.f;
    FoldTiming timing;
    std::string error;
    CHECK(history.fold(10, 1, 1.f, true, {0.01f}, scale, timing, error));
    CHECK_EQ(timing.dt, 0.f);

    uint32_t frame = 11;
    const float invalid[] = {-0.01f, std::nanf(""), std::numeric_limits<float>::infinity()};
    for (float dt : invalid) {
        CHECK(history.fold(frame++, 1, 2.f, true, {dt}, scale, timing, error));
        CHECK_EQ(timing.dt, 1.f / 60.f);
        CHECK(!timing.usedDeviceDt);
        CHECK(std::isfinite(scale));
    }
    CHECK(history.fold(frame++, 1, 2.f, true, {0.f}, scale, timing, error));
    CHECK_EQ(timing.dt, 0.f);
    CHECK(timing.usedDeviceDt);
    CHECK(history.fold(++frame, 1, 2.f, true, {0.01f}, scale, timing, error));
    CHECK_EQ(timing.dt, 2.f / 60.f);
    CHECK(!timing.usedDeviceDt);
    CHECK(history.fold(frame + 1, 2, 2.f, true, {0.01f}, scale, timing, error));
    CHECK_EQ(timing.dt, 1.f / 60.f);
    CHECK(!timing.usedDeviceDt);
}

} // namespace
