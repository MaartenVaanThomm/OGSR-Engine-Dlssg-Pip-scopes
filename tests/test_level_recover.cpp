// M4 1c recovery policy (lead 395). Author: Claude Sonnet 5.6 (claude-sonnet-5-6).
#include "mini_test.h"

#include "../ogsr_engine/Include/level_preview.h"
#include "../ogsr_engine/Include/level_preview_lights.h"
#include "../ogsr_engine/Include/level_recover.h"

#include <algorithm>
#include <utility>
#include <vector>

using level_recover::Cause;
using level_recover::Injection;
using level_recover::Latch;
using level_recover::Retry;
using level_recover::Step;

// The harvest shape every producer uses: a refused item is left out and the walk goes on.
TEST(LevelRecover, InjectedDrawRefusalLeavesOneItemOut)
{
    Injection inject = Injection::parse("xrEngine.exe -r5_native_only -n8_inject=draw");
    std::vector<int> drawn;
    for (int frame = 0; frame < 2; ++frame)
    {
        drawn.clear();
        for (int item = 0; item < 3; ++item)
        {
            if (inject.take(Step::draw))
                continue;
            drawn.push_back(item);
        }
        CHECK_EQ(drawn.size(), static_cast<std::size_t>(frame == 0 ? 2 : 3)); // the next one is clean
    }
}

TEST(LevelRecover, InjectedStreamRefusalEmptiesTheStreamForThatViewOnly)
{
    Injection inject = Injection::parse("-n8_inject=stream -x");
    for (int view = 0; view < 2; ++view)
    {
        std::vector<int> stream{1, 2};
        bool injected = inject.take(Step::stream);
        int rows = 0;
        CHECK(level_preview::validateOptional(
            true, [&] { return !std::exchange(injected, false); }, [&] { ++rows; }, stream));
        CHECK_EQ(rows, view == 0 ? 1 : 0);
        CHECK_EQ(stream.empty(), view == 0);
    }
}

TEST(LevelRecover, ALostViewIsRetriedAfterAGrowingPauseAndALoadStartsOver)
{
    Injection inject = Injection::parse("-n8_inject=view");
    CHECK(inject.take(Step::view));
    CHECK(!inject.take(Step::view));

    Retry retry;
    retry.lose(5000);
    CHECK_EQ(retry.waitMs, 1000u);
    CHECK(!retry.due(5999));
    CHECK(retry.due(6000));
    CHECK(!retry.due(7000)); // once
    for (int i = 0; i < 10; ++i)
        retry.lose(10000);
    CHECK_EQ(retry.waitMs, Retry::maxMs);
    CHECK_EQ(retry.losses, 11u);
    retry.clear(); // level load
    CHECK(!retry.due(100000));
    retry.lose(0xFFFFFF00u); // the millisecond clock wraps
    CHECK_EQ(retry.waitMs, Retry::firstMs);
    CHECK(!retry.due(0x100u));
    CHECK(retry.due(0x400u));
}

TEST(LevelRecover, ContentViewAndFatalRefusalsDiffer)
{
    Latch latch;
    for (int i = 0; i < 20; ++i)
        CHECK(latch.lose(Cause::content)); // no count

    for (std::uint32_t i = 0; i < Latch::maxViews; ++i)
        CHECK(latch.lose(Cause::view));
    CHECK(!latch.lose(Cause::view)); // off
    CHECK(!latch.terminal);
    latch.levelLoaded();
    CHECK(latch.lose(Cause::view)); // a load starts over

    CHECK(!latch.lose(Cause::fatal));
    latch.levelLoaded();
    CHECK(!latch.lose(Cause::content)); // fatal survives a load
    CHECK(!latch.lose(Cause::view));
}

namespace
{
struct FakeLight
{
    int id;
    struct
    {
        unsigned type;
    } flags;
    struct
    {
        float x = 0.f, y = 0.f, z = 0.f;
    } position, direction;
    struct
    {
        float r = 1.f, g = 1.f, b = 1.f;
    } color;
    float range = 1.f;
};
} // namespace

TEST(LevelRecover, ARefusedLightLeavesOutExactlyItsWholeSelf)
{
    constexpr unsigned spot = 1, omni = 2;
    FakeLight storage[] = {{0, {spot}}, {1, {spot}}, {2, {spot}}, {3, {omni}}, {4, {omni}}, {5, {omni}}, {6, {omni}},
        {7, {omni}}, {8, {omni}}, {9, {spot}}};
    // The cube's faces in export order (+X -X +Y -Y +Z -Z).
    for (int f = 0; f < 6; ++f)
    {
        auto& d = storage[3 + f].direction;
        (f < 2 ? d.x : f < 4 ? d.y : d.z) = (f & 1) ? -1.f : 1.f;
    }
    std::vector<const FakeLight*> lights;
    for (const auto& light : storage)
        lights.push_back(&light);

    for (const int refused : {1, 6})
    {
        std::vector<int> volumes, dropped;
        CHECK(level_preview_lights::harvestLights(
            lights, omni,
            [&](const FakeLight* light) {
                if (light->id == refused)
                    return level_preview_lights::LightResult::refused;
                volumes.push_back(light->id);
                return level_preview_lights::LightResult::kept;
            },
            [&] { return [&volumes, size = volumes.size()] { volumes.resize(size); }; },
            [&](const FakeLight* light) { dropped.push_back(light->id); }));
        // The lighting producer keeps the same list minus the dropped ids: one volume per light.
        std::vector<int> lighting;
        for (const auto* light : lights)
            if (std::find(dropped.begin(), dropped.end(), light->id) == dropped.end())
                lighting.push_back(light->id);
        CHECK(volumes == lighting);
        CHECK_EQ(dropped.size(), static_cast<std::size_t>(refused == 1 ? 1 : 6));
    }
}

TEST(LevelRecover, InjectionSwitchParsesOnlyItsOwnNames)
{
    CHECK_EQ(Injection::parse("").armed, 0u);
    CHECK_EQ(Injection::parse("-n8_inject=other").armed, 0u);
    CHECK_EQ(Injection::parse("-n8_inject=draw,view -y").armed, 5u);
}

TEST(LevelRecover, ANewLevelPrintsItsOwnFirstOmission)
{
    level_preview::Reports reports;
    CHECK(reports.sample("draw", "reason", "rigid", "-") == 1u);
    CHECK(reports.sample("draw", "reason", "rigid", "-") == 2u);
    reports.reset();
    CHECK(reports.sample("draw", "reason", "rigid", "-") == 1u);
}

TEST(LevelRecover, ARefusedParseIsFatal)
{
    const bool was = level_recover::latch().terminal;
    level_recover::latch().terminal = false;
    {
        bool failed = false;
        const level_recover::ParseGuard guard{failed};
        CHECK(level_recover::parseDepth() == 1);
    }
    CHECK(!level_recover::latch().terminal);
    {
        bool failed = false;
        const level_recover::ParseGuard guard{failed};
        failed = true;
    }
    CHECK(level_recover::latch().terminal);
    CHECK(level_recover::parseDepth() == 0);
    level_recover::latch().terminal = was;
}
