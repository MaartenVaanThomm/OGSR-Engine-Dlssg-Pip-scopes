// CPU checks of the offscreen local-light fixture: the frame data is legal, the
// expected image exercises every path and every planted fault changes it by more
// than the tolerance. No device.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"
#include "test_env.h"

#include "../tools/renderer_research/nativevk/offscreen/passes/local_fixture.h"

#include <cstdio>
#include <memory>

namespace
{
using namespace local_fixture;

struct Fixture
{
    Scene scene;
    Tolerance tolerance;
    std::vector<ShadowLayer> shadows;
    bool loaded = false;
};
const Fixture& fixture()
{
    static const auto f = [] {
        auto out = std::make_unique<Fixture>();
        out->loaded = load(g_repoRoot + "/tools/renderer_research/nativevk/offscreen/passes/local_lights_tolerance.txt",
            out->tolerance);
        build(out->scene);
        for (uint32_t v = 0; v < kVolumes; ++v)
            out->shadows.push_back(expectedShadow(out->scene, v, Control::None, out->tolerance));
        return out;
    }();
    return *f;
}
}

TEST(VkLocalLights, FrameDataIsLegal)
{
    const Fixture& f = fixture();
    CHECK(f.loaded);
    for (uint32_t v = 0; v < kVolumes; ++v)
    {
        const vk_frame::LocalVolume& volume = f.scene.volumes[v];
        CHECK(level_local::detail::checkClipShape(volume.graph.transform));
        const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        float adjust[16];
        level_local::detail::texelAdjust(volume.edge, true, adjust);
        CHECK(level_local::detail::checkForward(identity, volume.shadow, volume.graph.transform, adjust));
        CHECK(level_local::detail::checkLightFrame(volume.graph.transform, f.scene.lights[v], identity));
    }
    level_lighting::Stream stream{};
    stream.active = true;
    stream.generation = 1;
    stream.view[0] = stream.view[5] = stream.view[10] = stream.view[15] = 1.f;
    stream.projection[0] = kProjectionX;
    stream.projection[5] = kProjectionY;
    stream.projection[11] = 1.f;
    stream.projection[14] = -0.1f;
    stream.lights.assign(f.scene.lights, f.scene.lights + kLights);
    std::string error;
    CHECK(level_lighting::validate(stream, error));
}

// The records the shadow pass draws pass the module's own graph checks.
TEST(VkLocalLights, CasterGraphsAreLegal)
{
    const Fixture& f = fixture();
    vk_frame::Frame frame{};
    frame.meshes = &f.scene.mesh;
    frame.meshCount = 1;
    const vk_frame::Resident resident{1, 1, 16, 16, &f.scene.level};
    vk_frame::Result result{};
    vk_frame::detail::Checker checker{frame, resident, result};
    uint64_t casters = 0;
    for (const vk_frame::LocalVolume& volume : f.scene.volumes)
        CHECK(checker.graph(volume.graph, "local", casters));
    if (result.token[0])
        std::printf("    token %s\n", result.token);
}

TEST(VkLocalLights, ShadowLayers)
{
    const Fixture& f = fixture();
    for (uint32_t v = 0; v < kVolumes; ++v)
    {
        size_t covered = 0, unscored = 0;
        for (size_t i = 0; i < f.shadows[v].code.size(); ++i)
        {
            covered += f.shadows[v].code[i] != kClearCode;
            unscored += !f.shadows[v].scored[i];
        }
        std::printf("    volume %u: covered %zu, unscored %zu\n", v, covered, unscored);
        CHECK((v == 3) == (covered == 0));
        CHECK(unscored * 50 <= covered + 1);
    }
}

TEST(VkLocalLights, ExpectedImageAndPlantedFaults)
{
    const Fixture& f = fixture();
    const LightImage base = expectedLight(f.scene, f.shadows, Control::None, f.tolerance);
    CHECK_EQ(differing(base, base.rgb.data(), f.tolerance), 0u);
    size_t lit = 0, unscored = 0;
    for (size_t at = 0; at < base.scored.size(); ++at)
    {
        lit += base.rgb[at * 3] > 0.001f;
        unscored += !base.scored[at];
    }
    std::printf("    lit %zu, unscored %zu of %zu\n", lit, unscored, base.scored.size());
    CHECK(lit > base.scored.size() / 3);
    CHECK(unscored <= base.scored.size() * f.tolerance.maxUnscored);

    for (uint32_t c = 1; c < static_cast<uint32_t>(Control::Count); ++c)
    {
        const auto control = static_cast<Control>(c);
        uint32_t wrong = 0;
        if (shadowControl(control))
        {
            std::vector<ShadowLayer> planted;
            for (uint32_t v = 0; v < kVolumes; ++v)
            {
                planted.push_back(expectedShadow(f.scene, v, control, f.tolerance));
                wrong += differing(f.shadows[v], planted[v].code.data(), f.tolerance);
            }
        }
        else
        {
            const LightImage planted = expectedLight(f.scene, f.shadows, control, f.tolerance);
            wrong = differing(base, planted.rgb.data(), f.tolerance);
        }
        std::printf("    %s: %u wrong\n", name(control), wrong);
        CHECK(wrong >= f.tolerance.minControlPixels);
    }
}
