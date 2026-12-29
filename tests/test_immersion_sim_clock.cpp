// Author: Claude Sonnet 5.5 (claude-sonnet-5-5)
#include "mini_test.h"

#include "../ogsr_engine/Include/immersion_replay_script.h"
#include "../ogsr_engine/Include/immersion_sim_clock.h"
#include <random>
#include <thread>

#include <algorithm>
#include <numeric>
#include <random>
#include <sstream>
#include <vector>

using namespace immersion_sim;

TEST(ImmersionSimClock, FramesAreCountedNotTimed)
{
    CHECK_EQ(SettleFrames(3000, 0.01), 300u);
    CHECK_EQ(SettleFrames(0, 0.01), 0u);
    CHECK_EQ(SettleFrames(250, 0.016666667), 15u);
    CHECK_EQ(FlashFramesFor(0.01), 10u);
    CHECK_EQ(FlashFramesFor(0.05), 3u);
    CHECK_EQ(FlashFramesFor(0.0), 3u);
}

TEST(ImmersionSimClock, TicksAreExactAndIndependentOfRawClock)
{
    Clock clock;
    clock.Start(123456, 0.01);
    for (unsigned i = 1; i <= 1000; ++i)
    {
        const Sample s = clock.Tick();
        CHECK_EQ(s.valueMs, 123456u + i * 10u);
        CHECK_EQ(s.deltaMs, 10u);
        CHECK_NEAR(s.deltaSec, 0.01, 1e-7);
    }
    CHECK_EQ(clock.ticks(), std::uint64_t{1000});
}

TEST(ImmersionSimClock, NonIntegerStepDoesNotDrift)
{
    Clock clock;
    clock.Start(0, 1.0 / 60.0);
    std::uint32_t sum = 0;
    Sample s;
    for (int i = 0; i < 6000; ++i)
    {
        s = clock.Tick();
        sum += s.deltaMs;
    }
    CHECK_EQ(s.valueMs, 100000u);
    CHECK_EQ(sum, 100000u);
}

TEST(ImmersionSimClock, HoldFreezesValueAndDelta)
{
    Clock clock;
    clock.Start(1000, 0.01);
    clock.Tick();
    const Sample held = clock.Hold();
    CHECK_EQ(held.valueMs, 1010u);
    CHECK_EQ(held.deltaMs, 0u);
    CHECK_EQ(held.deltaSec, 0.f);
    CHECK_EQ(clock.ticks(), std::uint64_t{1});
}

TEST(ImmersionSimClock, StopContinuesWithoutBackwardsJumpWhenSimRanFast)
{
    Clock clock;
    clock.Start(1000, 0.01);
    for (int i = 0; i < 500; ++i)
        clock.Tick(); // simulated 5000 ms
    const std::uint32_t last = 6000;
    clock.Stop(3000); // real clock only advanced 2000 ms
    CHECK(clock.mode() == Clock::Mode::Continued);
    CHECK_EQ(clock.Adjust(3000), last);
    CHECK_EQ(clock.Adjust(3016), last + 16u);
}

TEST(ImmersionSimClock, StopContinuesWithoutForwardJumpWhenSimRanSlow)
{
    Clock clock;
    clock.Start(1000, 0.01);
    for (int i = 0; i < 100; ++i)
        clock.Tick(); // 1000 ms simulated
    clock.Stop(9000); // real clock advanced 8000 ms
    CHECK_EQ(clock.Adjust(9000), 2000u);
    CHECK(clock.Adjust(9100) > clock.Adjust(9000));
}

TEST(ImmersionSimClock, SecondRunStartsFromAdjustedValue)
{
    Clock clock;
    clock.Start(100, 0.01);
    clock.Tick();
    clock.Stop(100);
    clock.Start(500, 0.01);
    const Sample s = clock.Tick();
    CHECK_EQ(s.valueMs, clock.Adjust(500) + 10u - 0u);
    CHECK_EQ(s.deltaMs, 10u);
}

TEST(ImmersionSimClock, ModuloWraparound)
{
    Clock clock;
    clock.Start(0xFFFFFFF0u, 0.01);
    const Sample s = clock.Tick();
    CHECK_EQ(s.deltaMs, 10u);
    clock.Stop(0xFFFFFFF0u);
    CHECK_EQ(clock.Adjust(0xFFFFFFF0u), s.valueMs);
}

TEST(ImmersionSimClock, StopOnlyAppliesToFixed)
{
    Clock clock;
    clock.Stop(5000);
    CHECK(clock.mode() == Clock::Mode::Real);
    CHECK_EQ(clock.Adjust(5000), 5000u);
}

