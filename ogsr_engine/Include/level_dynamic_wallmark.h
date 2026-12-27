// Engine (dynamic) wallmarks: CWallmarksEngine's CPU-built triangles for the
// native D3D12 path. std only. Author: Claude Sonnet 5.6 (Claude Code).
#pragma once

#include "level_world_ui.h"

#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace level_dynamic_wallmark
{
using Vertex = level_world_ui::Vertex; // FVF::LIT bytes

inline constexpr std::size_t kMaxVertices = 262144;
inline constexpr std::size_t kMaxBatches = 64;

struct Batch
{
    std::uint32_t first = 0;
    std::uint32_t count = 0;
    bool blood = false;    // effects_wallmark_blood, else effects_wallmark
    bool cullNone = false; // skeleton marks
    // D3D11_BLEND / write mask values of the R4 pass (same numbers in D3D12).
    std::uint32_t srcBlend = 0, destBlend = 0, srcAlpha = 0, destAlpha = 0, writeMask = 0;
    std::shared_ptr<const level_post_pp::NoiseImage> texture;
};

struct Stream
{
    std::uint32_t frame = 0;
    bool pip = false;
    float viewProjection[16]{}; // R4's shifted wallmark projection
    float bloodScale[2]{};      // ssfx_blood_decals.xy
    std::vector<Vertex> vertices; // triangle list
    std::vector<Batch> batches;   // draw order
};

inline bool validate(const Stream& stream) noexcept
{
    if (stream.vertices.empty() || stream.vertices.size() > kMaxVertices ||
        stream.batches.empty() || stream.batches.size() > kMaxBatches)
        return false;
    for (float f : stream.viewProjection)
        if (!std::isfinite(f))
            return false;
    if (!std::isfinite(stream.bloodScale[0]) || !std::isfinite(stream.bloodScale[1]))
        return false;
    std::size_t next = 0;
    for (const Batch& b : stream.batches)
    {
        if (!b.texture || b.first != next || b.count == 0 || b.count % 3 != 0 ||
            b.count > stream.vertices.size() - next)
            return false;
        next += b.count;
    }
    return next == stream.vertices.size();
}
} // namespace level_dynamic_wallmark
