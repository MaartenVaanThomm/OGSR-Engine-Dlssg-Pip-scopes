// Pass "phase_pp": phase_pp_fixture.h through game/phase_pp.cpp.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), worker D.
#include "host.h"

#include "display_image.h"
#include "phase_pp.h"
#include "phase_pp_fixture.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace fx = phase_pp_fixture;

namespace
{
enum class Fault
{
    None,
    NoHalfPixel, // base UVs without the half pixel
    SingleBase, // base1 = base0: no double vision
    SwappedColors,
    ClampedNoise
};

std::vector<uint8_t> draw(const offscreen::Device& device, Fault fault)
{
    const std::vector<uint8_t> sceneBytes = fx::scene(), noiseBytes = fx::noise();
    const pass_common::Image scene(device, VK_FORMAT_R8G8B8A8_UNORM, fx::kWidth, fx::kHeight, sceneBytes.data(),
        sceneBytes.size());
    const pass_common::Image noise(device, VK_FORMAT_R8G8B8A8_UNORM, fx::kTileW, fx::kTileH, noiseBytes.data(),
        noiseBytes.size());
    const gamevk::Target output(device.physical, device.device, VK_FORMAT_R8G8B8A8_UNORM, fx::kWidth, fx::kHeight);
    gamevk::PhasePp pass(device.physical, device.device, 0.f,
        fault == Fault::ClampedNoise ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_REPEAT);
    pass.prepare(scene.view(), noise.view());

    const fx::Uvs uv = fx::uvs();
    gamevk::PhasePpInputs inputs{fx::kColor, fx::kGray, {fx::kBrightness[0], fx::kBrightness[1], fx::kBrightness[2]},
        {}, {}, {}};
    std::memcpy(inputs.base0, uv.base0, sizeof(inputs.base0));
    std::memcpy(inputs.base1, uv.base1, sizeof(inputs.base1));
    std::memcpy(inputs.noise, uv.noise, sizeof(inputs.noise));
    if (fault == Fault::NoHalfPixel)
        for (float* base : {inputs.base0, inputs.base1})
            for (int i = 0; i < 4; ++i)
                base[i] -= .5f / (i % 2 ? fx::kHeight : fx::kWidth);
    if (fault == Fault::SingleBase)
        std::memcpy(inputs.base1, inputs.base0, sizeof(inputs.base1));
    if (fault == Fault::SwappedColors)
        std::swap(inputs.color, inputs.gray);

    device.submit([&](VkCommandBuffer command) {
        output.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        pass.record(command, inputs, output.view(), output.extent());
    });
    return offscreen::readback(device, output, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
}

offscreen::Outcome run(const offscreen::Device& device)
{
    offscreen::Outcome outcome{true, offscreen::hash(nullptr, 0)};
    const std::vector<uint8_t> want = fx::expected();
    const struct
    {
        const char* name;
        Fault fault;
    } cases[]{{"scored", Fault::None}, {"no_half_pixel", Fault::NoHalfPixel}, {"single_base", Fault::SingleBase},
        {"swapped_colors", Fault::SwappedColors}, {"clamped_noise", Fault::ClampedNoise}};
    for (const auto& c : cases)
    {
        const std::vector<uint8_t> got = draw(device, c.fault);
        uint32_t wrong = 0;
        for (size_t p = 0; p < size_t(fx::kWidth) * fx::kHeight; ++p)
        {
            bool bad = false;
            for (int i = 0; i < 4; ++i)
                bad |= std::abs(int(got[p * 4 + i]) - int(want[p * 4 + i])) > fx::kCodes;
            wrong += bad;
        }
        const bool ok = c.fault == Fault::None ? !wrong : wrong >= fx::kMinControlPixels;
        std::printf("phase_pp: %s wrong_pixels=%u %s\n", c.name, wrong, ok ? "ok" : "BAD");
        outcome.passed &= ok;
        outcome.digest = offscreen::hash(got.data(), got.size(), outcome.digest);
        offscreen::write(device, std::string(c.name) + ".rgba8", got.data(), got.size());
    }
    return outcome;
}
}

HOST_PASS(phase_pp, run);
