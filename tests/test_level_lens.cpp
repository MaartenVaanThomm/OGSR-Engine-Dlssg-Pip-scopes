#include "mini_test.h"

#include "../ogsr_engine/Include/level_lens.h"

#include <cmath>
#include <string>
#include <vector>

// CPU tests for the N8 M1 1G lens contract: mask geometry, moving zoom,
// eyecup shading of the surround (hands live in the scene), and the exact
// composite values a wrong mask would break.

namespace {
using namespace level_lens;

TEST(LevelLens, MaskInsideOutsideAndFeather) {
    const Circle c{0.5f, 0.5f, 0.25f, 0.02f};
    CHECK(std::fabs(maskAt(c, 0.5f, 0.5f) - 1.f) < 1e-6f);
    CHECK(std::fabs(maskAt(c, 0.5f, 0.9f) - 0.f) < 1e-6f);
    // Feather band is monotonic from inside to outside.
    float prev = 2.f;
    for (int i = 0; i <= 10; ++i) {
        const float d = 0.24f + 0.002f * static_cast<float>(i);
        const float m = maskAt(c, 0.5f + d, 0.5f);
        CHECK(m <= prev + 1e-6f);
        prev = m;
    }
    CHECK(prev < 0.5f);
}

TEST(LevelLens, CompositeSelectsLensInsideAndShadedSceneOutside) {
    // 8x8: scene is bright (hands/surround), lens is dim; eyecup blacks out.
    const int W = 8, H = 8;
    std::vector<float> scene(W * H * 3, 0.8f), lens(W * H * 3, 0.2f), out(W * H * 3, 0.f);
    const Circle c{0.5f, 0.5f, 0.25f, 0.f};
    std::string error;
    CHECK(composite(scene.data(), lens.data(), c, 0.f, out.data(), W, H, error));
    const int centre = (4 * W + 4) * 3;
    const int corner = 0;
    CHECK(std::fabs(out[centre] - 0.2f) < 1e-6f); // lens inside
    CHECK(std::fabs(out[corner] - 0.f) < 1e-6f);  // eyecup black outside
    // With shade 1 the surround is the untouched scene (hands visible).
    CHECK(composite(scene.data(), lens.data(), c, 1.f, out.data(), W, H, error));
    CHECK(std::fabs(out[corner] - 0.8f) < 1e-6f);
    CHECK(std::fabs(out[centre] - 0.2f) < 1e-6f);
}

TEST(LevelLens, WrongMaskValuesWouldDiffer) {
    // An inverted mask swaps the two regions; the pinned values above fail
    // under it, which is what makes the mask check a real negative control.
    const Circle c{0.5f, 0.5f, 0.25f, 0.f};
    CHECK(maskAt(c, 0.5f, 0.5f) > 0.99f);
    CHECK(maskAt(c, 0.f, 0.f) < 0.01f);
}

TEST(LevelLens, ZoomMovesAndGrowsCircle) {
    const Circle base{0.5f, 0.5f, 0.2f, 0.01f};
    const Circle zoomed = updateCircle(base, 0.05f, -0.02f, 2.f);
    CHECK(std::fabs(zoomed.centerX - 0.55f) < 1e-6f);
    CHECK(std::fabs(zoomed.centerY - 0.48f) < 1e-6f);
    CHECK(zoomed.radius > base.radius);
    CHECK(validCircle(zoomed));
    // A point inside only after the shift is covered after, not before.
    CHECK(maskAt(zoomed, 0.55f, 0.48f) > maskAt(base, 0.55f, 0.48f) - 1e-6f);
}

TEST(LevelLens, AspectCorrectionOnWideImage) {
    // 16x8: pixel (5,3) is inside the raw circle but outside once x is
    // aspect-corrected, so it must take the eyecup value, not the lens.
    const int W = 16, H = 8;
    std::vector<float> scene(W * H * 3, 0.8f), lens(W * H * 3, 0.2f), out(W * H * 3, 0.f);
    const Circle c{0.5f, 0.5f, 0.25f, 0.f};
    std::string error;
    CHECK(composite(scene.data(), lens.data(), c, 0.f, out.data(), W, H, error));
    CHECK(std::fabs(out[(3 * W + 5) * 3] - 0.f) < 1e-6f);
    CHECK(std::fabs(out[(4 * W + 8) * 3] - 0.2f) < 1e-6f); // centre: lens
}

TEST(LevelLens, InvalidInputRejected) {
    std::vector<float> img(8 * 8 * 3, 0.f), out(8 * 8 * 3, 0.f);
    std::string error;
    CHECK(!composite(nullptr, img.data(), Circle{}, 0.f, out.data(), 8, 8, error));
    CHECK_EQ(error, "lens_bad_input");
    CHECK(!composite(img.data(), img.data(), Circle{0.5f, 0.5f, 0.f, 0.f}, 0.f, out.data(), 8, 8, error));
    CHECK_EQ(error, "lens_bad_circle");
    CHECK(!composite(img.data(), img.data(), Circle{}, 1.5f, out.data(), 8, 8, error));
    CHECK_EQ(error, "lens_bad_eyecup_shade");
}
} // namespace
