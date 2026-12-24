// CPU checks of the forward pass: its constants and its fixture.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"
#include "test_env.h"

#include "../tools/renderer_research/nativevk/offscreen/passes/forward_fixture.h"

#include <cstdio>

namespace fx = forward_fixture;

namespace
{
fx::Tolerance tolerance()
{
    fx::Tolerance t;
    CHECK(fx::load(g_repoRoot + "/tools/renderer_research/nativevk/offscreen/passes/forward_tolerance.txt", t));
    return t;
}
}

TEST(VkForward, ConstantsEyeFogAndFlags)
{
    fx::Scene s;
    fx::build(s);
    const forward_plan::Constants c = forward_plan::constants(
        s.forward, s.atmosphere, s.view, s.projection, s.time, s.rain, s.skyBlend, fx::kWidth, fx::kHeight);
    CHECK(std::fabs(c.eyeTime[0] - 1.f) < 1e-5f);
    CHECK(std::fabs(c.eyeTime[1] - 2.5f) < 1e-5f);
    CHECK(std::fabs(c.eyeTime[2] + 3.f) < 1e-5f);
    CHECK(std::fabs(c.fogParams[3] - 1.f / 36.f) < 1e-6f);
    // calc_fogging is 1 at fog_near in front of the camera and 0 at fog_far.
    for (const auto& [distance, fog] : {std::pair{4.f, 1.f}, std::pair{40.f, 0.f}})
    {
        float p[3], value = c.fogPlane[3];
        for (int i = 0; i < 3; ++i)
        {
            p[i] = c.eyeTime[i] + s.view[i * 4 + 2] * distance;
            value += p[i] * c.fogPlane[i];
        }
        CHECK(std::fabs(value - fog) < 0.02f);
    }
    CHECK(c.sunDirection[3] == 1.f);
    CHECK(c.hemi[3] == 0.f);
    CHECK(c.sunColor[3] == fx::kRain);
}

TEST(VkForward, FixtureCoversEveryKindAndItsFaults)
{
    const fx::Tolerance t = tolerance();
    fx::Scene nominal;
    fx::build(nominal);
    const fx::Image want = fx::expected(nominal, t);
    printf("  covered=%zu unscored=%zu water=%zu vertex=%zu plane=%zu\n", want.covered, want.unscored, want.water,
        want.vertex, want.plane);
    CHECK(want.covered > 8000);
    CHECK(want.water > 6000);
    CHECK(want.vertex > 1000);
    CHECK(want.plane > 1000);
    CHECK(want.unscored <= want.covered * t.maxUnscored);
    size_t finite = 0;
    for (const auto& pixel : want.colour)
        finite += std::isfinite(pixel[0]) && std::isfinite(pixel[1]) && std::isfinite(pixel[2]) &&
            std::isfinite(pixel[3]);
    CHECK(finite == fx::kPixels);
    CHECK(fx::differing(want, want.colour, t) == 0);
    fx::Scene dry; // the pass scores it too
    fx::build(dry, fx::Control::None, false);
    const fx::Image still = fx::expected(dry, t);
    printf("  dry unscored=%zu\n", still.unscored);
    CHECK(still.unscored <= still.covered * t.maxUnscored);
    // The faults the pass plants through its pipeline (cull, depth) need the GPU.
    for (const fx::Control control : {fx::Control::RainOff, fx::Control::HeightFogOff, fx::Control::Underground,
             fx::Control::SkyHemi, fx::Control::SkyBlendIgnored, fx::Control::PlaneUnswizzled,
             fx::Control::VertexSwizzled})
    {
        fx::Scene s;
        fx::build(s, control);
        const uint32_t differ = fx::differing(want, fx::expected(s, t).colour, t);
        printf("  %s differs=%u\n", fx::name(control), differ);
        CHECK(differ >= t.minControlPixels);
    }
}
