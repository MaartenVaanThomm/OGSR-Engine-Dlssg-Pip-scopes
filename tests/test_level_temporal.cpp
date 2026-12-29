#include "mini_test.h"

#include "../ogsr_engine/Include/level_temporal.h"
#include "../ogsr_engine/Include/level_temporal_shader.h"
#include "../ogsr_engine/Include/level_grade_shader.h"

#include <d3dcompiler.h>
#pragma comment(lib, "d3dcompiler.lib")

#include <cmath>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

// CPU tests for the N8 M1 1E main temporal resolve: still, pan,
// disocclusion, camera cut, wrong jitter phase and history warm-up.

namespace {
using namespace level_temporal;

std::vector<float> Gray(std::initializer_list<float> v) {
    std::vector<float> out;
    for (float f : v) { out.push_back(f); out.push_back(f); out.push_back(f); }
    return out;
}

Input Base(const std::vector<float>& cur, const std::vector<float>& hist, int w, int h) {
    Input in{};
    in.current = cur.data();
    in.history = hist.data();
    static constexpr uint32_t worldIds[] = {1, 1, 1, 1};
    in.currentId = worldIds;
    in.historyId = worldIds;
    in.width = w;
    in.height = h;
    in.historyValid = true;
    in.generation = 1;
    in.historyGeneration = 1;
    return in;
}

TEST(LevelTemporal, StillPixelBlendsHistoryExactly) {
    const auto cur = Gray({10.f, 20.f});
    const auto hist = Gray({10.f, 20.f});
    Input in = Base(cur, hist, 2, 1);
    std::vector<float> out(6, 0.f);
    bool used[2] = {false, false};
    std::string error;
    CHECK(resolve(in, out.data(), used, error));
    CHECK(used[0] && used[1]);
    CHECK(std::fabs(out[0] - 10.f) < 1e-5f);
    CHECK(std::fabs(out[3] - 20.f) < 1e-5f);
}

TEST(LevelTemporal, WarmupFrameReturnsCurrentWithoutHistory) {
    const auto cur = Gray({5.f, 7.f});
    Input in = Base(cur, cur, 2, 1);
    in.historyValid = false;
    in.history = nullptr;
    in.currentId = nullptr;
    in.historyId = nullptr;
    std::vector<float> out(6, 0.f);
    bool used[2] = {true, true};
    std::string error;
    CHECK(resolve(in, out.data(), used, error));
    CHECK(!used[0] && !used[1]);
    CHECK(std::fabs(out[0] - 5.f) < 1e-5f && std::fabs(out[3] - 7.f) < 1e-5f);
}

TEST(LevelTemporal, PanReprojectsToPreviousPixel) {
    float vel[2] = {0.f, 0.f};
    int px = -1, py = -1;
    // Moving right by one pixel in a 4-wide image: velocity x = 2/4 = 0.5.
    vel[0] = 0.5f;
    reproject(2, 0, vel, 4, 1, px, py);
    CHECK_EQ(px, 1);
    CHECK_EQ(py, 0);
    // NDC y grows up, pixel y grows down: moving up also lands one row back.
    vel[0] = 0.f; vel[1] = 0.5f;
    reproject(0, 1, vel, 4, 4, px, py);
    CHECK_EQ(px, 0);
    CHECK_EQ(py, 2);
}

TEST(LevelTemporal, PanSamplesShiftedHistory) {
    // History gradient; zero current variation so the clamp keeps history.
    const auto cur = Gray({50.f, 50.f, 50.f, 50.f});
    const auto hist = Gray({50.f, 50.f, 50.f, 50.f});
    std::vector<float> vel(4 * 2, 0.f);
    for (int x = 0; x < 4; ++x) vel[x * 2] = 0.5f; // one pixel at width 4
    Input in = Base(cur, hist, 4, 1);
    in.velocity = vel.data();
    in.historyWeight = 1.f;
    std::vector<float> out(12, 0.f);
    bool used[4] = {false, false, false, false};
    std::string error;
    CHECK(resolve(in, out.data(), used, error));
    CHECK(used[1] && used[2] && used[3]);
    CHECK(!used[0]); // reprojects to x=-1: disoccluded edge falls back
    CHECK(std::fabs(out[0] - 50.f) < 1e-5f);
}

TEST(LevelTemporal, DisocclusionFallsBackToCurrent) {
    const auto cur = Gray({30.f, 30.f});
    const auto hist = Gray({90.f, 90.f});
    std::vector<float> vel = {10.f, 0.f, 10.f, 0.f}; // far outside the image
    Input in = Base(cur, hist, 2, 1);
    in.velocity = vel.data();
    std::vector<float> out(6, 0.f);
    bool used[2] = {true, true};
    std::string error;
    CHECK(resolve(in, out.data(), used, error));
    CHECK(!used[0] && !used[1]);
    CHECK(std::fabs(out[0] - 30.f) < 1e-5f);
}

TEST(LevelTemporal, InBoundsHudWorldCrossingsRejectHistoryInBothDirections) {
    const auto cur = Gray({0.f, 8.f, 2.f, 10.f});
    const auto hist = Gray({1.f, 8.f, 2.f, 9.f});
    const uint32_t ids[] = {0xf0000001u, 42u, 0xe0000001u, 43u};
    const float vel[] = {0.f, 0.f, .5f, 0.f, -.5f, 0.f, 0.f, 0.f};
    Input in = Base(cur, hist, 4, 1);
    in.currentId = ids;
    in.historyId = ids;
    in.velocity = vel;
    std::vector<float> out(12, 0.f);
    bool used[4] = {};
    std::string error;
    CHECK(resolve(in, out.data(), used, error));
    CHECK(used[0] && !used[1] && !used[2] && used[3]);
    CHECK_EQ(out[3], 8.f); // World at x=1 reprojects to equipment at x=0.
    CHECK_EQ(out[6], 2.f); // Hands at x=2 reproject to world at x=3.
}

TEST(LevelTemporal, StableSurfaceClassesKeepHistory) {
    const auto cur = Gray({0.f, 10.f, 0.f, 10.f, 0.f, 10.f});
    const auto hist = Gray({5.f, 5.f, 5.f, 5.f, 5.f, 5.f});
    const uint32_t ids[] = {0u, 42u, 0x40000001u, 0x80000001u, 0xe0000001u, 0xf0000001u};
    Input in = Base(cur, hist, 6, 1);
    in.currentId = ids;
    in.historyId = ids;
    std::vector<float> out(18, 0.f);
    bool used[6] = {};
    std::string error;
    CHECK(resolve(in, out.data(), used, error));
    for (int i = 0; i < 6; ++i) {
        CHECK(used[i]);
        // Updated from 4.5/5.5 (fixed 0.9) to 4.625/5.375 (R4 cap 0.925, zero motion).
        CHECK(std::fabs(out[i * 3] - (i % 2 == 0 ? 4.625f : 5.375f)) < 1e-5f);
    }
}

TEST(LevelTemporal, JitterDeltaUsesNdcSignsAndMagnitude) {
    const Jitter previous{-.25f, -.125f};
    const Jitter current{.25f, .375f};
    const Jitter delta = jitterDeltaNdc(current, &previous, 4, 8);
    CHECK_EQ(delta.x, .25f);
    CHECK_EQ(delta.y, -.125f);

    const Jitter missing = jitterDeltaNdc(current, nullptr, 4, 8);
    CHECK_EQ(missing.x, 0.f);
    CHECK_EQ(missing.y, 0.f);
}

TEST(LevelTemporal, ResolveCompensatesWorldButPreservesHudAndSky) {
    const auto cur = Gray({1.f, 2.f, 3.f, 4.f, 5.f, 6.f, 7.f, 8.f, 9.f});
    const auto hist = Gray({2.f, 3.f, 4.f, 5.f, 6.f, 7.f, 8.f, 9.f, 8.f});
    float velocity[18] = {};
    const Jitter previous{-.375f, -.375f};
    const Jitter current{.375f, .375f};
    const auto delta = jitterDeltaNdc(current, &previous, 3, 3);
    velocity[8] = delta.x;
    velocity[9] = delta.y;
    uint32_t ids[9] = {};
    Input in = Base(cur, hist, 3, 3);
    in.currentId = in.historyId = ids;
    in.velocity = velocity;
    in.historyWeight = 1.f;
    float out[27] = {};
    std::string error;
    for (const uint32_t id : {42u, 0x40000001u, 0x80000001u, 0xc0000001u,
                              0u, 0xe0000001u, 0xf0000001u}) {
        for (auto& pixelId : ids)
            pixelId = id;
        in.worldJitterDeltaNdc = delta;
        CHECK(resolve(in, out, nullptr, error));
        // World compensates to zero motion and taps the centre (6).
        // Sky/HUD keep uncompensated motion (0.5, -0.5) whose large change from
        // prevMag=0 drops R4 mag weight to 0, returning current (5).
        CHECK_EQ(out[12], id != 0 && !isHudSurface(id) ? 6.f : 5.f);
        // Zero compensation with matched prevMag isolates bilinear + bicubic at
        // (0.25, 0.25), distinct from compensated centre (6).
        const float uncompVel[2] = {delta.x, delta.y};
        const float matchedMag = computeMotionMag(uncompVel);
        std::vector<float> prevMags(9, matchedMag);
        in.historyMotionMag = prevMags.data();
        in.worldJitterDeltaNdc = jitterDeltaNdc({}, nullptr, 3, 3);
        CHECK(resolve(in, out, nullptr, error));
        const float bil = (2.f * 0.75f + 3.f * 0.25f) * 0.75f
                        + (5.f * 0.75f + 6.f * 0.25f) * 0.25f;
        const float expected = smaaBicubicFilter(2.f, 8.f, 4.f, 6.f, 5.f, bil, 0.25f, 0.25f);
        CHECK(std::fabs(out[12] - expected) < 1e-4f);
        in.historyMotionMag = nullptr;
    }
}

TEST(LevelTemporal, ResolvePreservesZeroWorldVelocity) {
    const auto cur = Gray({1.f, 2.f, 3.f, 4.f, 5.f, 6.f, 7.f, 8.f, 9.f});
    const auto hist = Gray({2.f, 3.f, 4.f, 5.f, 6.f, 7.f, 8.f, 9.f, 8.f});
    const float velocity[18] = {};
    const uint32_t ids[9] = {42u, 42u, 42u, 42u, 42u, 42u, 42u, 42u, 42u};
    Input in = Base(cur, hist, 3, 3);
    in.currentId = in.historyId = ids;
    in.velocity = velocity;
    in.worldJitterDeltaNdc = {.5f, -.5f};
    in.historyWeight = 1.f;
    float out[27] = {};
    std::string error;
    CHECK(resolve(in, out, nullptr, error));
    CHECK_EQ(out[12], 6.f); // Zero motion retains the centre history tap.
}

TEST(LevelTemporal, WarmHistoryRequiresSurfaceData) {
    const auto cur = Gray({1.f});
    Input in = Base(cur, cur, 1, 1);
    in.historyId = nullptr;
    float out[3] = {};
    std::string error;
    CHECK(!resolve(in, out, nullptr, error));
    CHECK_EQ(error, "temporal_missing_surface");
}

TEST(LevelTemporal, StaleHistoryClampedToNeighbourhood) {
    const auto cur = Gray({10.f, 10.f, 10.f});
    const auto hist = Gray({1000.f, 1000.f, 1000.f});
    Input in = Base(cur, hist, 3, 1);
    std::vector<float> out(9, 0.f);
    std::string error;
    CHECK(resolve(in, out.data(), nullptr, error));
    // History clamps to the neighbourhood max (10), so no ghost survives.
    CHECK(std::fabs(out[4] - 10.f) < 1e-5f);
}

TEST(LevelTemporal, WrongJitterPhaseRejected) {
    const auto cur = Gray({1.f});
    Input in = Base(cur, cur, 1, 1);
    in.jitterPhase = 3;
    in.expectedJitterPhase = 4;
    std::vector<float> out(3, 0.f);
    std::string error;
    CHECK(!resolve(in, out.data(), nullptr, error));
    CHECK_EQ(error, "temporal_wrong_jitter_phase");
}

TEST(LevelTemporal, CutHistoryRejectedByGeneration) {
    const auto cur = Gray({1.f});
    Input in = Base(cur, cur, 1, 1);
    in.generation = 2;      // after a cut
    in.historyGeneration = 1; // history from before the cut
    in.worldJitterDeltaNdc = {.5f, -.5f};
    std::vector<float> out(3, 0.f);
    std::string error;
    CHECK(!resolve(in, out.data(), nullptr, error));
    CHECK_EQ(error, "temporal_stale_history");
    // The cut frame itself warms up instead of blending.
    in.historyValid = false;
    in.history = nullptr;
    CHECK(resolve(in, out.data(), nullptr, error));
    CHECK(std::fabs(out[0] - 1.f) < 1e-5f);
}

TEST(LevelTemporal, BilinearHistorySamplesFourKnownTexels) {
    // 3x3 image where current spans [0, 100] so 3x3 clamp never clips history.
    const auto cur = Gray({0.f, 50.f, 100.f,
                           50.f, 50.f, 50.f,
                           0.f, 50.f, 100.f});
    const auto hist = Gray({10.f, 30.f, 0.f,
                            50.f, 90.f, 0.f,
                            0.f, 0.f, 0.f});
    // Centre pixel (1,1) moves so prev = (0.25, 0.75):
    //   vel.x = (1 - 0.25) * 2 / 3 = 0.5
    //   vel.y = (0.75 - 1) * 2 / 3 = -1/6
    std::vector<float> vel(18, 0.f);
    vel[8] = 0.5f;
    vel[9] = -1.f / 6.f;
    const float prevMag = computeMotionMag(&vel[8]);
    std::vector<float> prevMags(9, prevMag);
    uint32_t ids[9];
    for (auto& id : ids) id = 7u;
    Input in = Base(cur, hist, 3, 3);
    in.currentId = in.historyId = ids;
    in.velocity = vel.data();
    in.historyMotionMag = prevMags.data();
    in.historyWeight = 1.f;
    std::vector<float> out(27, 0.f);
    std::vector<float> outMag(9, -1.f);
    bool used[9] = {};
    std::string error;
    CHECK(resolve(in, out.data(), used, error, outMag.data()));
    CHECK(used[4]);
    const float bil = (10.f * 0.75f + 30.f * 0.25f) * 0.25f
                    + (50.f * 0.75f + 90.f * 0.25f) * 0.75f;
    const float expected = smaaBicubicFilter(50.f, 50.f, 50.f, 50.f, 50.f, bil, 0.25f, 0.75f);
    CHECK(std::fabs(out[12] - expected) < 1e-4f);
    CHECK(std::fabs(outMag[4] - prevMag) < 1e-5f);
}

TEST(LevelTemporal, HudCrossingRejectedOnEachOfFourBilinearTaps) {
    const auto cur = Gray({0.f, 0.f, 0.f,
                           0.f, 40.f, 0.f,
                           0.f, 0.f, 0.f});
    const auto hist = Gray({20.f, 20.f, 20.f,
                            20.f, 20.f, 20.f,
                            20.f, 20.f, 20.f});
    // Centre (1,1) reprojects to (0.5, 0.5), hitting taps (0,0), (1,0), (0,1), (1,1).
    std::vector<float> vel(18, 0.f);
    vel[8] = 1.f / 3.f;
    vel[9] = -1.f / 3.f;
    const float matchedMag = computeMotionMag(&vel[8]);
    std::vector<float> prevMags(9, matchedMag);
    uint32_t curIds[9];
    for (auto& id : curIds) id = 10u; // world
    const int taps[4] = {0, 1, 3, 4};
    for (int t : taps) {
        uint32_t histIds[9];
        for (auto& id : histIds) id = 10u;
        histIds[t] = 0xf0000001u; // flip exactly one bilinear tap to HUD
        Input in = Base(cur, hist, 3, 3);
        in.currentId = curIds;
        in.historyId = histIds;
        in.velocity = vel.data();
        in.historyMotionMag = prevMags.data();
        float out[27] = {};
        float outMag[9] = {};
        bool used[9] = {};
        std::string error;
        CHECK(resolve(in, out, used, error, outMag));
        CHECK(!used[4]);
        CHECK_EQ(out[12], 40.f);
        CHECK_EQ(outMag[4], 0.f);
    }
    // Reverse direction: HUD pixel reprojecting where one tap is world.
    for (auto& id : curIds) id = 0xe0000001u;
    uint32_t histIds[9];
    for (auto& id : histIds) id = 0xe0000001u;
    histIds[4] = 10u;
    Input in = Base(cur, hist, 3, 3);
    in.currentId = curIds;
    in.historyId = histIds;
    in.velocity = vel.data();
    in.historyMotionMag = prevMags.data();
    float out[27] = {};
    bool used[9] = {};
    std::string error;
    CHECK(resolve(in, out, used, error));
    CHECK(!used[4]);
    CHECK_EQ(out[12], 40.f);
}

TEST(LevelTemporal, BorderZeroFractionKeepsHistorySubpixelOobRejects) {
    const auto cur = Gray({10.f, 20.f, 30.f, 40.f});
    const auto hist = Gray({10.f, 20.f, 30.f, 40.f});
    // 2x2 image: bottom-right (1,1) with zero velocity keeps history (fx=fy=0).
    Input in = Base(cur, hist, 2, 2);
    float out[12] = {};
    bool used[4] = {};
    std::string error;
    CHECK(resolve(in, out, used, error));
    CHECK(used[0] && used[1] && used[2] && used[3]);
    // Subpixel shift past the right border (prevX = 1.1) rejects only col 1.
    const float vel[] = {0.f, 0.f, -0.1f, 0.f, 0.f, 0.f, -0.1f, 0.f};
    in.velocity = vel;
    CHECK(resolve(in, out, used, error));
    CHECK(!used[1] && !used[3]);
}

TEST(LevelTemporal, BicubicFilterCornerCases) {
    // At f = (0, 0), filter returns prev verbatim regardless of neighbours.
    CHECK(std::fabs(smaaBicubicFilter(0.f, 100.f, 0.f, 100.f, 50.f, 17.f, 0.f, 0.f) - 17.f) < 1e-6f);
    // At f = (0.5, 0.5), w = 0.468 * (-0.25) = -0.117, cw = -0.234, den = 0.766.
    // On a sharp peak (center=10, cross=0, prev=5): prev + (0.234/0.766)*(10 - 0).
    const float expected = 5.f + (0.234f / 0.766f) * 10.f;
    CHECK(std::fabs(smaaBicubicFilter(0.f, 0.f, 0.f, 0.f, 10.f, 5.f, 0.5f, 0.5f) - expected) < 1e-4f);
    // Flat region preserves prev.
    CHECK(std::fabs(smaaBicubicFilter(7.f, 7.f, 7.f, 7.f, 7.f, 7.f, 0.5f, 0.5f) - 7.f) < 1e-6f);
}

TEST(LevelTemporal, ClosestDepthSelectsForegroundVelocityOnSkyEdge) {
    // 3x3: centre (1,1) is sky (id=0, depth=1.0, own velocity=0).
    // Right neighbour (2,1) is closer foliage (id=0x2d55, depth=0.4, vel = 1px right + jitter delta).
    // Current spans [10, 80] so 3x3 clamp keeps history values intact.
    auto curWide = Gray({10.f, 80.f, 10.f,
                         10.f, 10.f, 10.f,
                         10.f, 10.f, 10.f});
    const auto hist = Gray({10.f, 10.f, 10.f,
                            20.f, 80.f, 10.f,
                            10.f, 10.f, 10.f});
    const float depth[9] = {1.f, 1.f, 1.f,
                            1.f, 1.f, 0.4f,
                            1.f, 1.f, 1.f};
    uint32_t curIds[9] = {0u, 0u, 0u,
                          0u, 0u, 0x2d55u,
                          0u, 0u, 0u};
    uint32_t histIds[9] = {};
    const Jitter delta{0.2f, -0.1f};
    std::vector<float> vel(18, 0.f);
    // Foliage writer moves +1 px in x (NDC = 2/3) plus jitter delta.
    vel[5 * 2] = 2.f / 3.f + delta.x;
    vel[5 * 2 + 1] = delta.y;
    const float physVel[2] = {2.f / 3.f, 0.f};
    std::vector<float> prevMags(9, computeMotionMag(physVel));
    Input in = Base(curWide, hist, 3, 3);
    in.currentId = curIds;
    in.historyId = histIds;
    in.depth = depth;
    in.velocity = vel.data();
    in.historyMotionMag = prevMags.data();
    in.worldJitterDeltaNdc = delta;
    in.historyWeight = 1.f;
    float out[27] = {};
    bool used[9] = {};
    std::string error;
    CHECK(resolve(in, out, used, error));
    CHECK(used[4]);
    // Sky pixel (1,1) inherited foliage's compensated velocity (2/3, 0) -> prev=(0,1)=20,
    // NOT its own zero velocity -> (1,1)=80.
    CHECK(std::fabs(out[4 * 3] - 20.f) < 1e-4f);

    // If the closer neighbour is HUD with pure jitter-valued motion (no delta strip),
    // the selected velocity is kept uncompensated; verify offset selects (2,1).
    curIds[5] = 0xf0000001u;
    int ox = 0, oy = 0;
    selectClosestDepthOffset(1, 1, depth, 3, 3, ox, oy);
    CHECK_EQ(ox, 1);
    CHECK_EQ(oy, 0);
    // With HUD writer at (2,1) holding vel=(2/3, 0) and delta=(2/3, 0), NOT stripping
    // delta still lands at prev=(0,1)=20 (whereas stripping would stay at (1,1)=80).
    for (auto& id : histIds) id = 0xf0000001u;
    curIds[4] = 0xf0000001u;
    vel[5 * 2] = 2.f / 3.f;
    vel[5 * 2 + 1] = 0.f;
    in.worldJitterDeltaNdc = {2.f / 3.f, 0.f};
    CHECK(resolve(in, out, used, error));
    CHECK(used[4]);
    CHECK(std::fabs(out[4 * 3] - 20.f) < 1e-4f);
}

TEST(LevelTemporal, CameraCutStoresItsMotionOnlyInsideTheOldPicture) {
    // Two pixels, both moving right by one: the left one comes from outside.
    const auto jump = Gray({.25f, .25f}), next = Gray({.75f, .25f});
    const float right[4] = {1.f, 0.f, 1.f, 0.f}, still[4] = {};
    for (const bool cut : {true, false}) {
        std::string error;
        float colour[6]{}, mag[2]{-1.f, -1.f};
        Input in = Base(jump, jump, 2, 1);
        in.historyValid = false;
        in.cameraCut = cut;
        in.velocity = right;
        CHECK(resolve(in, colour, nullptr, error, mag));
        CHECK_EQ(mag[0], 0.f);
        CHECK(std::fabs(mag[1] - (cut ? std::sqrt(5.f) : 0.f)) < 1e-6f);
        CHECK_EQ(colour[0], .25f); // no history in the picture itself
        // Next frame, camera still: a pixel with stored motion takes no history.
        const auto swapped = Gray({.25f, .75f});
        const std::vector<float> history(colour, colour + 6);
        for (int pixel = 0; pixel < 2; ++pixel) {
            Input step = Base(pixel ? swapped : next, history, 2, 1);
            step.velocity = still;
            step.historyMotionMag = mag;
            float out[6]{}, outMag[2]{};
            CHECK(resolve(step, out, nullptr, error, outMag));
            const bool ignored = cut && pixel == 1;
            CHECK(std::fabs(out[pixel * 3] - (ignored ? .75f : .75f * .075f + .25f * .925f)) < 1e-5f);
            CHECK_EQ(outMag[pixel], 0.f);
        }
    }
    const std::string_view text(level_temporal_shader::source);
    CHECK(text.find("if (historyValid == 2u)") != std::string_view::npos);
}

TEST(LevelTemporal, MotionMagWeightingAtZeroSmallAndLargeChange) {
    // Zero velocity -> cap 0.925.
    const float v0[2] = {0.f, 0.f};
    const float m0 = computeMotionMag(v0);
    CHECK_EQ(m0, 0.f);
    CHECK(std::fabs(computeHistoryWeight(kHistoryWeight, m0, m0) - 0.925f) < 1e-6f);

    // Equal non-zero velocity -> cap 0.925.
    const float v1[2] = {0.02f, -0.01f};
    const float m1 = computeMotionMag(v1);
    CHECK(std::fabs(computeHistoryWeight(kHistoryWeight, m1, m1) - 0.925f) < 1e-6f);

    // Small change: delta = 0.0025, sqrt(delta)*8 = 0.4, weight = 0.925 * 0.6 = 0.555.
    const float mSmall = std::sqrt(5.f * 0.0025f);
    CHECK(std::fabs(computeHistoryWeight(kHistoryWeight, mSmall, 0.f) - 0.555f) < 1e-5f);

    // Large change: delta >= 1/64 -> weight drops cleanly to 0.
    const float mLarge = std::sqrt(5.f * 0.05f);
    CHECK_EQ(computeHistoryWeight(kHistoryWeight, mLarge, 0.f), 0.f);
}

TEST(LevelTemporal, ShaderSourceContainsR4ParityFilter) {
    const std::string_view src(level_temporal_shader::source);
    CHECK(src.find("smaaBicubicFilter") != std::string_view::npos);
    CHECK(src.find("selectClosestDepthOffset") != std::string_view::npos);
    CHECK(src.find("computeMotionMag") != std::string_view::npos);
    CHECK(src.find("computeHistoryWeight") != std::string_view::npos);
    CHECK(src.find("isValidVelocity") != std::string_view::npos);
    CHECK(src.find("t_depth") != std::string_view::npos);
    CHECK(src.find("t_historyMotionMag") != std::string_view::npos);
    CHECK(src.find("SV_Target2") != std::string_view::npos);
    CHECK(src.find("0.468f") != std::string_view::npos);
    CHECK(src.find("8.0f") != std::string_view::npos);
    CHECK(src.find("hud != t_historyHud.Load(int3(p00, 0))") != std::string_view::npos);
    CHECK(src.find("hud != t_historyHud.Load(int3(p10, 0))") != std::string_view::npos);
    CHECK(src.find("hud != t_historyHud.Load(int3(p01, 0))") != std::string_view::npos);
    CHECK(src.find("hud != t_historyHud.Load(int3(p11, 0))") != std::string_view::npos);
    CHECK(src.find("any(!isfinite(v))") != std::string_view::npos);
    CHECK(src.find("!isfinite(prevMag) || prevMag < 0.0f") != std::string_view::npos);
    CHECK(src.find("current.a") != std::string_view::npos);
}

TEST(LevelTemporal, BicubicAsymmetricAxisAndFractionPairing) {
    // Distinct cross values (top=10, bottom=90, left=20, right=60, center=50)
    // and asymmetric fractions fx=0.25, fy=0.75 catch swapping (top,bottom)<->(left,right)
    // or fx<->fy inside smaaBicubicFilter.
    const auto cur = Gray({0.f, 10.f, 100.f,
                           20.f, 50.f, 60.f,
                           0.f, 90.f, 100.f});
    const auto hist = Gray({15.f, 25.f, 0.f,
                            45.f, 85.f, 0.f,
                            0.f, 0.f, 0.f});
    std::vector<float> vel(18, 0.f);
    vel[8] = 0.5f;         // prevX = 1 - 0.5 * 1.5 = 0.25 (fx = 0.25)
    vel[9] = -1.f / 6.f;   // prevY = 1 - (1/6) * 1.5 = 0.75 (fy = 0.75)
    std::vector<float> prevMags(9, computeMotionMag(&vel[8]));
    uint32_t ids[9];
    for (auto& id : ids) id = 7u;
    Input in = Base(cur, hist, 3, 3);
    in.currentId = in.historyId = ids;
    in.velocity = vel.data();
    in.historyMotionMag = prevMags.data();
    in.historyWeight = 1.f;
    float out[27] = {};
    bool used[9] = {};
    std::string error;
    CHECK(resolve(in, out, used, error));
    CHECK(used[4]);
    const float bil = (15.f * 0.75f + 25.f * 0.25f) * 0.25f
                    + (45.f * 0.75f + 85.f * 0.25f) * 0.75f;
    const float fx = 0.25f, fy = 0.75f;
    const float wx = 0.468f * (fx * fx - fx);
    const float wy = 0.468f * (fy * fy - fy);
    const float lr = 20.f * 0.75f + 60.f * 0.25f;
    const float tb = 10.f * 0.25f + 90.f * 0.75f;
    const float cw = wx + wy;
    const float expected = (lr * wx + tb * wy + (1.f + cw) * 50.f - cw * 50.f) / (1.f + cw);
    // Replace previous_center term explicitly:
    const float exact = (lr * wx + tb * wy + (1.f + cw) * bil - cw * 50.f) / (1.f + cw);
    (void)expected;
    CHECK(std::fabs(out[12] - exact) < 1e-4f);
    // Verify swapped axis/fraction values would materially differ.
    const float swapped = smaaBicubicFilter(20.f, 60.f, 10.f, 90.f, 50.f, bil, fx, fy);
    CHECK(std::fabs(exact - swapped) > 1.0f);
}

TEST(LevelTemporal, BorderOobAllFourSidesAndHugeVelocity) {
    const auto cur = Gray({10.f, 20.f, 30.f, 40.f});
    const auto hist = Gray({10.f, 20.f, 30.f, 40.f});
    uint32_t ids[4] = {1u, 1u, 1u, 1u};
    Input in = Base(cur, hist, 2, 2);
    in.currentId = in.historyId = ids;
    float out[12] = {};
    float outMag[4] = {};
    bool used[4] = {};
    std::string error;

    // Top OOB (prevY = -0.1): vel.y = -0.1 on row 0 -> rejected.
    const float vTop[8] = {0.f, -0.1f, 0.f, -0.1f, 0.f, 0.f, 0.f, 0.f};
    in.velocity = vTop;
    CHECK(resolve(in, out, used, error, outMag));
    CHECK(!used[0] && !used[1] && used[2] && used[3]);
    CHECK_EQ(outMag[0], 0.f);

    // Bottom OOB (prevY = 1.1): vel.y = +0.1 on row 1 -> rejected.
    const float vBot[8] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.1f, 0.f, 0.1f};
    in.velocity = vBot;
    CHECK(resolve(in, out, used, error, outMag));
    CHECK(used[0] && used[1] && !used[2] && !used[3]);
    CHECK_EQ(outMag[2], 0.f);

