#pragma once
// N7 M1 portable lighting-input row formatting and stream helpers, shared by
// the Vulkan route (-vk_skin -level_hands -level_light_inputs) and the matched
// R4 control (-r4_skin -r4_rigid_control -level_hands -level_light_inputs).
// Self-contained: C++ standard library, level_lighting.h and level_live.h
// (row helpers) only. No D3D, Vulkan or engine types appear here, so the row
// grammar is unit tested without an engine build (tests/test_level_light_inputs.cpp).
//
// Ported and adapted from the DX12 N7 M1 producer core (level_lighting_bridge.h
// at fcef15e26, lighting stream by Qwen3.8-Max, OpenAI, T3 Code). Differences,
// all deliberate:
//   * no command-line parsing and no Msg/logging here: the switch is parsed
//     once by vk_startup::Select (-level_light_inputs) and the engine adapter
//     (vk_lighting_bridge.h) owns the state and the Msg calls;
//   * N6 Vulkan has a single main view (no PiP): every row is "main" and a pip
//     request is rejected by the adapter, never formatted here;
//   * the LEVELIVE view row uses the existing level_live::formatViewLine
//     grammar unchanged (dev play main sector generation w h draws digest16
//     16xhex8 VP), fed from the same CORDONLIVE sample on both backends.
//
// Rows (one summary per accepted view, directly after that view's LEVELHANDS
// row; sampled plays also carry the ordered receipt):
//   LEVELLIGHT <dev> main <point> <spot> <shadowed> <digest16>
//   LEVELLIGHTDATA <dev> main <wordOffset> <8hex> ...   (contiguous 16-word
//                                                          chunks, last shorter)
//   LEVELLIGHTBOOT <dev> main                              (sanctioned boot view only,
//                                                          immediately preceded by its
//                                                          LEVELIVE view row, bootViewLine)
//   LEVELLIGHT error <token>                               (sticky fail closed)
//
// Author: Mistral Vibe (mistral-large-4-0), engine worker A, Vulkan N7 M1 first
// slice, 14 December 2026. Stream contract: Qwen3.8-Max (OpenAI, T3 Code).
// N7.1 boot fixes by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026:
//   * sectorToSigned: strict conversion of the native (full-width) engine sector id,
//     whose invalid sentinel is the maximum of its unsigned type, to the signed
//     LEVELIVE sector (-1 = unknown);
//   * bootViewLine: the one LEVELIVE view row that must immediately precede every
//     LEVELLIGHTBOOT row (play UINT32_MAX, sector -1, main), built by the unchanged
//     level_live::formatViewLine from the real generation, size, draws and VP.
// N7.2 sector boot alignment by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026:
//   * forceSectorLookupAtLoad: the pure rule for the loading-site RESET_SECTORS_HACK of the
//     Vulkan world (an armed first load leaves it to R4's own post-precache request);
//   * projectionDiagLine: one bounded, pathless diagnosis row for the first lighting stream
//     rejected for its projection.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

#include "level_lighting.h"
#include "level_live.h"

