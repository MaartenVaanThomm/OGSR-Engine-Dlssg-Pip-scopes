// Author: Muse Spark (muse-spark-1.3)
#include "mini_test.h"

#include "../ogsr_engine/Include/immersion_sound_sim.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

using namespace immersion_sound;

namespace
{
std::uint32_t SeedOf(const char* text, std::uint32_t sim_ms, std::uint32_t ordinal)
{
    return ReferencePulseSeed(text, std::strlen(text), sim_ms, ordinal);
}
} // namespace

TEST(ImmersionSoundSim, StepKeepsHistoricalRange)
{
    // Same 0.5 s step and +/-0.030 s window as the wall-clock pulse.
    static_assert(PulseSec == 0.5f, "PulseSec");
    static_assert(PulseHalfRangeSec == 0.03f, "PulseHalfRangeSec");
    for (std::uint32_t ordinal = 0; ordinal < 200; ++ordinal)
    {
        const float step = ReferencePulseStepSec("esc_dog_food", 12, 10000u + ordinal * 10u, ordinal);
        CHECK(step >= PulseSec - PulseHalfRangeSec);
        CHECK(step <= PulseSec + PulseHalfRangeSec);
    }
}

TEST(ImmersionSoundSim, SeedIsStableAndSensitive)
{
    const std::uint32_t base = SeedOf("mystic_drone", 10000u, 7u);
    CHECK_EQ(base, SeedOf("mystic_drone", 10000u, 7u));
    CHECK(base != SeedOf("mystic_drone", 10000u, 8u)); // ordinal advances the pulse
    CHECK(base != SeedOf("mystic_drone", 10010u, 7u)); // next fixed tick advances the pulse
    CHECK(base != SeedOf("mystic_dronf", 10000u, 7u)); // a different sound diverges
    CHECK(base != SeedOf("", 10000u, 7u)); // empty names still hash deterministically
    CHECK_EQ(SeedOf("", 10000u, 7u), SeedOf("", 10000u, 7u));
}

TEST(ImmersionSoundSim, OffsetStaysInsideWindow)
{
    // The u32 -> float mapping must never escape the historical window, endpoints included.
    for (std::uint32_t ordinal = 0; ordinal < 500; ++ordinal)
    {
        const float offset = ReferencePulseOffsetSec("x", 1, ordinal * 10u, ordinal);
        CHECK(offset >= -PulseHalfRangeSec);
        CHECK(offset <= PulseHalfRangeSec);
    }
    // Both signs occur over a realistic pulse history (not a one-sided stream).
    bool sawNegative = false;
    bool sawPositive = false;
    for (std::uint32_t ordinal = 0; ordinal < 200; ++ordinal)
    {
        const float offset = ReferencePulseOffsetSec("esc_dog_food", 12, 10000u + ordinal * 10u, ordinal);
        sawNegative = sawNegative || offset < 0.f;
        sawPositive = sawPositive || offset > 0.f;
    }
    CHECK(sawNegative);
    CHECK(sawPositive);
}

TEST(ImmersionSoundSim, ConsecutivePulsesVary)
{
    // A fixed emitter must not repeat one offset forever: successive ordinals differ.
    const float first = ReferencePulseStepSec("esc_dog_food", 12, 10000u, 0u);
    bool varied = false;
    for (std::uint32_t ordinal = 1; ordinal < 32; ++ordinal)
    {
        if (ReferencePulseStepSec("esc_dog_food", 12, 10000u + ordinal * 10u, ordinal) != first)
        {
            varied = true;
            break;
        }
    }
    CHECK(varied);
}
