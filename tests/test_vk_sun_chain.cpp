// CPU checks of the sun_chain fixture: enough is scored, all three cascades
// carry shadows, and casters that draw nothing are detected.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"
#include "test_env.h"

#include <algorithm>
#include <cstdio>

#include "../tools/renderer_research/nativevk/offscreen/passes/sun_chain_fixture.h"

TEST(VkSunChain, ExpectationShadowsEveryCascade)
{
    const std::string passes = g_repoRoot + "/tools/renderer_research/nativevk/offscreen/passes/";
    local_fixture::Tolerance light;
    sun_fixture::Tolerance depth;
    CHECK(local_fixture::load(passes + "local_lights_tolerance.txt", light));
    CHECK(sun_fixture::load(passes + "sun_shadow_tolerance.txt", depth));
    sun_fixture::Scene scene;
    sun_fixture::build(scene, sun_fixture::Control::None);
    sun_fixture::Expected maps[3], empty[3];
    for (uint32_t c = 0; c < 3; ++c)
    {
        maps[c] = sun_fixture::expect(scene, c, depth);
        empty[c] = sun_chain_fixture::cleared(maps[c]);
    }
    for (const uint32_t quality : {0u, 1u})
    {
        vk_frame::SunShadows sun = scene.sun;
        sun_chain_fixture::receive(sun, quality);
        const sun_chain_fixture::Expected good = sun_chain_fixture::expected(sun, maps, quality, light);
        const sun_chain_fixture::Expected lit = sun_chain_fixture::expected(sun, empty, quality, light);
        const auto unscored = std::count(good.image.scored.begin(), good.image.scored.end(), uint8_t{0});
        std::printf("sun_chain q%u unscored %d shadowed %d %d %d\n", quality, static_cast<int>(unscored),
            static_cast<int>(good.cascade[0]), static_cast<int>(good.cascade[1]), static_cast<int>(good.cascade[2]));
        CHECK(unscored <= good.image.scored.size() * light.maxUnscored);
        for (const size_t pixels : good.cascade)
            CHECK(pixels >= light.minControlPixels);
        CHECK(local_fixture::differing(good.image, lit.image.rgb.data(), light) >= light.minControlPixels);
    }
}