    // Left OOB (prevX = -0.1): vel.x = +0.1 on col 0 -> rejected.
    const float vLeft[8] = {0.1f, 0.f, 0.f, 0.f, 0.1f, 0.f, 0.f, 0.f};
    in.velocity = vLeft;
    CHECK(resolve(in, out, used, error, outMag));
    CHECK(!used[0] && used[1] && !used[2] && used[3]);

    // Huge finite velocity (1e30f) must degrade cleanly with no int-cast UB.
    const float vHuge[8] = {1e30f, -1e30f, 3.0f, 0.f, 0.f, 3.0f, 2.5f, 2.5f};
    in.velocity = vHuge;
    CHECK(resolve(in, out, used, error, outMag));
    for (int i = 0; i < 4; ++i) {
        CHECK(!used[i]);
        CHECK_EQ(outMag[i], 0.f);
        CHECK_EQ(out[i * 3], cur[i * 3]);
    }
}

TEST(LevelTemporal, ClosestDepthTieBreakInitialOneAndBorderClamp) {
    // Initial depth 1.0f: a neighbour at 0.95f beats 1.0f.
    const float d95[9] = {1.f, 1.f, 1.f,
                          1.f, 1.f, 1.f,
                          1.f, 0.95f, 1.f};
    int ox = 0, oy = 0;
    selectClosestDepthOffset(1, 1, d95, 3, 3, ox, oy);
    CHECK_EQ(ox, 0);
    CHECK_EQ(oy, 1);

    // Equal-depth tie prefers the earlier row-major tap (strict '<', not '<=').
    const float dTie[9] = {1.f, 0.5f, 1.f,
                           0.5f, 0.8f, 0.5f,
                           1.f, 0.5f, 1.f};
    selectClosestDepthOffset(1, 1, dTie, 3, 3, ox, oy);
    CHECK_EQ(ox, 0);
    CHECK_EQ(oy, -1);

    // Border clamp at (0, 0): out-of-bounds (-1,-1) clamps to (0,0), so centre wins on tie.
    const float dBorder[9] = {0.5f, 0.5f, 1.f,
                              0.5f, 1.f, 1.f,
                              1.f, 1.f, 1.f};
    selectClosestDepthOffset(0, 0, dBorder, 3, 3, ox, oy);
    CHECK_EQ(ox, -1);
    CHECK_EQ(oy, -1);
}

