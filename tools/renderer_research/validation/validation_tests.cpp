#include "validation.h"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <limits>
using namespace renderer_validation;
namespace {
void require(bool ok, const char* message) { if (!ok) { std::cerr << message << '\n'; std::exit(1); } }
Pixel at(const Image& image, unsigned x, unsigned y) { return image.pixels[y * width + x]; }
}
int main() {
    for (unsigned f = 0; f != 2; ++f) {
        auto a = expected_frame(f);
        require(compare(a).empty(), "oracle comparison failed");
        const unsigned left = 8 + 8*f, mirror = 64 - (left + 24);
        require(at(a.passes[1].image, left, 16).color == Color{255,0,0,255}, "main rectangle start");
        require(at(a.passes[1].image, left+23, 47).id == 11, "main rectangle end");
        require(at(a.passes[1].image, left-1, 16).id == 0, "main clear");
        require(at(a.passes[2].image, mirror, 16).id == 22, "mirrored pip rectangle");
        require(at(a.passes[0].image, left, 16).depth == .25f, "shadow depth");
        auto changed = a; changed.passes[1].image.pixels[16*width+left].color[0] = 254;
        require(!compare(changed).empty(), "missed color fault");
        changed = a; changed.passes[2].image.pixels[16*width+mirror].id = 11;
        require(!compare(changed).empty(), "missed ID fault");
        changed = a; changed.passes[0].image.pixels[16*width+left].depth = std::numeric_limits<float>::quiet_NaN();
        require(!compare(changed).empty(), "missed depth fault");
        changed = a; std::swap(changed.passes[0], changed.passes[1]);
        require(!compare(changed).empty(), "missed pass reorder");
        changed = a; std::swap(changed.passes[1].draws[0], changed.passes[1].draws[1]);
        require(!compare(changed).empty(), "missed draw reorder");
        changed = a; changed.passes[1].skipped.clear();
        require(!compare(changed).empty(), "missed fallback fault");
    }
    auto stale = expected_frame(1); stale.pip_history = 1;
    require(!compare(stale).empty(), "missed stale history");
    stale = expected_frame(1); stale.main_history.reset();
    require(!compare(stale).empty(), "missed missing history");
    std::vector<DrawState> states;
    for (unsigned i=0; i<4; ++i) states.push_back({i, 1, 1, 1, 1, true});
    const std::vector<unsigned> order{0,1,2,3};
    require(compare_grouping(states, order, {4,1,1}).empty(), "identical grouping");
    for (unsigned i=0; i<4; ++i) states[i].texture = i%2;
    require(compare_grouping(states, order, {4,4,1}).empty(), "texture grouping");
    for (unsigned i=0; i<4; ++i) { states[i].texture = 1; states[i].depth_state = i%2; }
    require(compare_grouping(states, order, {4,4,4}).empty(), "depth grouping");
    std::swap(states[0], states[2]);
    require(!compare_grouping(states, order, {4,4,4}).empty(), "missed grouping reorder");
    states = {{0,1,1,1,0,true},{1,1,1,1,1,false}};
    require(grouping(states).material_runs == 2, "unsupported texture indexing");
    states = {{0,1,1,1,0,false},{1,1,1,1,0,true},{2,1,1,1,1,true}};
    require(compare_grouping(states, {0,1,2}, {3,2,2}).empty(), "non-indexable draw before texture change");
    states = {{0,1,1,1,0,true},{1,1,1,1,1,true},{2,1,1,1,1,false}};
    require(compare_grouping(states, {0,1,2}, {3,2,2}).empty(), "non-indexable draw after texture change");
    require(grouping({}).draws == 0 && grouping({}).batches == 0, "empty grouping");
    std::cout << "validation tests passed\n";
}
