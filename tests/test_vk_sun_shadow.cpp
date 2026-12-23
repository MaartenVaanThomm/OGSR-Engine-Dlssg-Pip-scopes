// The offscreen sun shadow fixture, checked without a device: its records pass
// vk_frame's caster checks and the CPU expectation reacts to every negative
// control that the GPU run scores.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"
#include "test_env.h"

#include "../ogsr_engine/Include/vk_level.h"
#include "../tools/renderer_research/nativevk/offscreen/passes/sun_shadow_fixture.h"

#include <memory>

using sun_fixture::Control;

namespace
{
sun_fixture::Tolerance tolerance()
{
    sun_fixture::Tolerance t;
    CHECK(sun_fixture::load(g_repoRoot + "/tools/renderer_research/nativevk/offscreen/passes/sun_shadow_tolerance.txt", t));
    return t;
}
} // namespace

TEST(VkSunShadow, FixtureGraphsPassTheFrameChecks)
{
    for (uint32_t c = 0; c < static_cast<uint32_t>(Control::Count); ++c)
    {
        sun_fixture::Scene scene;
        sun_fixture::build(scene, static_cast<Control>(c));
        vk_level::Plan plan;
        CHECK(vk_level::plan(&scene.level, plan) == nullptr);
        const vk_level::Resident resident(1, plan);
        const vk_game::DeferredModelImage images[1]{};
        vk_frame::Frame frame{};
        frame.meshes = scene.meshes.data();
        frame.meshCount = static_cast<uint32_t>(scene.meshes.size());
        frame.images = images;
        frame.imageCount = 1;
        const vk_frame::Resident loaded{1, 2, 16, 16, &resident.view()};
        vk_frame::Result result{};
        vk_frame::detail::Checker checker{frame, loaded, result};
        uint64_t casters = 0, bytes = 0;
        for (const vk_frame::Mesh& mesh : scene.meshes)
            CHECK(checker.mesh(mesh, bytes));
        for (const vk_frame::CasterGraph& graph : scene.sun.cascades)
        {
            const bool ok = checker.graph(graph, "sun", casters);
            CHECK(ok);
            if (!ok)
                mini::FailTest(sun_fixture::name(static_cast<Control>(c)), result.token);
        }
    }
}

TEST(VkSunShadow, ExpectationDetectsEveryControl)
{
    const sun_fixture::Tolerance limits = tolerance();
    sun_fixture::Scene scene;
    sun_fixture::build(scene, Control::None);
    for (uint32_t cascade = 0; cascade < 3; ++cascade)
    {
        const sun_fixture::Expected expected = sun_fixture::expect(scene, cascade, limits);
        CHECK(expected.covered > 40000u);
        CHECK(expected.unscored < limits.maxUnscored * expected.covered);
        CHECK_EQ(sun_fixture::wrongPixels(expected, expected.code.data()), 0u);
        for (uint32_t c = 1; c < static_cast<uint32_t>(Control::Count); ++c)
        {
            sun_fixture::Scene changed;
            sun_fixture::build(changed, static_cast<Control>(c));
            const sun_fixture::Expected other = sun_fixture::expect(changed, cascade, limits);
            const uint32_t wrong = sun_fixture::wrongPixels(expected, other.code.data());
            if (wrong < limits.minControlPixels)
                mini::FailTest(sun_fixture::name(static_cast<Control>(c)), std::to_string(wrong) + " wrong pixels");
        }
    }
}