TEST(LevelTemporal, WorldAndSkyCentreWithHudClosestNeighbour) {
    // Pins Finding 3 current behaviour (matches unmasked R4 postprocess_taa.ps):
    // When a world/sky pixel (hud=0) sits next to a closer compressed-depth HUD pixel
    // (0xf0000001u, depth=0.01f), selectClosestDepthOffset picks the HUD neighbour,
    // does NOT strip worldJitterDeltaNdc (writer is HUD), stores mag(V_hud), and
    // accepts background history whenever all contributing history taps have hud==0.
    const auto cur = Gray({10.f, 80.f, 10.f,
                           10.f, 10.f, 10.f,
                           10.f, 10.f, 10.f});
    const auto hist = Gray({10.f, 10.f, 10.f,
                            20.f, 70.f, 10.f,
                            10.f, 10.f, 10.f});
    const float depth[9] = {1.f, 1.f, 1.f,
                            1.f, 0.5f, 0.01f,
                            1.f, 1.f, 1.f};
    uint32_t curIds[9] = {42u, 42u, 42u,
                          42u, 42u, 0xf0000001u,
                          42u, 42u, 42u};
    uint32_t histIds[9] = {42u, 42u, 42u,
                           42u, 42u, 42u,
                           42u, 42u, 42u};
    std::vector<float> vel(18, 0.f);
    vel[5 * 2] = 2.f / 3.f; // HUD writes +1 px without worldJitterDeltaNdc
    const float hudMag = computeMotionMag(&vel[5 * 2]);
    std::vector<float> prevMags(9, hudMag);
    Input in = Base(cur, hist, 3, 3);
    in.currentId = curIds;
    in.historyId = histIds;
    in.depth = depth;
    in.velocity = vel.data();
    in.historyMotionMag = prevMags.data();
    in.worldJitterDeltaNdc = {2.f / 3.f, 0.f}; // would zero vel if wrongly stripped
    in.historyWeight = 1.f;
    float out[27] = {};
    float outMag[9] = {};
    bool used[9] = {};
    std::string error;
    CHECK(resolve(in, out, used, error, outMag));
    CHECK(used[4]);
    CHECK(std::fabs(out[4 * 3] - 20.f) < 1e-4f);
    CHECK(std::fabs(outMag[4] - hudMag) < 1e-5f);

    // Reverse: HUD centre (depth=0.5) next to closer world prop (depth=0.1) picks world MV
    // and strips worldJitterDeltaNdc.
    curIds[4] = 0xf0000001u;
    curIds[5] = 42u;
    for (auto& id : histIds) id = 0xf0000001u;
    vel[5 * 2] = 2.f / 3.f + 0.25f;
    in.worldJitterDeltaNdc = {0.25f, 0.f};
    CHECK(resolve(in, out, used, error, outMag));
    CHECK(used[4]);
    CHECK(std::fabs(out[4 * 3] - 20.f) < 1e-4f);
}

