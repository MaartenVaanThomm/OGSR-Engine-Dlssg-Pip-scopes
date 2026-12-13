// Author: Claude Sonnet 5.5 (claude-sonnet-5-5)
#include "mini_test.h"

#include "../ogsr_engine/Include/immersion_replay_script.h"
#include "../ogsr_engine/Include/immersion_sim_clock.h"

#include <sstream>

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