namespace vk_lighting {

// Strict native-width sector conversion. T is the unsigned type of the engine
// sector id (IRender_Sector::sector_id_t, size_t); its maximum is the invalid
// sentinel INVALID_SECTOR_ID and maps to level_live::kUnknownSector (-1). Any
// other id keeps its value; an id above INT64_MAX that is not the sentinel is
// unrepresentable and returns false (the caller fails closed). The comparison
// is done at the width of T: a value narrowed to 32 bits before this call is a
// valid id here, never the sentinel, which is exactly the bug this guards.
template <class T>
inline bool sectorToSigned(T sector, int64_t& out)
{
    static_assert(std::is_unsigned_v<T>, "engine sector ids are unsigned");
    if (sector == (std::numeric_limits<T>::max)())
    {
        out = level_live::kUnknownSector;
        return true;
    }
    if (static_cast<uint64_t>(sector) > static_cast<uint64_t>((std::numeric_limits<int64_t>::max)()))
    {
        out = level_live::kUnknownSector;
        return false;
    }
    out = static_cast<int64_t>(sector);
    return true;
}

// The DX12 boot predicate, unchanged, as one pure function: the first accepted
// main view of a generation (firstMainGenDone != generation), in the loading
// state (play UINT32_MAX, sector -1), unsampled, whose full transform has the
// pure-rotation tail 0,0,0,1 while the actual Device.mProject is exactly the
// identity. Never keyed to a device number or a concrete sector.
inline bool bootCandidate(
    uint32_t firstMainGenDone,
    uint32_t generation,
    uint32_t play,
    int64_t sector,
    bool sampled,
    bool affineVpTail,
    bool identityProjection)
{
    return firstMainGenDone != generation &&
        play == level_live::kUnavailablePlay &&
        sector == level_live::kUnknownSector &&
        !sampled &&
        affineVpTail &&
        identityProjection;
}

// [N7.2] Loading-site sector reset of the Vulkan world (VkLevelWorld::loadVisibility).
// R4's CRender::LoadSectors leaves last_sector_id invalid and does NOT request a forced
// sector lookup; the only R4 request comes from CGamePersistent::OnFrame once precache has
// finished. The default (unarmed) Vulkan route keeps its original forced lookup at load.
// An armed -level_light_inputs first load follows R4 exactly, so the first loading view of
// both backends sees the same invalid sector (the boot view). A reload of a running level
// (reloading) has no precache request behind it and must keep the real gameplay sector, so
// it always forces the lookup.
inline bool forceSectorLookupAtLoad(bool lightInputsArmed, bool reloading)
{
    return !lightInputsArmed || reloading;
}

// [N7.2] The one-time diagnosis row of the first lighting stream rejected for its projection
// (token "projection_not_perspective"), so a wrong boot classification can be told from a
// wrong projection source. Pathless: only counters, flags and hex words. Not a LEVELLIGHT
// row (the strict row grammar is untouched). `projection` is the actual Device.mProject
// (16 floats, row-vector order); words 0, 5, 10, 11, 14, 15 are logged as lowercase hex.
inline std::string projectionDiagLine(
    uint32_t dev,
    const char* token,
    uint32_t generation,
    uint32_t firstMainGenDone,
    uint32_t play,
    int64_t sector,
    bool sampled,
    bool vpAffine,
    bool identityProjection,
    const float projection[16])
{
    char buf[512];
    int n = std::snprintf(buf, sizeof(buf),
        "! R5VK light projection diagnosis dev=%u token=%s generation=%u firstMainGenDone=%u play=%u "
        "sector=%lld sampled=%u vpAffine=%u identityProjection=%u bootFirstMain=%u bootPlay=%u bootSector=%u proj=",
        static_cast<unsigned>(dev), token ? token : "unknown", static_cast<unsigned>(generation),
        static_cast<unsigned>(firstMainGenDone), static_cast<unsigned>(play), static_cast<long long>(sector),
        sampled ? 1u : 0u, vpAffine ? 1u : 0u, identityProjection ? 1u : 0u,
        firstMainGenDone != generation ? 1u : 0u,
        play == level_live::kUnavailablePlay ? 1u : 0u,
        sector == level_live::kUnknownSector ? 1u : 0u);
    std::string line = n > 0 ? std::string(buf, static_cast<size_t>(n < static_cast<int>(sizeof(buf)) ? n : static_cast<int>(sizeof(buf)) - 1)) : std::string();
    static constexpr int kWords[] = {0, 5, 10, 11, 14, 15};
    for (size_t i = 0; i < sizeof(kWords) / sizeof(kWords[0]); ++i)
    {
        uint32_t bits = 0;
        std::memcpy(&bits, &projection[kWords[i]], sizeof(bits));
        char hex[16];
        std::snprintf(hex, sizeof(hex), "%s%08x", i == 0 ? "" : ",", static_cast<unsigned>(bits));
        line += hex;
    }
    return line;
}

// Frozen active-stream light limit of level_lighting::validate.
constexpr uint32_t kMaxLights = 1024u;
// Receipt words are logged in contiguous chunks of 16, only the last shorter.
constexpr size_t kChunkWords = 16u;

// Disjoint frozen group counts of one validated stream: unshadowed Point,
// unshadowed Spot and all shadowed entries (OmniFace and shadowed Spot).
struct GroupCounts
{
    uint32_t point = 0;
    uint32_t spot = 0;
    uint32_t shadowed = 0;
};

inline GroupCounts groupCounts(const level_lighting::Stream& stream)
{
    GroupCounts counts{};
    for (const level_lighting::Light& l : stream.lights)
    {
        if (l.shadow != 0u)
            ++counts.shadowed;
        else if (l.kind == level_lighting::Kind::Point)
            ++counts.point;
        else
            ++counts.spot;
    }
    return counts;
}

// LEVELLIGHT <dev> main <point> <spot> <shadowed> <digest16>, lowercase hex.
inline std::string lightLine(uint32_t dev, const level_lighting::Stream& stream)
{
    const GroupCounts counts = groupCounts(stream);
    std::string line = "LEVELLIGHT ";
    level_live::appendU32(line, dev);
    line += " main ";
    level_live::appendU32(line, counts.point);
    line.push_back(' ');
    level_live::appendU32(line, counts.spot);
    line.push_back(' ');
    level_live::appendU32(line, counts.shadowed);
    line.push_back(' ');
    level_live::appendDigest(line, level_lighting::digest(stream));
    return line;
}

// The ordered receipt of a SAMPLED view, in contiguous 16-word chunks (only
// the last shorter), exactly the level_lighting::receipt words:
// LEVELLIGHTDATA <dev> main <wordOffset> <8hex> ...
inline std::vector<std::string> dataLines(uint32_t dev, const level_lighting::Stream& stream)
{
    std::vector<std::string> lines;
    const std::vector<uint32_t> words = level_lighting::receipt(stream);
    char hex[9];
    for (size_t offset = 0; offset < words.size(); offset += kChunkWords)
    {
        std::string line = "LEVELLIGHTDATA ";
        level_live::appendU32(line, dev);
        line += " main ";
        level_live::appendU32(line, static_cast<uint32_t>(offset));
        const size_t end = offset + kChunkWords < words.size() ? offset + kChunkWords : words.size();
        for (size_t i = offset; i < end; ++i)
        {
            std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(words[i]));
            line.push_back(' ');
            line += hex;
        }
        lines.push_back(std::move(line));
    }
    return lines;
}

inline std::string bootLine(uint32_t dev)
{
    std::string line = "LEVELLIGHTBOOT ";
    level_live::appendU32(line, dev);
    line += " main";
    return line;
}

// The LEVELIVE view row of the sanctioned boot view: the strict DX12 grammar of
// level_live::formatViewLine with play UINT32_MAX, sector -1 and main fixed (the
// boot case by definition), and the real generation, size, draws and VP of the
// same CORDONLIVE sample. It must be logged immediately before LEVELLIGHTBOOT.
inline std::string bootViewLine(
    uint32_t dev,
    uint32_t generation,
    uint32_t width,
    uint32_t height,
    const level_view::Draw* draws,
    size_t drawCount,
    const float viewProjection[16])
{
    return level_live::formatViewLine(dev, level_live::kUnavailablePlay, false,
        level_live::kUnknownSector, generation, width, height, draws, drawCount, viewProjection);
}

inline std::string errorLine(const char* token)
{
    return std::string("LEVELLIGHT error ") + (token ? token : "unknown");
}

} // namespace vk_lighting
