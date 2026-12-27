#pragma once

#include <cstdint>

namespace r5
{
bool levelBegin();
bool levelBuffer(bool alternate, bool indices, std::uint32_t id,
    const void* src, std::uint32_t bytes, std::uint64_t& verifiedHash);
bool levelEnd();
bool levelUnload();
// After GPU idle, drops the live renderer's resident caches; catalog and textures stay.
bool releaseLiveCaches();

// N5 level-life evidence (M2/M3): one occupancy snapshot of the native
// level generation, computed live from the backends on every call (no
// static logging here). fence/completed hold the most recent measured
// unload/drain signal (g.fenceNext - 1 after the wait) and the actual
// completed value at that wait; loads keep the previous drained value.
// arenaBytes/arenaDesc are the per-generation maximum per-frame arena
// usage, reset at successful levelBegin and sampled after all recording
// before commit on the live path only. stale is 1 only when the previous
// generation's first buffer handle was proven rejected (E_INVALIDARG/null)
// while its replacement resolved at this generation's successful levelEnd;
// the first generation reports 0. A reused stale handle fails the load.
struct LevelLife
{
    unsigned long long gen{};
    unsigned long long buffers{};
    unsigned long long geoBytes{};
    unsigned long long textures{};
    unsigned long long texBytes{};
    unsigned long long heaps{};
    unsigned long long targets{};
    unsigned long long fence{};
    unsigned long long completed{};
    unsigned long long arenaBytes{};
    unsigned long long arenaDesc{};
    unsigned long long stale{};
};

LevelLife levelLife();
} // namespace r5