TEST(LevelTemporal, NonUniformHistoryMotionMagSamplesNearestPrev) {
    // Verify resolve() samples historyMotionMag at nearestPrev (round), not (x,y) or (x0,y0),
    // and verify resolve() uses 0.925f cap and intermediate 0.555f weight directly.
    const auto cur = Gray({0.f, 0.f, 0.f,
                           0.f, 0.f, 0.f,
                           0.f, 0.f, 0.f});
    const auto hist = Gray({10.f, 10.f, 10.f,
                            10.f, 10.f, 10.f,
                            10.f, 10.f, 10.f});
    // Use cur range [0, 10] via corner (0,0) so clamp never clips 10.
    auto curRange = Gray({10.f, 0.f, 0.f,
                          0.f, 0.f, 0.f,
                          0.f, 0.f, 0.f});
    // Centre (1,1) moves so prev = (0.6, 1.0) -> x0=0, nearestPrev=(1,1)!
    std::vector<float> vel(18, 0.f);
    vel[4 * 2] = (1.f - 0.6f) * 2.f / 3.f;
    const float curMag = computeMotionMag(&vel[4 * 2]);
    // Set nearestPrev=(1,1) to curMag (so weight = 0.925f), while x0=(0,1) is 0 (huge diff).
    std::vector<float> prevMags(9, 0.f);
    prevMags[4] = curMag;
    uint32_t ids[9];
    for (auto& id : ids) id = 5u;
    Input in = Base(curRange, hist, 3, 3);
    in.currentId = in.historyId = ids;
    in.velocity = vel.data();
    in.historyMotionMag = prevMags.data();
    float out[27] = {};
    bool used[9] = {};
    std::string error;
    CHECK(resolve(in, out, used, error));
    CHECK(used[4]);
    CHECK(std::fabs(out[4 * 3] - 9.25f) < 1e-4f);

    // Move prev to (0.4, 1.0) -> nearestPrev=(0,1), where prevMag=0 differs from curMag.
    // Pick vel.x = 0.0025f so delta=0.0025 -> w = 0.925 * 0.6 = 0.555f when nearestPrev=0.
    vel[4 * 2] = 0.0025f;
    prevMags.assign(9, 0.f);
    prevMags[3] = std::sqrt(5.f * 0.0025f); // (0,1) matches
    vel[4 * 2] = (1.f - 0.4f) * 2.f / 3.f; // prevX=0.4 -> nearest=(0,1), different from (1,1)
    prevMags[4] = computeMotionMag(&vel[4 * 2]); // (1,1) matches, (0,1)=0 mismatches
    CHECK(resolve(in, out, used, error));
    CHECK(used[4]);
    CHECK(std::fabs(out[4 * 3] - 0.f) < 1e-4f); // picked (0,1)=0 -> weight dropped to 0

    // Intermediate resolve() weight = 0.555f at zero prevMag.
    vel[4 * 2] = 0.0025f;
    prevMags.assign(9, 0.f);
    CHECK(resolve(in, out, used, error));
    CHECK(used[4]);
    CHECK(std::fabs(out[4 * 3] - 5.55f) < 1e-4f);
    (void)cur;
}

