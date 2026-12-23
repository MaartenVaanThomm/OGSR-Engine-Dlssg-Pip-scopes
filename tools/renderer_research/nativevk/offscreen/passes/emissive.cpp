// Pass "emissive": game/emissive draws the fixture's lamp and emissive draws over
// a prefilled accumulator and depth; the accumulator is compared with the CPU
// expectation of emissive_fixture.h. Each planted fault must be detected against
// the unchanged expectation.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "emissive.h"
#include "emissive_fixture.h"
#include "prefill.h"
#include "textures.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace
{
using emissive_fixture::Control;
using emissive_fixture::kHeight;
using emissive_fixture::kWidth;

offscreen::Outcome run(const offscreen::Device& device)
{
    emissive_fixture::Tolerance tolerance;
    if (!emissive_fixture::load(EMISSIVE_TOLERANCE, tolerance))
        throw std::runtime_error("cannot read the tolerance file");
    emissive_fixture::Scene nominal;
    emissive_fixture::build(nominal);
    const emissive_fixture::Image want = emissive_fixture::expected(nominal, tolerance);

    gamevk::Textures images(
        device.physical, device.device, device.queue, device.family, emissive_fixture::kImages, {});
    {
        const raster_fixture::Texture texels = emissive_fixture::texture();
        level_texture::Image image;
        image.width = image.height = texels.edge;
        image.format = level_texture::Format::RGBA8;
        image.mips = {{texels.edge, texels.edge, texels.texels.data(), texels.edge * 4,
            size_t{texels.edge} * texels.edge * 4}};
        images.upload(image);
        images.seal();
    }
    const gamevk::Target accum(device.physical, device.device, VK_FORMAT_R16G16B16A16_SFLOAT, kWidth, kHeight);
    const gamevk::Target depth(device.physical, device.device, VK_FORMAT_D32_SFLOAT, kWidth, kHeight);
    gamevk::EmissivePass pass(device.physical, device.device);

    const auto draw = [&](Control control) {
        emissive_fixture::Scene scene;
        emissive_fixture::build(scene, control);
        gamevk::EmissiveInputs in;
        in.emissive = &scene.emissive;
        in.viewProjection = scene.viewProjection;
        in.meshes = scene.meshes;
        in.meshCount = 2;
        in.frameImages = &images;
        if (control == Control::CullNone)
            in.cull = VK_CULL_MODE_NONE;

        constexpr raster_fixture::Rect all{0, 0, kWidth, kHeight};
        VkClearValue colour{}, receiver{}, occluder{};
        std::memcpy(colour.color.float32, emissive_fixture::kAccum, sizeof(emissive_fixture::kAccum));
        receiver.depthStencil.depth =
            raster_fixture::ndcDepth(emissive_fixture::kReceiverZ) + emissive_fixture::kDepthMargin;
        occluder.depthStencil.depth = control == Control::NoOccluder
            ? receiver.depthStencil.depth
            : raster_fixture::ndcDepth(emissive_fixture::kOccluderZ);
        device.submit([&](VkCommandBuffer command) {
            accum.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
            prefill::apply(command, accum, {{all, colour}});
            prefill::apply(command, depth, {{all, receiver}, {emissive_fixture::kOccluder, occluder}});
            accum.transition(
                command, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            depth.transition(command, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
            pass.record(command, in, accum, depth);
        });
        return offscreen::readback(device, accum, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    };
    const auto values = [](const std::vector<uint8_t>& bytes) {
        std::vector<float> out(bytes.size() / 2);
        for (size_t i = 0; i < out.size(); ++i)
        {
            uint16_t h;
            std::memcpy(&h, &bytes[i * 2], 2);
            out[i] = raster_fixture::halfToFloat(h);
        }
        return out;
    };

    const std::vector<uint8_t> first = draw(Control::None);
    const uint32_t wrong = emissive_fixture::differing(want, values(first), tolerance);
    std::printf("emissive: covered=%zu unscored=%zu wrong=%u\n", want.covered, want.unscored, wrong);
    bool passed = !wrong && want.unscored <= want.covered * tolerance.maxUnscored;
    for (uint32_t c = 1; c < static_cast<uint32_t>(Control::Count); ++c)
    {
        const Control control = static_cast<Control>(c);
        const uint32_t differ = emissive_fixture::differing(want, values(draw(control)), tolerance);
        const bool detected = differ >= tolerance.minControlPixels;
        std::printf("emissive: control %s wrong=%u %s\n", emissive_fixture::name(control), differ,
            detected ? "detected" : "MISSED");
        passed &= detected;
    }
    // The first frame again: the controls must not leave state behind.
    passed &= draw(Control::None) == first;
    offscreen::write(device, "accum.rgba16f", first.data(), first.size());
    offscreen::write(device, "expected.rgba32f", want.accum.data(), want.accum.size() * 4);
    return {passed, offscreen::hash(first.data(), first.size())};
}
}

HOST_PASS(emissive, run);
