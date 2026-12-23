#pragma once
// Device-free half of uploadLevel (docs/renderer/vulkan/N7_FRAME_FORMAT.md,
// "Geometry sets"): checks a LevelBuffers record, lays both sets out for one
// buffer each and keeps the counts and strides that vk_frame::validate reads.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <cstdint>
#include <vector>

#include "vk_frame.h"

namespace vk_level
{
struct Range
{
    uint32_t offset, count, stride; // bytes, elements, bytes per element
};
struct SetPlan
{
    std::vector<Range> vertices, indices;
    uint32_t bytes = 0; // 0 for an empty alternate set
};
struct Plan
{
    SetPlan sets[2];
};

// Returns null and fills out, or returns the failure token. Nothing but the
// record and its source tables is read.
inline const char* plan(const vk_frame::LevelBuffers* level, Plan& out)
{
    out = {};
    if (!level)
        return "level_null";
    if (level->bytes != sizeof(vk_frame::LevelBuffers))
        return "level_bytes";
    if (!level->worldGeneration)
        return "level_generation";
    for (uint32_t s = 0; s < 2; ++s)
    {
        const vk_frame::LevelSet& set = level->sets[s];
        if (s == 1 && !set.vbCount && !set.ibCount)
            continue;
        if (!set.vbCount || !set.ibCount || !set.vertices || !set.indices)
            return s ? "level_set1_sources" : "level_set0_sources";
        SetPlan& result = out.sets[s];
        uint64_t total = 0;
        // Same size rule as uploadWorld: 4-byte aligned ranges, set below 4 GiB.
        const auto append = [&](std::vector<Range>& ranges, const void* data, uint32_t count, uint32_t stride) {
            const uint64_t size = uint64_t(count) * stride;
            if (!data || !size || size > UINT32_MAX || total + size > UINT32_MAX - 3)
                return false;
            ranges.push_back({static_cast<uint32_t>(total), count, stride});
            total = (total + size + 3) & ~uint64_t(3);
            return true;
        };
        for (uint32_t i = 0; i < set.vbCount; ++i)
            if (!append(result.vertices, set.vertices[i].data, set.vertices[i].count, set.vertices[i].stride))
                return s ? "level_set1_vertices" : "level_set0_vertices";
        for (uint32_t i = 0; i < set.ibCount; ++i)
            if (!append(result.indices, set.indices[i].data, set.indices[i].count, 2))
                return s ? "level_set1_indices" : "level_set0_indices";
        result.bytes = static_cast<uint32_t>(total);
    }
    return nullptr;
}

// Owned copy of the counts and strides, with every data pointer null, for
// vk_frame::Resident::level. The caller's arrays are borrowed for the upload only.
class Resident
{
public:
    Resident(uint32_t worldGeneration, const Plan& plan)
    {
        record_.bytes = sizeof(record_);
        record_.worldGeneration = worldGeneration;
        for (uint32_t s = 0; s < 2; ++s)
        {
            for (const Range& r : plan.sets[s].vertices)
                vertices_[s].push_back({nullptr, r.count, r.stride});
            for (const Range& r : plan.sets[s].indices)
                indices_[s].push_back({nullptr, r.count});
            record_.sets[s] = {vertices_[s].data(), indices_[s].data(),
                static_cast<uint32_t>(vertices_[s].size()), static_cast<uint32_t>(indices_[s].size())};
        }
    }
    Resident(const Resident&) = delete;
    Resident& operator=(const Resident&) = delete;

    const vk_frame::LevelBuffers& view() const { return record_; }

private:
    std::vector<vk_game::VertexSource> vertices_[2];
    std::vector<vk_game::IndexSource> indices_[2];
    vk_frame::LevelBuffers record_{};
};
} // namespace vk_level