// The step the engine feeds to the clock is the script's fixed_dt, parsed the way ImmersionReplay parses it.
TEST(ImmersionSimClock, ScriptFixedDtDrivesTheClock)
{
    std::istringstream input("fixed_dt 0.02\nsettle 1000\nwait 100\n");
    immersion_replay::Script script;
    std::string error;
    CHECK(immersion_replay::ParseScript(input, script, error));
    CHECK_NEAR(script.fixedDt, 0.02, 1e-12);
    CHECK_EQ(SettleFrames(script.settleMs, script.fixedDt), 50u);
    CHECK_EQ(FlashFramesFor(script.fixedDt), 5u);
    Clock clock;
    clock.Start(1000, script.fixedDt);
    const Sample s = clock.Tick();
    CHECK_EQ(s.valueMs, 1020u);
    CHECK_EQ(s.deltaMs, 20u);
    CHECK_NEAR(s.deltaSec, 0.02, 1e-7);
}

// Reference mode: the timeline starts at a constant, never at a raw reading, so two runs that loaded for different
// wall times show the same values from the first frame (N0 A/A pair: dev_time_ms 11590 vs 8423 before this).
TEST(ImmersionSimClock, ReferenceStartIgnoresTheRawClock)
{
    Clock a, b;
    a.StartAt(ReferenceBaseMs, ReferenceDt);
    b.StartAt(ReferenceBaseMs, ReferenceDt);
    for (unsigned i = 1; i <= 500; ++i)
    {
        const Sample sa = a.Tick();
        const Sample sb = b.Tick();
        CHECK_EQ(sa.valueMs, ReferenceBaseMs + i * 10u);
        CHECK_EQ(sa.valueMs, sb.valueMs);
        CHECK_EQ(sa.deltaMs, 10u);
    }
    // Held frames (menu, paused) leave the base untouched.
    Clock c;
    c.StartAt(ReferenceBaseMs, ReferenceDt);
    CHECK_EQ(c.Hold().valueMs, ReferenceBaseMs);
    CHECK_EQ(c.Hold().deltaMs, 0u);
    CHECK_EQ(c.Tick().valueMs, ReferenceBaseMs + 10u);
}

TEST(ImmersionSimClock, ReferenceClockContinuesMonotonicallyAfterTheRun)
{
    Clock clock;
    clock.StartAt(ReferenceBaseMs, ReferenceDt);
    Sample last;
    for (int i = 0; i < 2211; ++i)
        last = clock.Tick();
    const std::uint32_t raw = 31000; // real elapsed time, ahead of the simulated clock
    clock.Stop(raw);
    CHECK(clock.mode() == Clock::Mode::Continued);
    CHECK_EQ(clock.Adjust(raw), last.valueMs);
    CHECK_EQ(clock.Adjust(raw + 16), last.valueMs + 16u);
}

TEST(ImmersionSimClock, ReferenceStepIsExactlyTenMilliseconds)
{
    CHECK(IsReferenceStep(0.01));
    CHECK(IsReferenceStep(10.0 / 1000.0));
    CHECK(!IsReferenceStep(0.02));
    CHECK(!IsReferenceStep(1.0 / 60.0));
    CHECK(!IsReferenceStep(0.0));
    CHECK_EQ(SettleFrames(3000, ReferenceDt), 300u);
}

TEST(ImmersionSimClock, LaunchParsingIsExactAndReferenceNeedsSimAndReplay)
{
    using Args = std::vector<std::string_view>;
    const auto none = ParseLaunch(Args{"-nodlssg", "-start", "server(test/single/alife/load)"});
    CHECK(!none.sim && !none.reference && !none.replay);
    CHECK(!none.referenceReady());
    CHECK(none.referenceProblem() == nullptr);

    const auto sim = ParseLaunch(Args{"-immersion_sim", "-immersion_replay", "a.imr"});
    CHECK(sim.sim && sim.replay && !sim.reference);
    CHECK(!sim.referenceReady()); // plain -immersion_sim keeps the late, wall-clock-anchored start
    CHECK(sim.referenceProblem() == nullptr);

    const auto ok = ParseLaunch(Args{"-immersion_sim", "-immersion_reference", "-immersion_replay", "a.imr"});
    CHECK(ok.referenceReady());
    CHECK(ok.referenceProblem() == nullptr);

    const auto noSim = ParseLaunch(Args{"-immersion_reference", "-immersion_replay", "a.imr"});
    CHECK(!noSim.referenceReady());
    CHECK(noSim.referenceProblem() != nullptr);

    const auto noReplay = ParseLaunch(Args{"-immersion_sim", "-immersion_reference"});
    CHECK(!noReplay.referenceReady());
    CHECK(noReplay.referenceProblem() != nullptr);

    // Exact and case-sensitive, like the engine flags.
    const auto near = ParseLaunch(Args{"-Immersion_Reference", "-immersion_reference2", "immersion_sim"});
    CHECK(!near.sim && !near.reference && !near.replay);
}

