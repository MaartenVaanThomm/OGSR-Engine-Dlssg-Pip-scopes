// CPU checks of the LOD quad / grass mipmap fixture: the committed tolerances,
// legal meadow data and what the expectation covers. The planted faults are
// checked by the device run. No device.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"
#include "test_env.h"

#include "../tools/renderer_research/nativevk/offscreen/passes/grass_distant_fixture.h"

#include <cstdio>

namespace
{
using namespace grass_distant_fixture;
}

TEST(VkGrassDistant, ExpectationCoversLodGrassAndEarlierGeometry)
{
    Tolerance t;
    CHECK(load(g_repoRoot + "/tools/renderer_research/nativevk/offscreen/passes/grass_distant_tolerance.txt", t));
    Scene scene;
    build(scene);
    CHECK(scene.meadow.lodCount == 2);
    for (uint32_t i = 0; i < scene.meadow.lodCount; ++i)
        CHECK(scene.meadow.lods[i].count % 4u == 0);
    const Image want = expected(t);
    std::printf("    lod=%zu grass=%zu below=%zu unscored=%zu\n", want.lod, want.grass, want.below, want.g.unscored);
    CHECK(want.lod > 4000);
    CHECK(want.grass > 2000);
    CHECK(want.below > 10000);
    CHECK(want.g.unscored <= want.g.covered * t.maxUnscored);
    CHECK(differing(want.g, grass_fixture::planesOf(want.g), t) == 0);
    CHECK(unresolvedLod(want.g, grass_fixture::planesOf(want.g)) == 0);
    Planes empty = grass_fixture::planesOf(want.g);
    empty.id.assign(empty.id.size(), 0);
    CHECK(unresolvedLod(want.g, empty) > 4000);
}
