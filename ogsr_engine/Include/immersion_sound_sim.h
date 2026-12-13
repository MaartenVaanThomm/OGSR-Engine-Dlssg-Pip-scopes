#pragma once

// Pure logic (std only, no engine, no graphics API) for the deterministic sound event pulse
// used under -immersion_reference (N0 reproducible R4 reference). The wall-clock emitter path
// spaces AI notification events by s_f_def_event_pulse plus a shared-RNG draw in [-0.030, +0.030] s
// (SoundRender_Emitter::Event_Propagade, which runs on the TTAPI second thread, so the draw both
// varies run to run and perturbs the shared stream). The reference path keeps the same step and
// the same range but draws the offset from a stable hash of the sound name, the fixed simulation
// time and the per-emitter pulse ordinal instead of the shared generator.
//
// Author: Muse Spark (muse-spark-1.3)

#include <cstddef>
#include <cstdint>

#include "immersion_sim_clock.h"

namespace immersion_sound
{
// Matches s_f_def_event_pulse (SoundRender.h) and the historical +/-0.030 s jitter window.
constexpr float PulseSec = 0.5f;
constexpr float PulseHalfRangeSec = 0.03f;

// Mixer family shared with the other -immersion_reference stream isolations: FNV-1a over the
// stable inputs, splitmix64 avalanche, top 32 bits out. Equal inputs give equal seeds on every run;
// no pointers, allocation order or thread scheduling in the inputs.
inline std::uint64_t ReferenceMix(std::uint64_t hash, std::uint64_t word)
{
    hash ^= word;
    hash *= 1099511628211ull;
    return hash;
}

inline std::uint64_t ReferenceAvalanche(std::uint64_t value)
{
    value += 0x9e3779b97f4a7c15ull;
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ull;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebull;
    return value ^ (value >> 31);
}

// Stable per-pulse seed. name/name_len are the sound file name bytes (never a pointer value),
// sim_ms is the fixed simulation time in milliseconds (the Device.dwTimeGlobal the replay clock
// published, constant base plus exact 10 ms ticks), ordinal counts the pulses of one emitter.
inline std::uint32_t ReferencePulseSeed(const char* name, std::size_t name_len, std::uint32_t sim_ms, std::uint32_t ordinal)
{
    std::uint64_t hash = 1469598103934665603ull;
    for (std::size_t i = 0; i < name_len; ++i)
        hash = ReferenceMix(hash, static_cast<std::uint64_t>(static_cast<unsigned char>(name[i])));
    hash = ReferenceMix(hash, static_cast<std::uint64_t>(name_len));
    hash = ReferenceMix(hash, static_cast<std::uint64_t>(sim_ms));
    hash = ReferenceMix(hash, static_cast<std::uint64_t>(ordinal));
    hash = ReferenceMix(hash, static_cast<std::uint64_t>(immersion_sim::Seed));
    return static_cast<std::uint32_t>(ReferenceAvalanche(hash) >> 32);
}

// Offset in [-PulseHalfRangeSec, +PulseHalfRangeSec]. The u32 -> float mapping is exact at the
// endpoints up to one ulp, so the range never exceeds the historical window.
inline float ReferencePulseOffsetSec(const char* name, std::size_t name_len, std::uint32_t sim_ms, std::uint32_t ordinal)
{
    constexpr double Scale = 1.0 / 4294967296.0;
    const double unit = static_cast<double>(ReferencePulseSeed(name, name_len, sim_ms, ordinal)) * Scale;
    return static_cast<float>((unit * 2.0 - 1.0) * static_cast<double>(PulseHalfRangeSec));
}

inline float ReferencePulseStepSec(const char* name, std::size_t name_len, std::uint32_t sim_ms, std::uint32_t ordinal)
{
    return PulseSec + ReferencePulseOffsetSec(name, name_len, sim_ms, ordinal);
}
} // namespace immersion_sound
