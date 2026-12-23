// Pass "sun_shadow": game/sun_shadow draws the fixture's three cascades; the
// depth is compared with the CPU expectation of sun_shadow_fixture.h, never
// with the pass's own output. Negative controls change the frame and must be
// detected against the unchanged expectation.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "level_gpu.h"
#include "sun_shadow.h"
#include "sun_shadow_fixture.h"
#include "textures.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

namespace
{
using sun_fixture::Control;
using Depth = std::array<std::vector<uint8_t>, 3>;

void upload(gamevk::Textures& textures, const std::vector<sun_fixture::Texture>& images)
{
    constexpr uint32_t edge = sun_fixture::kTextureEdge;
    for (uint32_t id = 0; id < images.size(); ++id)
    {
        level_texture::Image image;
        image.id = id;
        image.width = image.height = edge;
        image.format = level_texture::Format::RGBA8;
        image.mips = {{edge, edge, images[id].texels.data(), edge * 4, size_t(edge) * edge * 4}};
        textures.upload(image);
    }
    textures.seal();
}

struct Harness
{
    const offscreen::Device& device;
    gamevk::Textures level, images;
    gamevk::SunShadowPass pass;

    explicit Harness(const offscreen::Device& d)
        : device(d), level(d.physical, d.device, d.queue, d.family, 2, {}),
          images(d.physical, d.device, d.queue, d.family, 1, {}), pass(d.physical, d.device)
    {
        upload(level, {sun_fixture::alphaTexture(), sun_fixture::wavesTexture()});
        upload(images, {sun_fixture::alphaTexture()});
    }

    Depth render(Control control)
    {
        sun_fixture::Scene scene;
        sun_fixture::build(scene, control);
        const gamevk::LevelGpu geometry(device.physical, device.device, device.queue, device.family, scene.level);

        // The pass requires records the module would accept.
        const vk_game::DeferredModelImage frameImages[1]{};
        vk_frame::Frame frame{};
        frame.meshes = scene.meshes.data();
        frame.meshCount = static_cast<uint32_t>(scene.meshes.size());
        frame.images = frameImages;
        frame.imageCount = 1;
        const vk_frame::Resident resident{1, 2, 16, 16, &geometry.resident()};
        vk_frame::Result result{};
        vk_frame::detail::Checker checker{frame, resident, result};
        uint64_t casters = 0;
        for (const vk_frame::CasterGraph& graph : scene.sun.cascades)
            if (!checker.graph(graph, "sun", casters))
                throw std::runtime_error(std::string("fixture rejected: ") + result.token);

        const gamevk::SunCasters inputs{&scene.sun, &scene.wind, scene.meshes.data(), frame.meshCount, &geometry,
            &level, &images, scene.twoSidedStatic};
        device.submit([&](VkCommandBuffer command) { pass.record(command, inputs); });
        Depth depth;
        for (uint32_t c = 0; c < 3; ++c)
            depth[c] = offscreen::readback(device, pass.cascade(c), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
        return depth;
    }
};

std::vector<uint32_t> codes(const std::vector<uint8_t>& bytes)
{
    std::vector<uint32_t> out(bytes.size() / 4);
    std::memcpy(out.data(), bytes.data(), out.size() * 4);
    for (uint32_t& value : out)
        value &= 0xFFFFFFu;
    return out;
}

// Per caster kind: unscored share, largest error over scored pixels, and tree
// pixels that needed more than the non-tree allowance.
void report(uint32_t cascade, const sun_fixture::Expected& expected, const std::vector<uint32_t>& measured)
{
    constexpr uint32_t kinds = static_cast<uint32_t>(sun_fixture::Kind::Count);
    struct Stats
    {
        uint32_t pixels = 0, unscored = 0, maxError = 0, overBase = 0, wrong = 0;
    } stats[kinds + 1];
    for (size_t i = 0; i < measured.size(); ++i)
    {
        const uint8_t kind = expected.kind[i];
        const bool background = kind == sun_fixture::kNoKind;
        Stats& s = stats[background ? kinds : kind];
        ++s.pixels;
        if (!expected.scored[i])
        {
            ++s.unscored;
            continue;
        }
        const auto error = static_cast<uint32_t>(std::abs(int64_t(measured[i]) - int64_t(expected.code[i])));
        s.maxError = std::max(s.maxError, error);
        s.overBase += !background && error > expected.base[i];
        s.wrong += error > (background ? 0u : expected.allowed[i]);
    }
    for (uint32_t k = 0; k <= kinds; ++k)
    {
        const Stats& s = stats[k];
        std::printf("sun_shadow: cascade %u %-13s pixels=%u unscored=%.3f%% max_error=%u over_base=%u wrong=%u\n",
            cascade, k == kinds ? "background" : sun_fixture::name(static_cast<sun_fixture::Kind>(k)), s.pixels,
            s.pixels ? 100.0 * s.unscored / s.pixels : 0.0, s.maxError, s.overBase, s.wrong);
    }
}

offscreen::Outcome run(const offscreen::Device& device)
{
    sun_fixture::Tolerance tolerance;
    if (!sun_fixture::load(SUN_SHADOW_TOLERANCE, tolerance))
        throw std::runtime_error("cannot read " SUN_SHADOW_TOLERANCE);
    sun_fixture::Scene scene;
    sun_fixture::build(scene, Control::None);
    std::array<sun_fixture::Expected, 3> expected;
    for (uint32_t c = 0; c < 3; ++c)
        expected[c] = sun_fixture::expect(scene, c, tolerance);

    Harness harness(device);
    offscreen::Outcome outcome{true, offscreen::hash(nullptr, 0)};
    const Depth depth = harness.render(Control::None);
    for (uint32_t c = 0; c < 3; ++c)
    {
        const std::vector<uint32_t> measured = codes(depth[c]);
        if (measured.size() != expected[c].code.size())
            throw std::runtime_error("cascade size differs");
        report(c, expected[c], measured);
        const uint32_t wrong = sun_fixture::wrongPixels(expected[c], measured.data());
        const bool enough = expected[c].unscored < tolerance.maxUnscored * expected[c].covered;
        std::printf("sun_shadow: cascade %u edge=%u covered=%u unscored=%u wrong=%u\n", c, expected[c].edge,
            expected[c].covered, expected[c].unscored, wrong);
        outcome.passed &= !wrong && enough;
        outcome.digest = offscreen::hash(depth[c].data(), depth[c].size(), outcome.digest);
        offscreen::write(device, "cascade" + std::to_string(c) + ".raw", depth[c].data(), depth[c].size());
    }

    const bool repeated = harness.render(Control::None) == depth;
    std::printf("sun_shadow: second render %s\n", repeated ? "byte-equal" : "DIFFERS");
    outcome.passed &= repeated;

    for (uint32_t i = 1; i < static_cast<uint32_t>(Control::Count); ++i)
    {
        const auto control = static_cast<Control>(i);
        const Depth changed = harness.render(control);
        uint32_t wrong[3];
        bool detected = true;
        for (uint32_t c = 0; c < 3; ++c)
        {
            wrong[c] = sun_fixture::wrongPixels(expected[c], codes(changed[c]).data());
            detected &= wrong[c] >= tolerance.minControlPixels;
        }
        std::printf("sun_shadow: control %-20s wrong=%u,%u,%u %s\n", sun_fixture::name(control), wrong[0], wrong[1],
            wrong[2], detected ? "detected" : "MISSED");
        outcome.passed &= detected;
    }
    return outcome;
}
}

HOST_PASS(sun_shadow, run);
