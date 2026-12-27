// R01: interactive play names a pinned setting once per change; a replay never pins.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"

#include "level_pinned.h"

TEST(LevelPinned, ReplayNeverPinsNorLogs)
{
    level_pinned::Note note;
    int lines = 0;
    CHECK(!note.pin(false, true, 1, [&] { ++lines; }));
    CHECK_EQ(lines, 0);
}

TEST(LevelPinned, OneLinePerChange)
{
    level_pinned::Note note;
    int lines = 0;
    const auto log = [&] { ++lines; };
    CHECK(!note.pin(true, false, 0, log));
    CHECK(note.pin(true, true, 1, log));
    CHECK(note.pin(true, true, 1, log));
    CHECK_EQ(lines, 1);
    CHECK(note.pin(true, true, 2, log)); // another value
    CHECK_EQ(lines, 2);
    CHECK(!note.pin(true, false, 0, log)); // undone
    CHECK(note.pin(true, true, 2, log));   // and set again
    CHECK_EQ(lines, 3);
}

// One line per setting value, however many lights are clamped in however many views.
TEST(LevelPinned, PerSettingReportsOncePerValue)
{
    level_pinned::PerSetting note;
    int lines = 0;
    const uint64_t views[]{1, 1, 1, 2, 2, 1};
    for (const uint64_t setting : views)
    {
        note.observe(setting);
        for (int light = 0; light < 3; ++light)
            lines += note.report();
    }
    CHECK_EQ(lines, 3);
}

// The third cookie as the local harvest drives it: A+B+C, A+B, A+B+D names two.
TEST(LevelPinned, ThirdCookieIsNamedAgainAfterACleanView)
{
    level_pinned::Note note;
    int lines = 0;
    const auto log = [&] { ++lines; };
    for (const uint64_t third : {uint64_t(3), uint64_t(0), uint64_t(5)})
        note.pin(true, third != 0, third, log);
    CHECK_EQ(lines, 2);
}

#include "level_local.h"

// ssfx_shadows 128 and 3072, and a cached 1540 after the array shrank to 1536.
TEST(LevelPinned, ShadowEdgeClampsIntoTheAcceptedRange)
{
    const level_local::Sizes sizes{3072, 1536, level_local::kPreviewMinEdge};
    CHECK(sizes.valid());
    CHECK_EQ(sizes.clampEdge(128), 256u);
    CHECK_EQ(sizes.clampEdge(2304), 1536u);
    CHECK_EQ(sizes.clampEdge(1540), 1536u);
    CHECK(sizes.accepts(sizes.clampEdge(1540)));
}
