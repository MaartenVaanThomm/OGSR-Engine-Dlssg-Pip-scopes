#include "mini_test.h"

#include "../ogsr_engine/Include/level_grade.h"

#include <cmath>
#include <string>
#include <vector>

// CPU tests for the N8 M1 1I grading/display/UI contract: single display
// mapping, LUT grading, UI composited after encoding and never mapped,
// order validation as the negative control, independent format selection,
// and the N8 HDR readiness trace in SDR.

namespace {
using namespace level_grade;

TEST(LevelGrade, DisplayMapIsSingleMonotonicMapping) {
    CHECK(std::fabs(displayMap(0.f, 1.f)) < 1e-6f);
    float prev = -1.f;
    for (float v : {0.1f, 0.5f, 1.f, 2.f, 4.f, 16.f}) {
        const float m = displayMap(v, 1.f);
        CHECK(m > prev && m < 1.f);
        prev = m;
    }
    // Highlight above 1.0 is still distinguishable after mapping (SDR
    // readiness trace): 4.0 maps higher than 1.0, nothing pre-clamped.
    CHECK(displayMap(4.f, 1.f) > displayMap(1.f, 1.f) + 0.1f);
    // Applying the map twice gives a different value: double mapping is
    // detectable, and validateOrder rejects it structurally (below).
    CHECK(std::fabs(displayMap(displayMap(1.f, 1.f), 1.f) - displayMap(1.f, 1.f)) > 0.01f);
}

TEST(LevelGrade, LutIdentityAndSwap) {
    // 2-entry LUT: identity, then red/blue swapped.
    const int S = 2;
    std::vector<float> lut(S * S * S * 3);
    auto setLut = [&](bool swap) {
        for (int b = 0; b < S; ++b)
            for (int g = 0; g < S; ++g)
                for (int r = 0; r < S; ++r) {
                    float* e = &lut[((b * S + g) * S + r) * 3];
                    e[0] = static_cast<float>(swap ? b : r);
                    e[1] = static_cast<float>(g);
                    e[2] = static_cast<float>(swap ? r : b);
                }
    };
    float out[3];
    std::string error;
    setLut(false);
    CHECK(applyLut(lut.data(), S, 1.f, 0.f, 0.f, out, error));
    CHECK(std::fabs(out[0] - 1.f) < 1e-6f && std::fabs(out[2]) < 1e-6f);
    setLut(true);
    CHECK(applyLut(lut.data(), S, 1.f, 0.f, 0.f, out, error));
    CHECK(std::fabs(out[0]) < 1e-6f && std::fabs(out[2] - 1.f) < 1e-6f);
}

TEST(LevelGrade, OrderValidationRejectsDoubleMapAndReorderedUi) {
    std::string error;
    CHECK(validateOrder({Stage::Grade, Stage::DisplayMap, Stage::Encode, Stage::Ui}, error));
    CHECK(!validateOrder({Stage::Grade, Stage::DisplayMap, Stage::DisplayMap, Stage::Ui}, error));
    CHECK_EQ(error, "grade_double_display_map");
    CHECK(!validateOrder({Stage::Ui, Stage::Grade, Stage::DisplayMap}, error));
    CHECK_EQ(error, "grade_ui_before_display_map");
    CHECK(!validateOrder({Stage::Grade, Stage::Encode, Stage::DisplayMap}, error));
    CHECK_EQ(error, "grade_encode_before_display_map");
    CHECK(!validateOrder({Stage::Grade, Stage::Ui}, error));
    CHECK_EQ(error, "grade_missing_display_map");
    // UI between display map and encode would be encoded itself: rejected.
    CHECK(!validateOrder({Stage::Grade, Stage::DisplayMap, Stage::Ui, Stage::Encode}, error));
    CHECK_EQ(error, "grade_ui_before_encode");
    CHECK(!validateOrder({Stage::DisplayMap, Stage::Ui, Stage::Encode}, error));
    CHECK_EQ(error, "grade_ui_before_encode");
}

TEST(LevelGrade, UiPassesThroughUnmappedAfterEncoding) {
    // Scene pixel shaded once; UI pixel lands exactly, never tone-mapped.
    float display[3] = {0.f, 0.f, 0.f};
    const float linear[3] = {4.f, 1.f, 0.25f};
    shadePixel(linear, 1.f, display);
    for (int c = 0; c < 3; ++c) CHECK(display[c] > 0.f && display[c] < 1.f);
    float img[3] = {display[0], display[1], display[2]};
    const float ui[3] = {0.9f, 0.1f, 0.5f};
    const float alpha[1] = {1.f};
    CHECK(compositeUi(img, ui, alpha, 1, 1));
    CHECK(std::fabs(img[0] - 0.9f) < 1e-6f);
    CHECK(std::fabs(img[1] - 0.1f) < 1e-6f);
    // Half alpha blends in display space.
    const float half[1] = {0.5f};
    float img2[3] = {0.f, 0.f, 0.f};
    CHECK(compositeUi(img2, ui, half, 1, 1));
    CHECK(!compositeUi(nullptr, ui, half, 1, 1));
    CHECK(std::fabs(img2[0] - 0.45f) < 1e-6f);
}

TEST(LevelGrade, FormatsSelectIndependently) {
    FormatChoice choice;
    std::string error;
    CHECK(selectFormats(Format::R16G16B16A16Float, Format::R8G8B8A8Unorm, choice, error));
    CHECK(choice.scene == Format::R16G16B16A16Float);
    // Changing only the presentation format leaves the scene format alone.
    CHECK(selectFormats(Format::R16G16B16A16Float, Format::B8G8R8A8Unorm, choice, error));
    CHECK(choice.scene == Format::R16G16B16A16Float);
    CHECK(choice.presentation == Format::B8G8R8A8Unorm);
    // An 8-bit scene target cannot carry the HDR chain.
    CHECK(!selectFormats(Format::R8G8B8A8Unorm, Format::R8G8B8A8Unorm, choice, error));
    CHECK_EQ(error, "grade_scene_format_loses_hdr");
    // Neither can a 10-bit UNORM target: it clamps at 1.0 the same way.
    CHECK(!selectFormats(Format::R10G10B10A2Unorm, Format::R8G8B8A8Unorm, choice, error));
    CHECK_EQ(error, "grade_scene_format_loses_hdr");
}

TEST(LevelGrade, LutDomainAndMidpointPinned) {
    // Identity 2-LUT: midpoint interpolates, HDR input clamps at the LUT
    // domain edge (pinned so widening the domain breaks loudly; the HDR
    // path itself uses shadePixel, never the LUT).
    const int S = 2;
    std::vector<float> lut(S * S * S * 3);
    for (int b = 0; b < S; ++b)
        for (int g = 0; g < S; ++g)
            for (int r = 0; r < S; ++r) {
                float* e = &lut[((b * S + g) * S + r) * 3];
                e[0] = static_cast<float>(r); e[1] = static_cast<float>(g); e[2] = static_cast<float>(b);
            }
    float out[3];
    std::string error;
    CHECK(applyLut(lut.data(), S, 0.5f, 0.5f, 0.5f, out, error));
    CHECK(std::fabs(out[0] - 0.5f) < 1e-6f && std::fabs(out[2] - 0.5f) < 1e-6f);
    CHECK(applyLut(lut.data(), S, 4.f, 0.5f, 0.5f, out, error));
    CHECK(std::fabs(out[0] - 1.f) < 1e-6f);
    CHECK(!applyLut(lut.data(), 1, 0.f, 0.f, 0.f, out, error));
    CHECK_EQ(error, "grade_bad_lut");
}

TEST(LevelGrade, SdrReadinessTraceOfHdrHighlight) {
    // N8 readiness in SDR: 4.0 linear highlight -> grade -> single display
    // map -> sRGB encode lands in (0,1), ordered above a 1.0 highlight.
    const float hi[3] = {4.f, 4.f, 4.f}, mid[3] = {1.f, 1.f, 1.f};
    float dHi[3], dMid[3];
    shadePixel(hi, 1.f, dHi);
    shadePixel(mid, 1.f, dMid);
    CHECK(dHi[0] > dMid[0] && dHi[0] < 1.f);
    CHECK(std::fabs(encodeSrgb(0.f)) < 1e-6f);
    CHECK(std::fabs(encodeSrgb(1.f) - 1.f) < 1e-5f);
}
} // namespace
