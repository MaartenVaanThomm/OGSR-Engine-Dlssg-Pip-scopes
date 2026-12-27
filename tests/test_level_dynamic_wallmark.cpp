// Engine wallmark stream tests by Claude Sonnet 5.6 (Claude Code).
#include <limits>
#include "mini_test.h"

#include "../ogsr_engine/Include/level_dynamic_wallmark.h"

TEST(LevelDynamicWallmark, ValidateRequiresContiguousTexturedTriangleBatches) {
    level_dynamic_wallmark::Stream s{};
    CHECK(!level_dynamic_wallmark::validate(s));
    s.vertices.resize(9);
    level_dynamic_wallmark::Batch b;
    b.count = 3;
    b.texture = std::make_shared<level_post_pp::NoiseImage>();
    s.batches.push_back(b);
    b.first = 3;
    b.count = 6;
    s.batches.push_back(b);
    CHECK(level_dynamic_wallmark::validate(s));
    s.batches[1].first = 6;
    CHECK(!level_dynamic_wallmark::validate(s));
    s.batches[1].first = 3;
    s.batches[1].count = 3;
    CHECK(!level_dynamic_wallmark::validate(s));
    s.batches[1].count = 6;
    s.batches[0].texture.reset();
    CHECK(!level_dynamic_wallmark::validate(s));
    s.batches[0].texture = s.batches[1].texture;
    s.bloodScale[0] = std::numeric_limits<float>::infinity();
    CHECK(!level_dynamic_wallmark::validate(s));
}