TEST(LevelTemporal, NonFiniteAndAbsurdInputsDegradeToCurrent) {
    const auto baseCur = Gray({1.f, 2.f, 3.f,
                               4.f, 5.f, 6.f,
                               7.f, 8.f, 9.f});
    const auto baseHist = Gray({2.f, 3.f, 4.f,
                                5.f, 6.f, 7.f,
                                8.f, 9.f, 8.f});
    uint32_t ids[9];
    for (auto& id : ids) id = 42u;
    std::vector<float> vel(18, 0.f);
    vel[4 * 2] = 1.f / 3.f; // prev=(0.5, 1.0), hits p00=(0,1) and p10=(1,1)
    std::vector<float> prevMags(9, computeMotionMag(&vel[4 * 2]));

    auto checkFallback = [&](const char*, const std::vector<float>& c,
                             const std::vector<float>& h, const std::vector<float>& v,
                             const std::vector<float>& pm) {
        Input in = Base(c, h, 3, 3);
        in.currentId = in.historyId = ids;
        in.velocity = v.data();
        in.historyMotionMag = pm.data();
        float out[27] = {};
        float outMag[9] = {99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f};
        bool used[9] = {true, true, true, true, true, true, true, true, true};
        std::string error;
        CHECK(resolve(in, out, used, error, outMag));
        CHECK(!used[4]);
        CHECK_EQ(outMag[4], 0.f);
        if (std::isfinite(c[12])) {
            CHECK_EQ(out[12], c[12]);
        } else {
            CHECK(std::isnan(out[12]) || std::isinf(out[12]));
        }
    };

    const float nan = std::nanf("");
    const float inf = std::numeric_limits<float>::infinity();
    // NaN in one contributing history tap (p10)
    auto hNan = baseHist; hNan[4 * 3] = nan;
    checkFallback("hist_nan", baseCur, hNan, vel, prevMags);
    // Inf in cross neighbour (left)
    auto cInfCross = baseCur; cInfCross[3 * 3] = inf;
    checkFallback("cur_cross_inf", cInfCross, baseHist, vel, prevMags);
    // NaN in diagonal neighbour (0,0)
    auto cNanDiag = baseCur; cNanDiag[0] = nan;
    checkFallback("cur_diag_nan", cNanDiag, baseHist, vel, prevMags);
    // NaN in centre current
    auto cNanCur = baseCur; cNanCur[12] = nan;
    checkFallback("cur_center_nan", cNanCur, baseHist, vel, prevMags);
    // NaN in velocity
    auto vNan = vel; vNan[8] = nan;
    checkFallback("vel_nan", baseCur, baseHist, vNan, prevMags);
    // NaN in prevMag
    auto pmNan = prevMags; pmNan[4] = nan;
    checkFallback("pm_nan", baseCur, baseHist, vel, pmNan);
    // Negative prevMag
    auto pmNeg = prevMags; pmNeg[4] = -0.1f;
    checkFallback("pm_neg", baseCur, baseHist, vel, pmNeg);
}

