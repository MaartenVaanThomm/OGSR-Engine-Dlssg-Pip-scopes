// R03: the weather image cache evicts the oldest image nobody holds and keeps its bounds.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"

#include "level_image_cache.h"
#include "level_weather.h"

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

// R15: a missing image is looked up once until the level changes; a found one stays.
TEST(LevelImageLookups, FailureRememberedUntilLevelUnload)
{
    level_image_cache::Lookups<int> lookups;
    int missing = 0, found = 0;
    const auto none = [&] { ++missing; return std::shared_ptr<const int>(); };
    const auto one = [&] { ++found; return std::make_shared<const int>(1); };
    for (int i = 0; i < 10; ++i)
    {
        CHECK(lookups.get("gone", true, none) == nullptr);
        CHECK(lookups.get("here", true, one) != nullptr);
    }
    CHECK_EQ(missing, 1);
    lookups.forgetFailures();
    lookups.get("gone", true, none);
    lookups.get("here", true, one);
    CHECK_EQ(missing, 2);
    CHECK_EQ(found, 1);
    lookups.get("other", false, none);
    lookups.get("other", false, none);
    CHECK_EQ(missing, 4);
}

// A dropped view releases its weather stream: with A+B held, C has no room; after the
// release the next view's B+C fits and A can go.
TEST(LevelImageCache, ReleasedWeatherStreamMakesRoom)
{
    level_image_cache::Cache<std::string, level_weather::Image> cache(32, 256);
    level_weather::Stream pending;
    pending.sky.images[0] = cache.insert("a", {}, 96);
    pending.sky.images[1] = cache.insert("b", {}, 96);
    const auto next = cache.find("b");
    CHECK(cache.insert("c", {}, 96) == nullptr);
    pending = {};
    CHECK(cache.insert("c", {}, 96) != nullptr);
    CHECK(cache.find("a") == nullptr);
    CHECK(cache.find("b") == next);
}
