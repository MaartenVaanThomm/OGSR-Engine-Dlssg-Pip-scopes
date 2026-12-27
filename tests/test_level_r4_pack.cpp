// S06, S07: byte packing of model directions, as R4 stores and reads them.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"

#include "level_r4_pack.h"

TEST(LevelR4Pack, AxisNormalGivesR4sBytes)
{
    float n[3]{0.f, 0.f, 3.f}; // normalized first
    level_r4_pack::direction(n);
    CHECK_EQ(n[0], 2.f * 127.f / 255.f - 1.f); // a zero component reads -1/255
    CHECK_EQ(n[1], 2.f * 127.f / 255.f - 1.f);
    CHECK_EQ(n[2], 1.f);
    float back[3]{-1.f, 0.f, 0.f};
    level_r4_pack::direction(back);
    CHECK_EQ(back[0], -1.f);
}

TEST(LevelR4Pack, ZeroStaysZeroBeforePacking)
{
    float n[3]{};
    level_r4_pack::direction(n);
    for (float v : n)
        CHECK_EQ(v, 2.f * 127.f / 255.f - 1.f);
}

// The harvest packs a degenerate tangent pair too: each vector by itself, from the source values.
TEST(LevelR4Pack, DegenerateTangentInputsGiveR4sBytes)
{
    const float zeroByte = 2.f * 127.f / 255.f - 1.f;
    const float zero[3]{};
    float out[3]{5.f, 5.f, 5.f};
    level_r4_pack::direction(zero, out);
    for (float v : out)
        CHECK_EQ(v, zeroByte);
    // Nearly zero, squared length above FLT_MIN: normalize_safe makes it a unit vector.
    const float tiny[3]{std::ldexp(1.f, -60), 0.f, 0.f};
    level_r4_pack::direction(tiny, out);
    CHECK_EQ(out[0], 1.f);
    CHECK_EQ(out[1], zeroByte);
    CHECK_EQ(out[2], zeroByte);
    // Nearly zero, squared length below FLT_MIN: left as it is, packs as zero.
    const float denormal[3]{std::ldexp(1.f, -64), 0.f, 0.f};
    level_r4_pack::direction(denormal, out);
    for (float v : out)
        CHECK_EQ(v, zeroByte);
    // (2, 3, 6) / 7: q_N gives floor((n + 1) * 127.5) = 163, 182, 236.
    const float normal[3]{2.f, 3.f, 6.f};
    level_r4_pack::direction(normal, out);
    CHECK_EQ(out[0], 2.f * 163.f / 255.f - 1.f);
    CHECK_EQ(out[1], 2.f * 182.f / 255.f - 1.f);
    CHECK_EQ(out[2], 2.f * 236.f / 255.f - 1.f);
}

// R14: a nonfinite normal never reaches the integer conversion; it stays for the validator.
TEST(LevelR4Pack, NonfiniteIsLeftForTheValidator)
{
    float n[3]{std::nanf(""), 0.f, 1.f};
    level_r4_pack::direction(n);
    CHECK(std::isnan(n[0]));
    CHECK_EQ(n[2], 1.f);
    float infinite[3]{std::numeric_limits<float>::infinity(), 0.f, 0.f};
    level_r4_pack::direction(infinite);
    CHECK(std::isinf(infinite[0]));
}
