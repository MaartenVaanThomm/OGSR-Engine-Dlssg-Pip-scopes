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
