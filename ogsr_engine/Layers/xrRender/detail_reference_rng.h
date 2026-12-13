#pragma once

// Deterministic per-slot seeds for the opt-in -immersion_reference capture path
// (docs/DX12_NATIVE_PLAN.md N0). The detail decompressor and the visible-slot
// refresh stagger draw from the calling thread's CRandom, which is seeded from
// random_device per thread, so two A/A runs grow different grass and refresh
// different slots per frame. In reference mode each slot instead derives its
// seed from its (sx, sz) coordinates mixed with immersion_sim::Seed, which is
// constant across runs. Without the reference flag nothing here is used and the
// default streams are untouched.
//
// Only <cstdint>: no engine, graphics or OS API, so the same mixing can be
// reused by tools and offline checks. Implementation: Muse Spark 1.3.

#include <cstdint>

namespace detail_ref_rng
{
// splitmix64 mixer (Steele et al.): fully specified, no library dependence.
inline std::uint64_t mix64(std::uint64_t x)
{
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}

// One 32-bit seed per detail slot. sx/sz are the world slot coordinates
// (may be negative; bits are preserved) and base is immersion_sim::Seed.
// Equal inputs give equal outputs on every run.
inline std::uint32_t slot_seed(int sx, int sz, std::uint32_t base)
{
    std::uint64_t h = (static_cast<std::uint64_t>(static_cast<std::uint32_t>(sx)) << 32) | static_cast<std::uint32_t>(sz);
    h = mix64(h + base);
    h ^= static_cast<std::uint64_t>(base) + 0x9e3779b97f4a7c15ull;
    return static_cast<std::uint32_t>(mix64(h) >> 32);
}

// Refresh stagger in the same [15, 30) range the live code draws from
// Random.randI(15, 30) (min plus [0, 15)). Deterministic per slot.
inline std::uint32_t refresh_stagger(int sx, int sz, std::uint32_t base) { return slot_seed(sx, sz, base ^ 0x5bd1e995u) % 15u; }
} // namespace detail_ref_rng
