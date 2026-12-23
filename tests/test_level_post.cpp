#include "mini_test.h"

#include "../ogsr_engine/Include/level_post.h"

#include <cmath>
#include <limits>
#include <string>
#include <vector>

// CPU tests for the N8 M1 1H post contract: FP16-range highlight through
// bloom, blur behaviour, an injected clamp as the negative control, and
// conditional-skip accounting.

namespace {
using namespace level_post;

TEST(LevelPost, HighlightAboveOneSurvivesBloom) {
    // 5x1 image, single 4.0 highlight (FP16 range), rest 0.25.
    Image img = {0.25f, 0.25f, 0.25f,  0.25f, 0.25f, 0.25f,
                 4.f,   4.f,   4.f,    0.25f, 0.25f, 0.25f,
                 0.25f, 0.25f, 0.25f};
    Image out;
    std::string error;
    CHECK(bloom(img, 5, 1, 1.f, 1, 0.5f, out, error));
    CHECK(maxValue(out) > 1.f);          // never clamped to SDR range
    CHECK(maxValue(out) > maxValue(img) * 0.9f);
    // Bloom spreads: the neighbour gained energy over its base value.
    CHECK(out[1 * 3] > 0.25f);
}

TEST(LevelPost, InjectedClampIsDetectable) {
    // The negative control: clamping the bright-pass to 1.0 (the failure
    // the HDR readiness rule says must be caught) changes the result.
    Image img = {4.f, 4.f, 4.f,  0.f, 0.f, 0.f,  0.f, 0.f, 0.f};
    Image good, badBright;
    std::string error;
    CHECK(bloom(img, 3, 1, 1.f, 1, 0.5f, good, error));
    CHECK(brightPass(img, 3, 1, 1.f, badBright, error));
    for (float& v : badBright) if (v > 1.f) v = 1.f; // injected clamp
    Image blurred;
    CHECK(boxBlur(badBright, 3, 1, 1, blurred, error));
    Image bad = img;
    for (size_t i = 0; i < bad.size(); ++i) bad[i] += blurred[i] * 0.5f;
    CHECK(std::fabs(maxValue(good) - maxValue(bad)) > 0.1f);
}

TEST(LevelPost, BlurAveragesAndPreservesConstants) {
    Image flat(4 * 4 * 3, 0.7f), out;
    std::string error;
    CHECK(boxBlur(flat, 4, 4, 2, out, error));
    for (float v : out) CHECK(std::fabs(v - 0.7f) < 1e-6f);
    Image spike(3 * 3 * 3, 0.f);
    spike[(1 * 3 + 1) * 3] = 9.f;
    CHECK(boxBlur(spike, 3, 3, 1, out, error));
    CHECK(std::fabs(out[(1 * 3 + 1) * 3] - 1.f) < 1e-5f); // 9 spread over 3x3
}

TEST(LevelPost, ChainOrderAndSkipAccounting) {
    Image img(2 * 2 * 3, 0.5f);
    std::vector<std::string> log;
    std::string error;
    Chain all;
    CHECK(all.run(img, 2, 2, log, error));
    CHECK_EQ(log.size(), static_cast<size_t>(4));
    CHECK_EQ(log[0], "run:bloom");
    CHECK_EQ(log[1], "run:blur");
    CHECK_EQ(log[2], "skip:ssfx_bloom"); // flag off in R4 by default here
    CHECK_EQ(log[3], "run:dof");
    // Disabled passes leave the image alone and are still accounted for.
    Image img2(2 * 2 * 3, 0.5f);
    const Image before = img2;
    log.clear();
    Chain none;
    none.useBloom = none.useBlur = none.useDofBlur = false;
    CHECK(none.run(img2, 2, 2, log, error));
    CHECK(img2 == before);
    CHECK_EQ(log[0], "skip:bloom");
    CHECK_EQ(log[3], "skip:dof");
}

TEST(LevelPost, BlurRejectsNonFiniteAndBadStrength) {
    Image nanImg(3 * 3 * 3, 0.f), out;
    nanImg[0] = std::numeric_limits<float>::quiet_NaN();
    std::string error;
    CHECK(!boxBlur(nanImg, 3, 3, 1, out, error));
    CHECK_EQ(error, "post_non_finite_input");
    Image img(3 * 3 * 3, 0.5f);
    CHECK(!bloom(img, 3, 3, 1.f, 1, -1.f, out, error));
    CHECK_EQ(error, "post_bad_bloom_strength");
    // Radius 0 is an exact copy.
    CHECK(boxBlur(img, 3, 3, 0, out, error));
    CHECK(out == img);
}

TEST(LevelPost, InvalidInputRejected) {
    Image img(3, 1.f), out;
    std::string error;
    CHECK(!bloom(img, 2, 2, 1.f, 1, 0.5f, out, error)); // size mismatch
    CHECK_EQ(error, "post_bad_brightpass");
    Image nanImg(3 * 3 * 3, 0.f);
    nanImg[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!brightPass(nanImg, 3, 3, 1.f, out, error));
    CHECK_EQ(error, "post_non_finite_input");
}
} // namespace
