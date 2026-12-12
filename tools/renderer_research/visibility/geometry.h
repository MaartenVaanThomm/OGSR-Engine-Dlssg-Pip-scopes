#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace visibility {

// One static leaf: 1-based ID plus AABB as min XYZ then max XYZ.
struct Leaf {
    std::uint32_t id = 0;
    float bounds[6] = {};
};

// Frustum shader input decoded from geometry.bin (see
// tools/renderer_research/overlap/CANDIDATES.md): PiP view, PiP projection,
// main view, main projection, each 16 row-major binary32 values, followed by
// ID-ordered leaf rows.
struct Geometry {
    std::uint32_t frame = 0;
    float matrices[4][16] = {};
    std::vector<Leaf> leaves;
};

// Reads and validates the whole file. Rejects malformed, duplicate or zero
// IDs, nonfinite floats, unordered IDs or bounds, extra, missing or
// truncated data, and leaf counts outside 1..65535. Throws
// std::runtime_error on any violation. CPU-only.
Geometry read(const std::filesystem::path& path);

} // namespace visibility
