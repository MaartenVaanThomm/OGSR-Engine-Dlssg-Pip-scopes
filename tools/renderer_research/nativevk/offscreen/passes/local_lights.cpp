// Pass "local_lights": game/local_lights accumulates the fixture's five lights
// over a synthetic G-buffer, with shadow layers and cookies; the RGBA16F result
// is compared with the CPU expectation of local_fixture.h, never with the
// pass's own output. The shadow layers are the CPU expectation too, so this
// pass scores the accumulation only. Negative controls change what the pass is
// given and must be detected against the unchanged expectation.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "emissive.h"
#include "emissive_fixture.h"
#include "light_stage.h"
#include "local_harness.h"
#include "prefill.h"

#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace
{
using namespace local_harness;

offscreen::Outcome run(const offscreen::Device& device)
{
    local_fixture::Tolerance tolerance;
    if (!local_fixture::load(LOCAL_LIGHTS_TOLERANCE, tolerance))
        throw std::runtime_error("cannot read the tolerance file");
    local_fixture::Scene scene;
    local_fixture::build(scene);
    std::vector<local_fixture::ShadowLayer> layers;
    for (uint32_t v = 0; v < local_fixture::kVolumes; ++v)
        layers.push_back(local_fixture::expectedShadow(scene, v, Control::None, tolerance));
    const local_fixture::LightImage expected =
        local_fixture::expectedLight(scene, layers, Control::None, tolerance);

    Harness harness(device);
    harness.uploadShadows(layers);
    const std::vector<uint8_t> bytes = harness.render(Control::None);
    const std::vector<float> measured = rgb(bytes);

    size_t unscored = 0, background = 0;
    double worst = 0;
    for (size_t at = 0; at < kPixels; ++at)
    {
        if (!expected.scored[at])
        {
            ++unscored;
            continue;
        }
        background += !local_fixture::objectId(static_cast<uint32_t>(at % kWidth));
        for (size_t c = 0; c < 3; ++c)
        {
            const double want = expected.rgb[at * 3 + c];
            const double limit = tolerance.absolute + tolerance.relative * want + expected.slack[at * 3 + c];
            worst = std::max(worst, std::abs(measured[at * 3 + c] - want) / limit);
        }
    }
    const uint32_t wrong = local_fixture::differing(expected, measured.data(), tolerance);
    const bool scored = unscored <= kPixels * tolerance.maxUnscored;
    std::printf("local_lights: pixels=%zu unscored=%zu background=%zu wrong=%u worst_of_limit=%.2f\n", kPixels,
        unscored, background, wrong, worst);
    bool passed = !wrong && scored;

    for (const Control control : {Control::NoLocalShadows, Control::RowMatrices, Control::SwapCookie,
             Control::ReversedTriangle})
    {
        const std::vector<float> planted = rgb(harness.render(control));
        const uint32_t differ = local_fixture::differing(expected, planted.data(), tolerance);
        bool detected = differ >= tolerance.minControlPixels;
        if (control == Control::ReversedTriangle) // culled: every channel keeps the clear
            detected &= std::all_of(planted.begin(), planted.end(), [](float v) { return v == 0.f; });
        std::printf("local_lights: control %s wrong=%u %s\n", local_fixture::name(control), differ,
            detected ? "detected" : "MISSED");
        passed &= detected;
    }
    // The first frame again: the controls must not leave state behind.
    passed &= harness.render(Control::None) == bytes;

    // T03, not part of the digest: game/light_stage with a real emissive draw and
    // the local lights added after it. The accumulator alpha (the self-lit
    // strength) must stay what the emissive draw wrote, and pixels no light
    // reaches must stay untouched. No shadows: the stage would redraw the maps.
    {
        emissive_fixture::Scene lamps;
        emissive_fixture::build(lamps);
        const gamevk::Target depth(device.physical, device.device, VK_FORMAT_D32_SFLOAT, kWidth, kHeight);
        gamevk::EmissivePass emissive(device.physical, device.device);
        gamevk::LightStage stage(device.physical, device.device);
        const auto staged = [&](bool lights, bool draws) {
            VkImage result{};
            const gamevk::Target* accum = nullptr;
            harness.render(
                Control::None,
                [&](gamevk::LocalLightInputs& in) {
                    in.local = nullptr;
                    if (!lights)
                        in.lightCount = 0;
                },
                [&](VkCommandBuffer command, const gamevk::LocalLightInputs& in) {
                    result = stage.record(command, {}, in, {kWidth, kHeight},
                        [&](VkCommandBuffer cmd, const gamevk::Target& target) {
                            accum = &target;
                            if (!draws)
                                return;
                            gamevk::EmissiveInputs draw;
                            draw.emissive = &lamps.emissive;
                            draw.viewProjection = lamps.viewProjection;
                            draw.meshes = lamps.meshes;
                            draw.meshCount = 2;
                            draw.frameImages = &harness.cookies;
                            VkClearValue receiver{};
                            receiver.depthStencil.depth = raster_fixture::ndcDepth(emissive_fixture::kReceiverZ) +
                                emissive_fixture::kDepthMargin;
                            const auto layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
                            depth.transition(cmd, VK_IMAGE_LAYOUT_UNDEFINED, layout);
                            prefill::apply(cmd, depth, {{{0, 0, kWidth, kHeight}, receiver}});
                            depth.transition(cmd, layout, layout);
                            emissive.record(cmd, draw, target, depth);
                        });
                });
            if (!accum || accum->image() != result)
                throw std::runtime_error("light stage: accumulator");
            return offscreen::readback(device, *accum, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        };
        const std::vector<uint8_t> drawn = staged(false, true), lit = staged(true, false), both = staged(true, true);
        uint32_t wrongSum = 0, wrongAlpha = 0, touched = 0, selfLit = 0, overlap = 0;
        for (size_t at = 0; at < kPixels; ++at)
        {
            uint16_t d[4], l[4], b[4];
            std::memcpy(d, &drawn[at * 8], 8);
            std::memcpy(l, &lit[at * 8], 8);
            std::memcpy(b, &both[at * 8], 8);
            const bool reached = l[0] || l[1] || l[2];
            const bool glowing = d[3] != 0;
            selfLit += glowing;
            overlap += glowing && reached;
            wrongAlpha += b[3] != d[3] || l[3] != 0;
            if (!reached)
            {
                touched += std::memcmp(b, d, 8) != 0;
                continue;
            }
            for (int ch = 0; ch < 3; ++ch)
            {
                const float want = fromHalf(d[ch]) + fromHalf(l[ch]);
                if (!(std::abs(fromHalf(b[ch]) - want) <= tolerance.absolute + tolerance.relative * want))
                {
                    ++wrongSum;
                    break;
                }
            }
        }
        const bool ok = !wrongSum && !wrongAlpha && !touched && selfLit >= tolerance.minControlPixels &&
            overlap >= tolerance.minControlPixels;
        std::printf("local_lights: after emissive wrong_sum=%u wrong_alpha=%u untouched_changed=%u self_lit=%u "
                    "lit_self_lit=%u %s\n",
            wrongSum, wrongAlpha, touched, selfLit, overlap, ok ? "ok" : "BAD");
        passed &= ok;
    }

    offscreen::write(device, "accum.rgba16f", bytes.data(), bytes.size());
    offscreen::write(device, "expected.rgb32f", expected.rgb.data(), expected.rgb.size() * 4);
    return {passed, offscreen::hash(bytes.data(), bytes.size())};
}
}

HOST_PASS(local_lights, run);
