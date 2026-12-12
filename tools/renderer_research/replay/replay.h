#pragma once
#include "fixture.h"
#include "validation.h"
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace renderer_replay {
using Matrix = std::array<float, 16>; // Row-major, row vectors; translation at indices 12-14.
using Vec3 = std::array<float, 3>;
struct Draw {
    std::string mesh, material, shader, fallback_reason;
    unsigned identity, first_index, index_count;
    int base_vertex;
    renderer_validation::Color color;
    std::uint32_t object_id;
    bool skipped;
    Matrix current, previous;
    Vec3 bounds_min, bounds_max;
};
struct Pass {
    renderer_validation::Pass kind;
    std::optional<unsigned> history;
    std::string color_target, id_target, depth_target;
    renderer_validation::Color clear_color;
    std::uint32_t clear_id;
    float clear_depth;
    Matrix view, previous_view;
    std::vector<Draw> draws;
};
struct Frame { unsigned number; std::vector<Pass> passes; };
struct Scene {
    unsigned width, height;
    std::string mesh;
    std::vector<Vec3> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<Frame> frames;
};
// Throws std::runtime_error for invalid input or unsupported profile variants.
Scene decode(const renderer_fixture::Fixture& fixture);
// Seeds pass order and view history. Backends append visited IDs, skips and pixels.
renderer_validation::FrameResult metadata(const Frame& frame);
}
