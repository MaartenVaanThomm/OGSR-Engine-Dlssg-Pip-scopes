// Claude Sonnet 5.6 (W2): the UI caches' eviction with small caps (M4 A7, B14).
#include "mini_test.h"

#include "../ogsr_engine/Include/level_ui_cache.h"

#include <memory>
#include <string>
#include <vector>

namespace
{
using Image = std::shared_ptr<const int>;
using Images = level_ui_cache::Cache<std::string, Image>;

const auto kUnheld = [](const Image& image) { return image.use_count() == 1; };

bool Add(Images& cache, const std::string& name, std::uint64_t bytes, const Image& image = std::make_shared<int>(0))
{
    if (!cache.reserve(1, bytes, kUnheld))
        return false;
    cache.insert(name, image, bytes);
    return true;
}
} // namespace

TEST(LevelUiCache, CountCapDropsTheLongestUnused)
{
    Images cache(2, 1000);
    CHECK(Add(cache, "a", 1));
    CHECK(Add(cache, "b", 1));
    CHECK(cache.find("a") != nullptr);
    CHECK(Add(cache, "c", 1));
    CHECK(cache.find("b") == nullptr);
    CHECK(cache.find("a") != nullptr);
    CHECK_EQ(cache.size(), 2u);
    CHECK_EQ(cache.bytes(), 2u);
}

TEST(LevelUiCache, ByteCapDropsUntilItFitsAndRevisitStoresAgain)
{
    Images cache(10, 100);
    CHECK(Add(cache, "a", 40));
    CHECK(Add(cache, "b", 40));
    CHECK(Add(cache, "c", 90));
    CHECK_EQ(cache.size(), 1u);
    CHECK_EQ(cache.bytes(), 90u);
    CHECK(Add(cache, "a", 10));
    CHECK(cache.find("a") != nullptr);
    CHECK_EQ(cache.bytes(), 100u);
}

TEST(LevelUiCache, HeldEntriesStay)
{
    Images cache(2, 100);
    const Image held = std::make_shared<int>(1);
    CHECK(Add(cache, "held", 60, held));
    CHECK(Add(cache, "free", 30));
    CHECK(Add(cache, "next", 40));
    CHECK(cache.find("held") != nullptr);
    CHECK(cache.find("free") == nullptr);
    CHECK(!Add(cache, "big", 70));
    CHECK(cache.find("held") != nullptr);
}

TEST(LevelUiCache, OverwrittenNameKeepsOneEntry)
{
    Images cache(2, 100);
    for (int i = 0; i < 50; ++i)
    {
        cache.erase("save");
        CHECK(Add(cache, "save", 60));
    }
    CHECK_EQ(cache.size(), 1u);
    CHECK_EQ(cache.bytes(), 60u);
}

TEST(LevelUiCache, ExpiredImagesAreDroppedAndTooLargeIsRefused)
{
    level_ui_cache::Cache<int, std::weak_ptr<const int>> gpu(4, 100);
    Image live = std::make_shared<int>(1);
    Image gone = std::make_shared<int>(2);
    gpu.insert(1, live, 10);
    gpu.insert(2, gone, 20);
    gone.reset();
    gpu.eraseIf([](const std::weak_ptr<const int>& w) { return w.expired(); });
    CHECK_EQ(gpu.size(), 1u);
    CHECK_EQ(gpu.bytes(), 10u);
    CHECK(!gpu.reserve(1, 101, [](const std::weak_ptr<const int>&) { return true; }));
    CHECK_EQ(gpu.size(), 1u);
}

TEST(LevelUiCache, SaveFileMapsToItsTextureName)
{
    const std::string root = "d:\\game\\_appdata_\\savedgames\\";
    CHECK(level_ui_cache::saveImageName<std::string>("D:\\Game\\_appdata_\\SavedGames\\Stalker - QuickSave.dds", root) ==
        "stalker - quicksave");
    CHECK(level_ui_cache::saveImageName<std::string>("d:\\game\\_appdata_\\screenshots\\shot.dds", root).empty());
    CHECK(level_ui_cache::saveImageName<std::string>(root, root).empty());
}

namespace
{
struct Frame
{
    std::vector<std::uint8_t> rgba;
};
using Store = level_ui_cache::Store<Frame>;

std::shared_ptr<const Frame> MakeFrame(std::size_t bytes)
{
    return std::make_shared<const Frame>(Frame{std::vector<std::uint8_t>(bytes, 1)});
}
bool Play(Store& store, const std::string& name, std::size_t bytes)
{
    return store.setMovie(name, MakeFrame(bytes), bytes);
}
} // namespace

// Many movies one after another at a two-frame budget, none released.
TEST(LevelUiCache, SequentialMoviesStayInsideTheBudget)
{
    Store store(16, 200);
    for (int i = 0; i < 50; ++i)
    {
        CHECK(Play(store, "movie" + std::to_string(i), 100));
        CHECK(store.bytes() <= 200u);
    }
    CHECK(store.movie("movie49") != nullptr);
    CHECK(store.movie("movie48") != nullptr);
    CHECK(store.movie("movie0") == nullptr);
    CHECK(store.wasDropped("movie0"));
    CHECK(Play(store, "movie0", 100));
    CHECK(!store.wasDropped("movie0"));
    CHECK(store.addImage("art", MakeFrame(200), 200));
    CHECK_EQ(store.size(), 1u);
}

TEST(LevelUiCache, HeldAndReplacedMovieFramesStay)
{
    Store store(16, 200);
    CHECK(Play(store, "held", 100));
    const auto pending = store.movie("held"); // a draw in flight
    CHECK(Play(store, "other", 100));
    CHECK(Play(store, "next", 100));
    CHECK(store.movie("held") == pending);
    CHECK(store.movie("other") == nullptr);
    CHECK(Play(store, "next", 100)); // a new frame of a playing movie
    CHECK_EQ(store.bytes(), 200u);
    CHECK(!Play(store, "big", 150));
    CHECK(store.movie("held") == pending);
}

TEST(LevelUiCache, DestroyedMovieTextureReleasesItsSnapshot)
{
    Store store(16, 200);
    CHECK(Play(store, "a", 100));
    const auto pending = store.movie("a");
    store.releaseMovie("a");
    CHECK_EQ(store.bytes(), 0u);
    CHECK(!store.wasDropped("a"));
    CHECK_EQ(pending->rgba.size(), 100u);
}