static_assert(ReferenceCameraSeed != Seed && ReferenceLuaSeed != Seed && ReferenceLuaSeed != ReferenceCameraSeed,
              "the reference RNG streams must differ");
static_assert(ReferenceQuickStepSeed != 0u && ReferenceQuickStepSeed != Seed &&
                  ReferenceQuickStepSeed != ReferenceCameraSeed && ReferenceQuickStepSeed != ReferenceLuaSeed,
              "the reference QuickStep shuffle seed must be a distinct fixed stream");
static_assert(ReferenceAlifeObjectBudget > 0u && ReferenceBaseMs > 0u, "reference constants");

// Reference mode fixes the ODE QuickStep SOR constraint order by reseeding the shuffle before
// every pass (N0 A/A pair: identical actor/camera/poses through play 1118, then 3e-8 actor y/z
// at 1119 from the entropy shuffle, growing to cm drift and a one-frame portal shift).
// This pins the contract the engine relies on: the same seed reproduces the same order for the
// same row count (any thread, any run), and a single row stays the identity.
TEST(ImmersionSimClock, ReferenceQuickStepSeedFixesShuffleOrder)
{
    // Nonzero/distinct is enforced by static_assert above (CHECK on a constant trips C4127).
    const auto shuffled = [](int rows) {
        std::vector<int> order(rows);
        std::iota(order.begin(), order.end(), 0);
        std::mt19937 rng;
        rng.seed(ReferenceQuickStepSeed);
        std::shuffle(order.begin(), order.end(), rng);
        return order;
    };
    CHECK(shuffled(1) == std::vector<int>{0});
    CHECK(shuffled(8) == shuffled(8));
    CHECK(shuffled(64) == shuffled(64));
}

namespace
{
thread_local std::mt19937 g_threadStream{77u};

// The production path around one rain calculation: stream, guard, exchange. A wet computing call
// draws from "the thread's" generator, as Born and Hit do.
struct RainRig
{
    immersion_sim::ReferenceStream<std::mt19937> own;
    std::uint32_t lastFrame{0xFFFFFFFFu};

    std::vector<std::uint32_t> Call(std::uint32_t generation, std::uint32_t frame, float density, int draws)
    {
        std::vector<std::uint32_t> out;
        own.Prepare(generation);
        const immersion_sim::StreamExchange scope{*own.stream, g_threadStream};
        if (immersion_sim::ClassifyRainCall(lastFrame, frame, density, 0.001f) != immersion_sim::RainCall::compute)
            return out;
        for (int i = 0; i < draws; ++i)
            out.push_back(static_cast<std::uint32_t>(g_threadStream()));
        return out;
    }
};
} // namespace

TEST(ImmersionSimClock, ReferenceRainStreamContinuesAcrossCallsAndThreads)
{
    RainRig rig;
    std::mt19937 expected{immersion_sim::ReferenceRainSeed}; // uninterrupted
    std::uint32_t generation = 1, frame = 0;

    const auto step = [&](float density, int draws, bool sameFrame, bool worker) {
        if (!sameFrame)
            ++frame;
        const bool computes = !sameFrame && density > 0.f;
        const auto one = [&] {
            const std::mt19937 before = g_threadStream;
            const auto drawn = rig.Call(generation, frame, density, draws);
            CHECK(before == g_threadStream);
            CHECK_EQ(drawn.size(), static_cast<std::size_t>(computes ? draws : 0));
            for (const auto value : drawn)
                CHECK_EQ(value, static_cast<std::uint32_t>(expected()));
            CHECK(*rig.own.stream == expected);
        };
        if (worker)
            std::thread(one).join();
        else
            one();
    };

    step(0.f, 0, false, false);   // dry start
    step(1.f, 511, false, true);  // first rain
    step(1.f, 8, true, false);    // duplicate after a wet call
    step(1.f, 16, false, false);
    step(0.f, 16, false, true);   // dry again
    step(0.5f, 32, false, true);  // second weather change

    ++generation; // the replay reset: from the seed again, with state left over from before
    expected.seed(immersion_sim::ReferenceRainSeed);
    step(1.f, 511, false, false);
}

TEST(ImmersionSimClock, ReferenceRainDigestFollowsTheWholeState)
{
    std::mt19937 a{immersion_sim::ReferenceRainSeed}, b = a;
    CHECK_EQ(immersion_sim::StateDigest(a), immersion_sim::StateDigest(b));
    b.discard(1);
    CHECK(immersion_sim::StateDigest(a) != immersion_sim::StateDigest(b));
    static_assert(immersion_sim::ReferenceRainSeed != immersion_sim::Seed);
    static_assert(immersion_sim::ReferenceRainSeed != immersion_sim::ReferenceCameraSeed);
}
