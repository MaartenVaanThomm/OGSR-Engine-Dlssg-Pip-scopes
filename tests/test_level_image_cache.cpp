// R03: the weather image cache evicts the oldest image nobody holds and keeps its bounds.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"

#include "../ogsr_engine/Include/level_image_cache.h"

#include <string>
#include <vector>

using Cache = level_image_cache::Cache<std::string, int>;

TEST(LevelImageCache, FortyNamesInTurnAndAHeldImageSurvives)
{
    Cache cache(32, 1000);
    const auto held = cache.insert("held", 7, 1);
    for (int i = 0; i < 40; ++i)
        CHECK(cache.insert("sky" + std::to_string(i), int(i), 1) != nullptr);
    CHECK_EQ(cache.size(), std::size_t(32));
    CHECK(cache.find("held") == held);
    CHECK(cache.find("sky0") == nullptr);
    CHECK(cache.find("sky39") != nullptr);
}

TEST(LevelImageCache, BothBlendSidesOfTheFrameAreNeverEvicted)
{
    // Six slots, all of them full: sky, environment and clouds, both sides each.
    Cache cache(8, 800);
    std::vector<std::shared_ptr<const int>> frame;
    for (const char* name : {"sky0", "sky1", "env0", "env1", "cloud0", "cloud1"})
        frame.push_back(cache.insert(name, 1, 100));
    cache.insert("old", 2, 100);
    cache.insert("older", 3, 100);
    for (int i = 0; i < 20; ++i)
        CHECK(cache.insert("next" + std::to_string(i), int(i), 200) != nullptr);
    for (const char* name : {"sky0", "sky1", "env0", "env1", "cloud0", "cloud1"})
        CHECK(cache.find(name) != nullptr);
    CHECK_EQ(cache.bytes(), std::uint64_t(800));
}

TEST(LevelImageCache, NullOnlyWhenTheImagesInUseExceedTheBounds)
{
    Cache cache(2, 100);
    const auto a = cache.insert("a", 1, 60);
    cache.insert("b", 2, 30);
    CHECK(cache.insert("big", 3, 50) == nullptr);
    CHECK(cache.find("b") != nullptr); // nothing was evicted for a refusal
    const auto c = cache.insert("c", 4, 40);
    CHECK(c != nullptr);
    CHECK(cache.insert("d", 5, 1) == nullptr); // both entries held
}

TEST(LevelImageCache, LeastRecentlyUsedGoesFirst)
{
    Cache cache(2, 100);
    cache.insert("a", 1, 1);
    cache.insert("b", 2, 1);
    cache.find("a");
    cache.insert("c", 3, 1);
    CHECK(cache.find("a") != nullptr);
    CHECK(cache.find("b") == nullptr);
}

// Lead 390: every image held, no room for the next sky. The slot keeps the last one.
TEST(LevelImageCache, AllHeldKeepsTheLastImage)
{
    Cache cache(2, 100);
    std::shared_ptr<const int> last;
    const auto a = level_image_cache::keepLast(last, cache.insert("a", 1, 50), false);
    const auto b = cache.insert("b", 2, 50);
    CHECK(level_image_cache::keepLast(last, cache.insert("c", 3, 50), true) == a);
    CHECK(level_image_cache::keepLast(last, std::shared_ptr<const int>(), false) == nullptr); // missing file
    std::shared_ptr<const int> never;
    CHECK(level_image_cache::keepLast(never, std::shared_ptr<const int>(), true) == nullptr);
}

// REVIEW-2A findings 3 and 4: held 96+96 sky and 24+24 environment (byte units = MiB), a 64 MiB
// cloud image. Clouds stay off, the file is decoded once over many views, and release recovers.
TEST(LevelImageCache, FirstCloudPairWithoutRoomStaysOffDecodesOnceAndRecovers)
{
    Cache cache(64, 256);
    std::vector<std::shared_ptr<const int>> scene;
    scene.push_back(cache.insert("sky0", 1, 96));
    scene.push_back(cache.insert("sky1", 1, 96));
    scene.push_back(cache.insert("env0", 1, 24));
    scene.push_back(cache.insert("env1", 1, 24));

    int decodes = 0, refusals = 0;
    std::shared_ptr<const int> last[2], out[2];
    const char* names[2] = {"cloudA", "cloudB"};
    bool off = false;
    const auto view = [&] {
        return level_image_cache::optionalPair(last, out,
            [&](int i, bool& full) {
                bool fresh = false;
                auto image = cache.resolve(names[i],
                    [&](int& value, std::uint64_t& bytes) { ++decodes, value = i, bytes = 64; return true; }, &full, &fresh);
                refusals += fresh;
                return image;
            },
            off);
    };
    for (int frame = 0; frame < 100; ++frame)
    {
        CHECK(view());
        CHECK(off);
        CHECK(!out[0] && !out[1]);
    }
    CHECK_EQ(decodes, 1);
    CHECK_EQ(refusals, 1);

    scene[0].reset(), scene[1].reset(); // the old skies are no longer in use
    CHECK(view());
    CHECK(!off);
    CHECK(out[0] && out[1]);
    CHECK_EQ(decodes, 3);
    CHECK(view());
    CHECK_EQ(decodes, 3);
}

TEST(LevelImageCache, TwoRefusedNamesInTurnAreEachDecodedOnce)
{
    Cache cache(8, 200);
    const auto a = cache.insert("a", 1, 96);
    const auto b = cache.insert("b", 1, 96);
    int decodes = 0;
    const auto load = [&](int&, std::uint64_t& bytes) { ++decodes, bytes = 96; return true; };
    for (int frame = 0; frame < 50; ++frame)
    {
        bool full = false;
        CHECK(cache.resolve(frame % 2 ? "c" : "d", load, &full) == nullptr);
        CHECK(full);
    }
    CHECK_EQ(decodes, 2);
    cache.clear();
    CHECK(cache.resolve("c", load) != nullptr);
}

TEST(LevelImageCache, OptionalPairKeepsTheLastPairAndFailsOnAMissingFile)
{
    std::shared_ptr<const int> last[2] = {std::make_shared<const int>(1), std::make_shared<const int>(2)}, out[2];
    bool off = false;
    CHECK(level_image_cache::optionalPair(last, out, [](int, bool& full) { full = true; return std::shared_ptr<const int>(); }, off));
    CHECK(!off);
    CHECK(out[0] == last[0] && out[1] == last[1]);
    CHECK(!level_image_cache::optionalPair(last, out, [](int, bool&) { return std::shared_ptr<const int>(); }, off));
}
