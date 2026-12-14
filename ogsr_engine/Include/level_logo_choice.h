#pragma once

// Pure logic (std only) for the deterministic loading-illustration choice of CApplication::Level_Set
// in the flat UI reference run (-level_ui with an exact -immersion_reference replay). Level_Set picks
// one of the level's intro variants with ::Random before the simulated clock starts, so two otherwise
// identical runs could show a different variant. The engine keeps the original ::Random draw and, only
// when the gate is on, replaces its result with this seeded index. Both backends use the same rule.
//
// N6.3 loading illustration choice by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// AI-Model: Claude Sonnet 5.5 (claude-sonnet-5-5).

#include <cstdint>
#include <string_view>

namespace level_logo
{
inline std::uint32_t Fnv1aByte(std::uint32_t hash, unsigned char byte)
{
    return (hash ^ byte) * 16777619u;
}

inline std::uint32_t Fnv1aU32(std::uint32_t hash, std::uint32_t value)
{
    for (int i = 0; i < 4; ++i)
        hash = Fnv1aByte(hash, static_cast<unsigned char>((value >> (8 * i)) & 0xFFu));
    return hash;
}

// FNV-1a over seed (4 bytes, little endian), the level name (ASCII case folded) and the variant count.
inline std::uint32_t Hash(std::uint32_t seed, std::string_view levelName, std::uint32_t count)
{
    std::uint32_t hash = 2166136261u;
    hash = Fnv1aU32(hash, seed);
    for (const char c : levelName)
    {
        const unsigned char u = static_cast<unsigned char>(c);
        hash = Fnv1aByte(hash, (u >= 'A' && u <= 'Z') ? static_cast<unsigned char>(u + ('a' - 'A')) : u);
    }
    return Fnv1aU32(hash, count);
}

// 0-based variant index in [0, count); 0 when count == 0.
inline std::uint32_t ReferenceIndex(std::uint32_t seed, std::string_view levelName, std::uint32_t count)
{
    return count ? Hash(seed, levelName, count) % count : 0u;
}

// `drawn` is the result of the unchanged random draw. Gate off or no variants: return it untouched.
inline int Choose(bool gate, int drawn, std::uint32_t seed, std::string_view levelName, int count)
{
    if (!gate || count <= 0)
        return drawn;
    return static_cast<int>(ReferenceIndex(seed, levelName, static_cast<std::uint32_t>(count)));
}
} // namespace level_logo
