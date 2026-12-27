// Pass "forward": game/forward draws the fixture's water, vert, base_lplanes and
// SelfLight draws over a prefilled scene colour and depth; the colour is
// compared with the CPU expectation of forward_fixture.h, with and without
// rain. Each planted fault must be detected against the unchanged expectation.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "forward.h"
#include "forward_cube.h"
#include "forward_fixture.h"
#include "level_gpu.h"
#include "mip_chain.h"
#include "prefill.h"
#include "textures.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace
{
namespace fx = forward_fixture;
using fx::Control;
using fx::kHeight;
using fx::kWidth;

void upload(gamevk::Textures& textures, uint32_t first, uint32_t count)
{
    for (uint32_t id = 0; id < count; ++id)
    {
        const raster_fixture::Texture t = fx::pattern(first + id);
        level_texture::Image image{id, t.edge, t.edge, level_texture::Format::RGBA8, {}};
        image.mips.push_back({t.edge, t.edge, t.texels.data(), t.edge * 4, size_t{t.edge} * t.edge * 4});
        textures.upload(image);
    }
    textures.seal();
}

offscreen::Outcome run(const offscreen::Device& device)
{
    fx::Tolerance tolerance;
    if (!fx::load(FORWARD_TOLERANCE, tolerance))
        throw std::runtime_error("cannot read the tolerance file");

    gamevk::Textures level(device.physical, device.device, device.queue, device.family, 1, {});
    upload(level, 0, 1);
    gamevk::Textures images(device.physical, device.device, device.queue, device.family, fx::kFrameImages, {});
    upload(images, 1, fx::kFrameImages);
    const Cube sky0(device, 0), sky1(device, 1);

    const auto target = [&](VkFormat format) {
        return gamevk::Target(device.physical, device.device, format, kWidth, kHeight);
    };
    constexpr VkFormat half = VK_FORMAT_R16G16B16A16_SFLOAT;
    const gamevk::Target color = target(half), position = target(half), accum = target(half), scene = target(half),
                         depth = target(VK_FORMAT_D32_SFLOAT);
    gamevk::ForwardPass pass(device.physical, device.device, 0.f);

    // turn: added to the fixture's sky rotation.
    gamevk::ForwardPass* drawPass = &pass;
    const gamevk::Textures* drawImages = &images;
    const auto draw = [&](Control control, bool rain, float turn = 0.f) {
        fx::Scene s;
        fx::build(s, control, rain);
        s.forward.skyRotation += turn;
        const gamevk::LevelGpu geometry(device.physical, device.device, device.queue, device.family, s.level);
        gamevk::ForwardInputs in;
        in.forward = &s.forward;
        in.level = &geometry;
        in.levelTextures = &level;
        in.frameImages = drawImages;
        in.view = s.view;
        in.projection = s.projection;
        in.atmosphere = &s.atmosphere;
        in.time = s.time;
        in.rain = s.rain;
        in.skyBlend = s.skyBlend;
        in.position = position.sampledView();
        in.accum = accum.sampledView();
        in.scene = scene.sampledView();
        in.sky[0] = sky0.view;
        in.sky[1] = sky1.view;
        if (control == Control::CullNone)
            in.cull = VK_CULL_MODE_NONE;
        if (control == Control::DepthAlways)
            in.depthCompare = VK_COMPARE_OP_ALWAYS;

        constexpr auto colorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        constexpr auto depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        device.submit([&](VkCommandBuffer command) {
            const auto bands = [&](const gamevk::Target& t, const std::vector<fx::Band>& values) {
                t.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
                for (const fx::Band& b : values)
                {
                    VkClearValue value{};
                    std::memcpy(value.color.float32, b.value, sizeof(b.value));
                    prefill::apply(command, t, {{b.rect, value}});
                    t.transition(command, colorLayout, colorLayout);
                }
                t.transition(command, colorLayout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            };
            bands(position, fx::positionBands());
            bands(accum, fx::accumBands());
            bands(scene, fx::sceneBands());

            constexpr raster_fixture::Rect all{0, 0, kWidth, kHeight};
            VkClearValue background{}, world{}, nearer{};
            std::memcpy(background.color.float32, fx::kColor, sizeof(fx::kColor));
            world.depthStencil.depth = 1.f;
            nearer.depthStencil.depth = fx::kOccluderDepth;
            color.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
            depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, depthLayout);
            prefill::apply(command, color, {{all, background}});
            prefill::apply(command, depth, {{all, world}, {fx::kOccluder, nearer}});
            color.transition(command, colorLayout, colorLayout);
            depth.transition(command, depthLayout, depthLayout);
            drawPass->record(command, in, color, depth);
        });
        return std::pair{offscreen::readback(device, color, colorLayout),
            offscreen::readback(device, depth, depthLayout)};
    };
    const auto values = [](const std::vector<uint8_t>& bytes) {
        std::vector<std::array<float, 4>> out(bytes.size() / 8);
        for (size_t i = 0; i < out.size(); ++i)
            for (int c = 0; c < 4; ++c)
            {
                uint16_t h;
                std::memcpy(&h, &bytes[i * 8 + c * 2], 2);
                out[i][c] = raster_fixture::halfToFloat(h);
            }
        return out;
    };

    bool passed = true;
    uint64_t digest = 0;
    const auto score = [&](const char* label, bool rain) {
        fx::Scene s;
        fx::build(s, Control::None, rain);
        fx::Image want = fx::expected(s, tolerance);
        const auto first = draw(Control::None, rain);
        const uint32_t wrong = fx::differing(want, values(first.first), tolerance);
        std::printf("forward: %s covered=%zu unscored=%zu wrong=%u water=%zu vertex=%zu plane=%zu\n", label,
            want.covered, want.unscored, wrong, want.water, want.vertex, want.plane);
        passed &= !wrong && want.unscored <= want.covered * tolerance.maxUnscored;
        digest ^= offscreen::hash(first.first.data(), first.first.size());
        offscreen::write(device, std::string(label) + ".rgba16f", first.first.data(), first.first.size());
        offscreen::write(device, std::string(label) + "_expected.rgba32f", want.colour.data(),
            want.colour.size() * sizeof(want.colour[0]));
        return std::pair{std::move(want), first};
    };
    score("dry", false);
    const auto [want, first] = score("rain", true);
    for (uint32_t c = 1; c < static_cast<uint32_t>(Control::Count); ++c)
    {
        const Control control = static_cast<Control>(c);
        const uint32_t differ = fx::differing(want, values(draw(control, true).first), tolerance);
        const bool detected = differ >= tolerance.minControlPixels;
        std::printf("forward: control %s wrong=%u %s\n", fx::name(control), differ, detected ? "detected" : "MISSED");
        passed &= detected;
    }
    // The sky rotation, which only water's sky reflection reads: half a turn
    // must change the water, and the turned picture must be the CPU's turned
    // picture. The correct rotation is the "rain" score above.
    {
        constexpr float kHalfTurn = 3.14159265f;
        constexpr uint32_t kMinPixels = 500;
        const auto turned = values(draw(Control::None, true, kHalfTurn).first);
        fx::Scene s;
        fx::build(s);
        s.forward.skyRotation += kHalfTurn;
        const uint32_t differ = fx::differing(want, turned, tolerance);
        const uint32_t wrong = fx::differing(fx::expected(s, tolerance), turned, tolerance);
        std::printf("forward: sky rotation turned by 180 degrees: differs=%u %s, against its expectation wrong=%u\n",
            differ, differ >= kMinPixels ? "detected" : "MISSED", wrong);
        passed &= differ >= kMinPixels && !wrong;
    }
    // The first frame again, depth included: nothing is written to it and the
    // controls leave no state behind.
    const auto again = draw(Control::None, true);
    passed &= again == first;
    for (uint32_t y = 0; y < kHeight; ++y)
        for (uint32_t x = 0; x < kWidth; ++x)
        {
            float d;
            std::memcpy(&d, &again.second[(size_t{y} * kWidth + x) * 4], 4);
            passed &= d == (fx::kOccluder.contains(x, y) ? fx::kOccluderDepth : 1.f);
        }
    // r__tf_mipbias reaches smp_linear (noise and rain): noise and rain with coloured
    // further levels under the device's largest bias must give the picture of textures
    // that hold that colour at every level under no bias. Not part of the digest.
    {
        const auto chains = [&](gamevk::Textures& textures, bool otherEverywhere) {
            for (uint32_t id = 0; id < fx::kFrameImages; ++id)
            {
                const raster_fixture::Texture t = fx::pattern(1 + id);
                std::vector<uint8_t> level0(t.texels.begin(), t.texels.end());
                const bool linear = id == 1 || id == 2; // noise, rain
                if (linear && otherEverywhere)
                    for (size_t i = 0; i < level0.size(); ++i)
                        level0[i] = mip_chain::kOther[i % 4];
                if (linear)
                    mip_chain::upload(textures, id, t.edge, level0);
                else
                {
                    level_texture::Image image{id, t.edge, t.edge, level_texture::Format::RGBA8, {}};
                    image.mips.push_back({t.edge, t.edge, level0.data(), t.edge * 4ull, level0.size()});
                    textures.upload(image);
                }
            }
            textures.seal();
        };
        gamevk::Textures chained(device.physical, device.device, device.queue, device.family, fx::kFrameImages, {});
        chains(chained, false);
        gamevk::Textures flat(device.physical, device.device, device.queue, device.family, fx::kFrameImages, {});
        chains(flat, true);
        gamevk::ForwardPass biased(device.physical, device.device, mip_chain::deviceBias(device.physical));
        drawImages = &flat;
        const auto reference = draw(Control::None, true);
        drawImages = &chained;
        drawPass = &biased;
        const auto got = draw(Control::None, true);
        const uint32_t differ = fx::differing(want, values(reference.first), tolerance);
        const bool ok = got.first == reference.first && differ >= tolerance.minControlPixels;
        std::printf("forward: mip_bias biased picture %s the last-level one, which differs from the plain one in %u "
                    "pixels %s\n", got.first == reference.first ? "equals" : "DIFFERS FROM", differ, ok ? "ok" : "BAD");
        passed &= ok;
    }
    return {passed, digest};
}
}

HOST_PASS(forward, run);
