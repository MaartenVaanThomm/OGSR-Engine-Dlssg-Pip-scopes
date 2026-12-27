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
