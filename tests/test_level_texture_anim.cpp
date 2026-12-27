#include "mini_test.h"

#include "../ogsr_engine/Include/level_texture_anim.h"

// Animated level textures. Claude Sonnet 5.6 (W4).

TEST(LevelTextureAnim, BaseFollowsSequenceClock) {
    level_texture::Animations a;
    CHECK(a.add(6, {1, 66, false, {3, 4, 5}}));
    CHECK_EQ(a.map(1), 1u); // before the first time selection
    a.select(0);
    CHECK_EQ(a.map(1), 3u);
    a.select(65);
    CHECK_EQ(a.map(1), 3u);
    a.select(66);
    CHECK_EQ(a.map(1), 4u);
    a.select(66 * 3);
    CHECK_EQ(a.map(1), 3u);
    CHECK_EQ(a.map(0), 0u);
    CHECK_EQ(a.map(4), 4u);
    CHECK_EQ(a.map(99), 99u);
}

TEST(LevelTextureAnim, CycledRunsBackAndForth) {
    level_texture::Animations a;
    CHECK(a.add(4, {0, 10, true, {1, 2, 3}}));
    const std::uint32_t want[] = {1, 2, 3, 3, 2, 1, 1};
    for (std::uint32_t i = 0; i < 7; ++i) {
        a.select(i * 10);
        CHECK_EQ(a.map(0), want[i]);
    }
}

TEST(LevelTextureAnim, BadInputIsRefused) {
    level_texture::Animations a;
    CHECK(!a.add(4, {4, 10, false, {1}}));
    CHECK(!a.add(4, {0, 0, false, {1}}));
    CHECK(!a.add(4, {0, 10, false, {}}));
    CHECK(!a.add(4, {0, 10, false, {4}}));
    a.select(100);
    CHECK_EQ(a.map(0), 0u);
}

TEST(LevelTextureAnim, ClearRestoresStaticImages) {
    level_texture::Animations a;
    CHECK(a.add(3, {0, 10, false, {1, 2}}));
    a.select(10);
    CHECK_EQ(a.map(0), 2u);
    a.clear();
    CHECK_EQ(a.map(0), 0u);
}

// Lead item 255. Author: Claude Sonnet 5.6.
TEST(LevelTextureAnim, OneBadFrameKeepsTheStaticImage) {
    const std::vector<int> frames{1, 2, 3};
    CHECK(level_texture::allFrames(frames, [](int) { return true; }));
    CHECK(!level_texture::allFrames(frames, [](int f) { return f != 3; }));
}