TEST(LevelTemporal, HudCrossingRejectedReverseAndSkyAllFourTaps) {
    const auto cur = Gray({0.f, 0.f, 0.f,
                           0.f, 40.f, 0.f,
                           0.f, 0.f, 0.f});
    const auto hist = Gray({20.f, 20.f, 20.f,
                            20.f, 20.f, 20.f,
                            20.f, 20.f, 20.f});
    std::vector<float> vel(18, 0.f);
    vel[8] = 1.f / 3.f;
    vel[9] = -1.f / 3.f;
    std::vector<float> prevMags(9, computeMotionMag(&vel[8]));
    const int taps[4] = {0, 1, 3, 4};

    // Reverse HUD -> world across all 4 taps individually
    for (int t : taps) {
        uint32_t curIds[9], histIds[9];
        for (int i = 0; i < 9; ++i) { curIds[i] = 0xe0000001u; histIds[i] = 0xe0000001u; }
        histIds[t] = 42u;
        Input in = Base(cur, hist, 3, 3);
        in.currentId = curIds; in.historyId = histIds;
        in.velocity = vel.data(); in.historyMotionMag = prevMags.data();
        float out[27] = {}; float outMag[9] = {}; bool used[9] = {}; std::string err;
        CHECK(resolve(in, out, used, err, outMag));
        CHECK(!used[4]); CHECK_EQ(out[12], 40.f); CHECK_EQ(outMag[4], 0.f);
    }
    // Sky (id=0) -> HUD across all 4 taps individually
    for (int t : taps) {
        uint32_t curIds[9], histIds[9];
        for (int i = 0; i < 9; ++i) { curIds[i] = 0u; histIds[i] = 0u; }
        histIds[t] = 0xf0000001u;
        Input in = Base(cur, hist, 3, 3);
        in.currentId = curIds; in.historyId = histIds;
        in.velocity = vel.data(); in.historyMotionMag = prevMags.data();
        float out[27] = {}; float outMag[9] = {}; bool used[9] = {}; std::string err;
        CHECK(resolve(in, out, used, err, outMag));
        CHECK(!used[4]); CHECK_EQ(out[12], 40.f); CHECK_EQ(outMag[4], 0.f);
    }
}
} // namespace

