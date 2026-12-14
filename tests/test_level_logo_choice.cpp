#include "mini_test.h"
#include "../ogsr_engine/Include/level_logo_choice.h"
#include "../ogsr_engine/Include/immersion_sim_clock.h"

#include <set>
#include <string>

// N6.3 loading illustration choice by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// AI-Model: Claude Sonnet 5.5 (claude-sonnet-5-5).
// C4129 fix in GateOffPassesTheDrawThrough by Gemini 4 Hydrogen (Medium) (Google), 14 December 2026.

namespace
{
constexpr std::uint32_t kSeed = immersion_sim::Seed;
}

TEST(LevelLogo, GateOffPassesTheDrawThrough)
{
    for (int drawn = 0; drawn < 12; ++drawn)
        CHECK_EQ(level_logo::Choose(false, drawn, kSeed, "l01_escape", 12), drawn);
}

TEST(LevelLogo, NoVariantsPassesTheDrawThrough)
{
    CHECK_EQ(level_logo::Choose(true, 0, kSeed, "l01_escape", 0), 0);
    CHECK_EQ(level_logo::Choose(true, 7, kSeed, "l01_escape", 0), 7);
    CHECK_EQ(level_logo::Choose(true, 5, kSeed, "l01_escape", -1), 5);
    CHECK_EQ(level_logo::ReferenceIndex(kSeed, "l01_escape", 0), 0u);
}

TEST(LevelLogo, SingleVariantIsIndexZero)
{
    CHECK_EQ(level_logo::Choose(true, 0, kSeed, "l01_escape", 1), 0);
}

TEST(LevelLogo, IndexStaysInBounds)
{
    for (int count = 1; count <= 40; ++count)
        for (std::uint32_t seed = 0; seed < 50; ++seed)
        {
            const int index = level_logo::Choose(true, 0, seed, "l01_escape", count);
            CHECK(index >= 0 && index < count);
        }
}

TEST(LevelLogo, GateOnIgnoresTheDraw)
{
    const int expected = level_logo::Choose(true, 0, kSeed, "l01_escape", 10);
    for (int drawn = 0; drawn < 10; ++drawn)
        CHECK_EQ(level_logo::Choose(true, drawn, kSeed, "l01_escape", 10), expected);
}

TEST(LevelLogo, DeterministicAndCaseInsensitiveName)
{
    CHECK_EQ(level_logo::ReferenceIndex(kSeed, "l01_escape", 10), level_logo::ReferenceIndex(kSeed, "l01_escape", 10));
    CHECK_EQ(level_logo::ReferenceIndex(kSeed, "L01_Escape", 10), level_logo::ReferenceIndex(kSeed, "l01_escape", 10));
}

TEST(LevelLogo, VariesWithNameAndSeed)
{
    std::set<std::uint32_t> byName;
    for (int i = 0; i < 40; ++i)
        byName.insert(level_logo::ReferenceIndex(kSeed, "level_" + std::to_string(i), 10));
    CHECK(byName.size() > 3);

    std::set<std::uint32_t> bySeed;
    for (std::uint32_t seed = 0; seed < 40; ++seed)
        bySeed.insert(level_logo::ReferenceIndex(seed, "l01_escape", 10));
    CHECK(bySeed.size() > 3);
}
