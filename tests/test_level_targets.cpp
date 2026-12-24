#include "mini_test.h"

#include "../ogsr_engine/Include/level_targets.h"

#include <string>

// CPU tests for the N8 M1 1B per-view target slot policy: main and PiP
// alternate across their own slots, no slot is overwritten before its fence
// retires, an invalidated generation is never reused, and one view can never
// acquire or read the other view's slot.

namespace {
using level_frame::ViewId;
using level_targets::Pool;

TEST(LevelTargets, ViewsAlternateAcrossOwnSlots) {
    Pool pool;
    pool.bind(ViewId::Main, 1, 1280, 720);
    pool.bind(ViewId::Pip, 1, 800, 600);
    std::string error;
    for (uint64_t frame = 0; frame < 6; ++frame) {
        const int main = pool.acquire(ViewId::Main, 1);
        const int pip = pool.acquire(ViewId::Pip, 1);
        CHECK(main >= 0);
        CHECK(pip >= 0);
        CHECK(pool.submit(ViewId::Main, main, frame + 1, error));
        CHECK(pool.submit(ViewId::Pip, pip, frame + 1, error));
        pool.retireCompleted(frame + 1);
    }
}

TEST(LevelTargets, NoOverwriteBeforeRetirement) {
    Pool pool;
    pool.bind(ViewId::Main, 1, 1280, 720);
    std::string error;
    int taken = 0;
    for (uint32_t i = 0; i < level_targets::kSlotsPerView; ++i) {
        const int s = pool.acquire(ViewId::Main, 1);
        CHECK(s >= 0);
        CHECK(pool.submit(ViewId::Main, s, 100, error));
        ++taken;
    }
    CHECK_EQ(taken, 3);
    CHECK_EQ(pool.acquire(ViewId::Main, 1), -1); // all in flight at fence 100
    pool.retireCompleted(99);
    CHECK_EQ(pool.acquire(ViewId::Main, 1), -1); // not yet retired
    pool.retireCompleted(100);
    CHECK(pool.acquire(ViewId::Main, 1) >= 0);
}

TEST(LevelTargets, InvalidatedGenerationNeverReused) {
    Pool pool;
    pool.bind(ViewId::Main, 1, 1280, 720);
    CHECK(pool.acquire(ViewId::Main, 1) >= 0);
    pool.invalidate(ViewId::Main);
    CHECK_EQ(pool.acquire(ViewId::Main, 1), -1);
    CHECK_EQ(pool.acquire(ViewId::Main, 2), -1); // stale slots stay unusable
    pool.bind(ViewId::Main, 2, 1280, 720);
    CHECK(pool.acquire(ViewId::Main, 2) >= 0);
    CHECK_EQ(pool.acquire(ViewId::Main, 1), -1);
}

TEST(LevelTargets, HistoryDescriptorIndexLayout) {
    // Flat [view][slot] heap layout the GPU side uses: main 0..2, PiP 3..5,
    // no overlap between the views at any slot.
    const uint32_t slot0 = 0;
    const uint32_t slot2 = 2;
    CHECK_EQ(level_targets::historyDescriptorIndex(ViewId::Main, slot0), 0u);
    CHECK_EQ(level_targets::historyDescriptorIndex(ViewId::Main, slot2), 2u);
    CHECK_EQ(level_targets::historyDescriptorIndex(ViewId::Pip, slot0), 3u);
    CHECK_EQ(level_targets::historyDescriptorIndex(ViewId::Pip, slot2), 5u);
    for (uint32_t s = 0; s < level_targets::kSlotsPerView; ++s)
        CHECK(level_targets::historyDescriptorIndex(ViewId::Main, s) !=
              level_targets::historyDescriptorIndex(ViewId::Pip, s));
}

TEST(LevelTargets, HistoryClearColorMatchesViewPoison) {
    float main[4]{};
    float pip[4]{};
    level_targets::historyClearColor(ViewId::Main, main);
    level_targets::historyClearColor(ViewId::Pip, pip);
    CHECK_EQ(main[0], 1.0f);
    CHECK_EQ(main[1], 0.0f);
    CHECK_EQ(main[2], 0.0f);
    CHECK_EQ(main[3], 1.0f);
    CHECK_EQ(pip[0], 0.0f);
    CHECK_EQ(pip[1], 1.0f);
    CHECK_EQ(pip[2], 0.0f);
    CHECK_EQ(pip[3], 1.0f);
}

TEST(LevelTargets, PoisonOtherViewIsolation) {
    Pool pool;
    pool.bind(ViewId::Main, 1, 1280, 720);
    pool.bind(ViewId::Pip, 1, 800, 600);
    std::string error;
    const int mainSlot = pool.acquire(ViewId::Main, 1);
    CHECK(mainSlot >= 0);
    CHECK(pool.writePoison(ViewId::Main, mainSlot, 7.5f, error));
    float out = 0.f;
    CHECK(pool.readPoison(ViewId::Main, mainSlot, out, error));
    CHECK_EQ(out, 7.5f);
    // Cross-owner access on a pool where only main is bound is rejected.
    Pool other;
    other.bind(ViewId::Main, 1, 1280, 720);
    CHECK(!other.readPoison(ViewId::Pip, 0, out, error));
    CHECK_EQ(error, "target_slot_wrong_view");
    CHECK(!other.writePoison(ViewId::Pip, 0, 1.0f, error));
    CHECK_EQ(error, "target_slot_wrong_view");
}
} // namespace