// B1: the display-domain temporal pass and every grade variant compile with both R4 curves,
// with the engine's compile flags.
TEST(LevelTemporal, DisplayAndGradeVariantsCompileWithBothCurves)
{
    const auto compile = [](const std::string& text, const D3D_SHADER_MACRO* defines, const char* entry,
        const char* profile) {
        ID3DBlob* code = nullptr;
        ID3DBlob* errors = nullptr;
        const HRESULT hr = D3DCompile(text.data(), text.size(), "b1", defines, nullptr, entry, profile,
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
        if (FAILED(hr))
            mini::Fail(__FILE__, __LINE__, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "compile");
        if (code)
            code->Release();
        if (errors)
            errors->Release();
    };
    const std::string temporal = "#define R5_TAA_DISPLAY\n" + std::string(level_r4_aces_shader::source) +
        level_temporal_shader::source;
    compile(temporal, nullptr, "PSMain", "ps_5_0");
    compile(temporal, nullptr, "PSCopy", "ps_5_0");
    const D3D_SHADER_MACRO all[]{{"R5_GRADE_CAS", "1"}, {"R5_SHAFTS_TERM", "1"}, {"R5_LENS_DISPLAY", "1"},
        {nullptr, nullptr}};
    compile(level_grade_shader::source, all, "PSMain", "ps_5_0");
}
