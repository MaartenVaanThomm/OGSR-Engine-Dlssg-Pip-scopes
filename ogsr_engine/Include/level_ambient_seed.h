// Seeded ambient effects, private diagnostic (lead items 257 A, 258 B): env
// R5_DIAG_AMBIENT=seed or seed:<n>. Pure std, covered by tests/test_level_ambient_seed.cpp.
// Author: Claude Sonnet 5.6 (Claude Code).
#pragma once

#include <cstdint>
#include <cstring>

namespace level_ambient
{
inline constexpr uint32_t kDefaultSeed = 1;

// False leaves the switch off: anything but "seed" or "seed:<decimal>".
inline bool parseSwitch(const char* value, uint32_t& seed) noexcept
{
    if (!value || std::strncmp(value, "seed", 4) != 0)
        return false;
    if (value[4] == 0)
    {
        seed = kDefaultSeed;
        return true;
    }
    if (value[4] != ':' || value[5] == 0)
        return false;
    uint64_t number = 0;
    for (const char* c = value + 5; *c; ++c)
    {
        if (*c < '0' || *c > '9' || (number = number * 10 + (*c - '0')) > 0xffffffffull)
            return false;
    }
    seed = static_cast<uint32_t>(number);
    return true;
}

// The generator seed of the pick-th effect pick, so a pick does not depend on the frame count.
constexpr uint32_t pickSeed(uint32_t seed, uint32_t pick) noexcept { return seed + pick * 0x9E3779B9u; }
} // namespace level_ambient
