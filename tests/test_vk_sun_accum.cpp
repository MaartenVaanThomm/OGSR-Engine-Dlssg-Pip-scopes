// CPU checks of the sun_accum fixture: enough of it is scored, and the faults
// the CPU can model change enough pixels to be detected.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"
#include "test_env.h"

#include <algorithm>
#include <cstdio>

#include "../tools/renderer_research/nativevk/offscreen/passes/sun_accum_fixture.h"

TEST(VkSunAccum, ExpectationDetectsTheFaults)
{
    local_fixture::Tolerance t;
    CHECK(local_fixture::load(g_repoRoot + "/tools/renderer_research/nativevk/offscreen/passes/local_lights_tolerance.txt",
        t));
    local_fixture::Scene scene;
    local_fixture::build(scene);
    std::vector<local_fixture::ShadowLayer> layers;
    for (uint32_t v = 0; v < local_fixture::kVolumes; ++v)
        layers.push_back(local_fixture::expectedShadow(scene, v, local_fixture::Control::None, t));
    const local_fixture::LightImage local =
        local_fixture::expectedLight(scene, layers, local_fixture::Control::None, t);
    const size_t pixels = local.scored.size();
    for (const uint32_t quality : {0u, 4u})
    {
        const local_fixture::LightImage good =
            sun_accum_fixture::expected(local, quality, sun_accum_fixture::Fault::None, t);
        const auto unscored = std::count(good.scored.begin(), good.scored.end(), uint8_t{0});
        CHECK(unscored <= pixels * t.maxUnscored);
        if (quality == 4)
        {
            const local_fixture::LightImage lit =
                sun_accum_fixture::expected(local, quality, sun_accum_fixture::Fault::OutsideLit, t);
            const uint32_t differ = local_fixture::differing(good, lit.rgb.data(), t);
            std::printf("outside_lit differs %u\n", static_cast<unsigned>(differ));
            CHECK(differ >= t.minControlPixels);
        }
        for (const auto fault : {sun_accum_fixture::Fault::WrongCascade, sun_accum_fixture::Fault::NoSunShadow,
                 sun_accum_fixture::Fault::GBufferDepth})
        {
            const local_fixture::LightImage bad = sun_accum_fixture::expected(local, quality, fault, t);
            CHECK(local_fixture::differing(good, bad.rgb.data(), t) >= t.minControlPixels);
        }
    }
}
