// Pass "local_lights": game/local_lights accumulates the fixture's five lights
// over a synthetic G-buffer, with shadow layers and cookies; the RGBA16F result
// is compared with the CPU expectation of local_fixture.h, never with the
// pass's own output. The shadow layers are the CPU expectation too, so this
// pass scores the accumulation only. Negative controls change what the pass is
// given and must be detected against the unchanged expectation.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "local_harness.h"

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

    offscreen::write(device, "accum.rgba16f", bytes.data(), bytes.size());
    offscreen::write(device, "expected.rgb32f", expected.rgb.data(), expected.rgb.size() * 4);
    return {passed, offscreen::hash(bytes.data(), bytes.size())};
}
}

HOST_PASS(local_lights, run);
