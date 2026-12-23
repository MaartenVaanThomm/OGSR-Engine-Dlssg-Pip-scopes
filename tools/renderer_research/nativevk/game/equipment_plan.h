#pragma once
// CPU half of game/equipment: where each equipment draw's vertices, indices and
// bone palettes go in the upload buffers, and the palette block's layout.
// Standard library and frame types only.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include "../../../../ogsr_engine/Include/level_skin.h"
#include "../../../../ogsr_engine/Include/vk_game_api.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace gamevk::equipment_plan
{
// level_skin::Palettes: 128 current bones, then 128 previous bones.
constexpr size_t kPaletteHalf = level_skin::detail::kMaxBones * sizeof(level_skin::Bone);
constexpr size_t kPaletteBytes = 2 * kPaletteHalf;
static_assert(kPaletteBytes == 12288);

struct Row
{
    uint64_t vb, ib, palette;
};
struct Plan
{
    std::vector<Row> rows; // one per draw, in draw order
    uint64_t vbBytes = 0, ibBytes = 0, paletteBytes = 0;
};

// paletteAlignment: the device's uniform offset alignment, a power of two.
inline Plan plan(const vk_game::SkinDraw* draws, uint32_t count, uint64_t paletteAlignment)
{
    const auto align = [](uint64_t value, uint64_t to) { return (value + to - 1) & ~(to - 1); };
    Plan out;
    out.rows.reserve(count);
    for (uint32_t i = 0; i < count; ++i)
    {
        out.rows.push_back({out.vbBytes, out.ibBytes, out.paletteBytes});
        out.vbBytes = align(out.vbBytes + uint64_t{draws[i].vertexCount} * sizeof(level_skin::Vertex), 16);
        out.ibBytes = align(out.ibBytes + uint64_t{draws[i].indexCount} * sizeof(uint16_t), 4);
        out.paletteBytes = align(out.paletteBytes + kPaletteBytes, paletteAlignment);
    }
    return out;
}

// words[12] is the bone count. Bones past it are zero.
inline void fillPalette(uint8_t* out, const vk_game::SkinDraw& draw)
{
    const size_t bytes = size_t{draw.words[12]} * sizeof(level_skin::Bone);
    std::memset(out, 0, kPaletteBytes);
    std::memcpy(out, draw.palette, bytes);
    std::memcpy(out + kPaletteHalf, draw.previousPalette, bytes);
}
}
