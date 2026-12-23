#include "mini_test.h"

#include "../ogsr_engine/Include/level_pip.h"

#include <cmath>
#include <string>
#include <vector>

// CPU tests for the N8 M1 1F scope/PiP resolve: mode choice, scissor
// sampling bounds, zoom, update cadence and re-entry. PiP has no temporal
// history, so every expected value below is a pure spatial sample.

namespace {
using namespace level_pip;

TEST(LevelPip, ModeMatchesMeasuredR4Choice) {
    CHECK(chooseMode(1280, 720, 1280, 720, false) == Mode::Copy);
    CHECK(chooseMode(1280, 720, 1280, 720, true) == Mode::Direct);
    CHECK(chooseMode(1280, 720, 640, 360, false) == Mode::Resolve);
    CHECK(chooseMode(640, 360, 1280, 720, true) == Mode::Resolve);
}

TEST(LevelPip, PoisonOutsideScissorNeverSampled) {
    // 4x4 source, scissor is the central 2x2; everything outside is poison.
    std::vector<float> src(16, 999.f);
    src[1 * 4 + 1] = 10.f; src[1 * 4 + 2] = 20.f;
    src[2 * 4 + 1] = 30.f; src[2 * 4 + 2] = 40.f;
    const Rect scissor{1, 1, 2, 2};
    std::vector<float> dst(4, 0.f);
    std::string error;
    CHECK(resolve(src.data(), 4, 4, scissor, dst.data(), 2, 2, error));
    CHECK(std::fabs(dst[0] - 10.f) < 1e-5f);
    CHECK(std::fabs(dst[1] - 20.f) < 1e-5f);
    CHECK(std::fabs(dst[2] - 30.f) < 1e-5f);
    CHECK(std::fabs(dst[3] - 40.f) < 1e-5f);
    // A sample far outside the rect clamps to the rect edge, never to 999.
    float v = 0.f;
    CHECK(sampleBilinear(src.data(), 4, 4, scissor, -50.f, 99.f, v, error));
    CHECK(v <= 40.f && v >= 10.f);
}

TEST(LevelPip, ZoomOutAndZoomInArePureSpatialSamples) {
    // 4x1 gradient resolved down to 2 and up to 8: values stay inside the
    // source range and equal the bilinear sample of the current frame only.
    const std::vector<float> src = {0.f, 10.f, 20.f, 30.f};
    const Rect full{0, 0, 4, 1};
    std::vector<float> down(2, 0.f), up(8, 0.f);
    std::string error;
    CHECK(resolve(src.data(), 4, 1, full, down.data(), 2, 1, error));
    CHECK(std::fabs(down[0] - 5.f) < 1e-5f);
    CHECK(std::fabs(down[1] - 25.f) < 1e-5f);
    CHECK(resolve(src.data(), 4, 1, full, up.data(), 8, 1, error));
    for (float v : up) CHECK(v >= 0.f && v <= 30.f);
    CHECK(std::fabs(up[0] - 0.f) < 1e-5f);
    CHECK(std::fabs(up[7] - 30.f) < 1e-5f);
}

TEST(LevelPip, CadenceEntryZoomAndReentry) {
    Cadence cadence;
    cadence.setInterval(3);
    bool reset = false;
    CHECK(!cadence.updateDue(10, false, false, false, reset)); // inactive
    CHECK(cadence.updateDue(10, true, true, false, reset));    // entry
    CHECK(reset);
    CHECK(!cadence.updateDue(11, true, false, false, reset));
    CHECK(!cadence.updateDue(12, true, false, false, reset));
    CHECK(cadence.updateDue(13, true, false, false, reset));    // interval
    CHECK(!reset);
    CHECK(cadence.updateDue(14, true, false, true, reset));     // zoom change
    CHECK(reset);
    CHECK(!cadence.updateDue(15, false, false, false, reset));  // exit
    CHECK(cadence.updateDue(20, true, true, false, reset));     // re-entry
    CHECK(reset);
}

TEST(LevelPip, InvalidBoundsRejected) {
    const std::vector<float> src(16, 0.f);
    std::vector<float> dst(4, 0.f);
    std::string error;
    CHECK(!resolve(src.data(), 4, 4, Rect{3, 3, 2, 2}, dst.data(), 2, 2, error));
    CHECK_EQ(error, "pip_bad_sampling_bounds");
    CHECK(!resolve(src.data(), 4, 4, Rect{0, 0, 4, 4}, nullptr, 2, 2, error));
    CHECK_EQ(error, "pip_bad_destination");
}
} // namespace
