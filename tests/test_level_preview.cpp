// Interactive draw isolation tests by GPT-6.3 Astra (Codex).
#include "mini_test.h"
#include "../ogsr_engine/Include/level_preview.h"
#include "../ogsr_engine/Include/level_particles.h"
#include <vector>

namespace {
using level_preview::discardUnbound;
using level_preview::validateOptional;

TEST(LevelPreview, DiscardOnlyUnpairedTail) {
    std::vector<int> draws{10, 20, 30};
    uint32_t selected = 3, offered = 3;
    CHECK(!discardUnbound(false, draws, 2, selected, offered));
    CHECK(!discardUnbound(true, draws, 3, selected, offered));
    CHECK(!discardUnbound(true, draws, 1, selected, offered));
    CHECK_EQ(draws.size(), 3u);
    CHECK(discardUnbound(true, draws, 2, selected, offered));
    CHECK_EQ(draws.back(), 20);
    CHECK_EQ(selected, 2u);
    CHECK_EQ(offered, 2u);
    CHECK(!discardUnbound(true, draws, 2, selected, offered));
}

TEST(LevelPreview, PreserveRigidClassificationAndRejectCounterMismatch) {
    std::vector<int> draws{42};
    uint32_t selected = 1, total = 6;
    CHECK(!discardUnbound(true, draws, 0, selected, total, 4));
    CHECK(!discardUnbound(true, draws, 0, selected, total, 6));
    CHECK_EQ(draws.size(), 1u);
    CHECK(discardUnbound(true, draws, 0, selected, total, 5));
    CHECK(draws.empty());
    CHECK_EQ(selected, 0u);
    CHECK_EQ(total, 5u);
    CHECK(!discardUnbound(true, draws, 0, selected, total, 5));
}

TEST(LevelPreview, RevalidateWithRealParticleContract) {
    level_particles::Stream stream{};
    stream.active = true;
    stream.generation = 4;
    stream.fogPlane[1] = 1.f;
    stream.draws.emplace_back(); // missing texture and geometry
    int calls = 0, reports = 0;
    auto check = [&] { ++calls; return level_particles::validate(stream); };
    auto log = [&] { ++reports; };
    CHECK(!validateOptional(false, check, log, stream.draws));
    CHECK_EQ(stream.draws.size(), 1u);
    CHECK_EQ(calls, 1);
    CHECK_EQ(reports, 0);
    CHECK(validateOptional(true, check, log, stream.draws));
    CHECK_EQ(calls, 3);
    CHECK_EQ(reports, 1);
    CHECK(stream.draws.empty());
    CHECK_EQ(stream.generation, 4u);
    CHECK(validateOptional(true, check, log, stream.draws));
    CHECK_EQ(calls, 4);
    stream.generation = 0;
    stream.draws.emplace_back();
    CHECK(!validateOptional(true, check, log, stream.draws));
    CHECK_EQ(reports, 1);
    CHECK_EQ(calls, 6);
    CHECK(!validateOptional(true, check, log, stream.draws));
    CHECK_EQ(calls, 7);
}

TEST(LevelPreview, KeepValidListsAndClearOnlyTheRejectedFamily) {
    std::vector<int> sorted{1, 2}, distortion{3}, other{4};
    int reports = 0;
    auto log = [&] { ++reports; };
    CHECK(validateOptional(true, [] { return true; }, log, sorted, distortion));
    CHECK_EQ(sorted.size(), 2u);
    CHECK_EQ(distortion.size(), 1u);
    auto empty = [&] { return sorted.empty() && distortion.empty(); };
    CHECK(validateOptional(true, empty, log, sorted, distortion));
    CHECK(empty());
    CHECK_EQ(reports, 1);
    CHECK_EQ(other.front(), 4);
}

TEST(LevelPreview, SeparateSourcesAndRateLimitRepeats) {
    level_preview::Reports reports{};
    for (int i = 0; i < 100; ++i) {
        const auto source = std::to_string(i);
        CHECK_EQ(reports.sample("particle", "bad", "vs", "ps", source), 1u);
        CHECK_EQ(reports.sample("particle", "bad", "vs", "ps", source), 2u);
        CHECK_EQ(reports.sample("particle", "bad", "vs", "ps", source), 0u);
    }
}
}
