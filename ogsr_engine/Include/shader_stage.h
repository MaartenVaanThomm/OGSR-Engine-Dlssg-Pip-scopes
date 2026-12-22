#pragma once
// N8 M2 2B: device-free shader metadata helpers. Claude Sonnet 5.6 (Claude Code).
// Pure std header so tests/ can exercise it without the engine.

#include <cstdint>
#include <string_view>

namespace shader_stage
{
// Stage presence comes from compiled bytecode, not from a D3D11 handle. Empty
// ("null") wrappers are legal and stay absent. A null pointer is absent.
template <class T>
inline bool present(const T* stage)
{
    return stage != nullptr && stage->present;
}

enum class Pair
{
    Flat, // neither hull nor domain
    Tess, // both (PN and height-map tessellation)
    Corrupt // exactly one of the two
};

inline Pair classifyPair(bool hs, bool ds)
{
    if (hs != ds)
        return Pair::Corrupt;
    return hs ? Pair::Tess : Pair::Flat;
}

inline const char* name(Pair pair)
{
    switch (pair)
    {
    case Pair::Flat: return "none";
    case Pair::Tess: return "pair";
    default: return "corrupt";
    }
}

// Exact, case-sensitive, space/tab separated command-line token.
inline bool hasToken(std::string_view line, std::string_view token)
{
    if (token.empty())
        return false;
    for (std::size_t at = line.find(token); at != std::string_view::npos; at = line.find(token, at + 1))
    {
        const std::size_t end = at + token.size();
        const bool left = at == 0 || line[at - 1] == ' ' || line[at - 1] == '\t';
        const bool right = end == line.size() || line[end] == ' ' || line[end] == '\t';
        if (left && right)
            return true;
    }
    return false;
}

inline constexpr std::uint64_t kHashSeed = 14695981039346656037ull;

// FNV-1a over one canonical line plus a separator.
inline std::uint64_t hashLine(std::uint64_t hash, std::string_view line)
{
    for (const char c : line)
        hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    return (hash ^ static_cast<unsigned char>('\n')) * 1099511628211ull;
}
} // namespace shader_stage
