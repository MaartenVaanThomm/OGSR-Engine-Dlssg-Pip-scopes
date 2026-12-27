// Pass "wallmarks": game/wallmarks draws the fixture's marks over a prefilled
// albedo, depth and object id; the albedo is compared with the CPU expectation
// of wallmark_fixture.h. Each planted fault must be detected against the
// unchanged expectation.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "level_gpu.h"
#include "prefill.h"
#include "textures.h"
#include "wallmark_fixture.h"
#include "wallmarks.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace
{
using wallmark_fixture::Control;
using wallmark_fixture::kHeight;
using wallmark_fixture::kWidth;

offscreen::Outcome run(const offscreen::Device& device)
{
    wallmark_fixture::Tolerance tolerance;
    if (!wallmark_fixture::load(WALLMARKS_TOLERANCE, tolerance))
        throw std::runtime_error("cannot read the tolerance file");
    wallmark_fixture::Scene nominal;
    wallmark_fixture::build(nominal);
    const wallmark_fixture::Image want = wallmark_fixture::expected(nominal, tolerance);

    gamevk::Textures textures(
        device.physical, device.device, device.queue, device.family, wallmark_fixture::kImages, {});
    for (uint32_t id = 0; id < wallmark_fixture::kImages; ++id)
    {
        const raster_fixture::Texture texels = wallmark_fixture::texture(id);
        level_texture::Image image;
        image.id = id;
        image.width = image.height = texels.edge;
        image.format = level_texture::Format::RGBA8;
        image.mips = {{texels.edge, texels.edge, texels.texels.data(), texels.edge * 4,
            size_t{texels.edge} * texels.edge * 4}};
        textures.upload(image);
    }
    textures.seal();

    const gamevk::Target id(device.physical, device.device, VK_FORMAT_R32_UINT, kWidth, kHeight);
    const gamevk::Target albedo(device.physical, device.device, VK_FORMAT_R8G8B8A8_UNORM, kWidth, kHeight);
    const gamevk::Target depth(device.physical, device.device, VK_FORMAT_D32_SFLOAT, kWidth, kHeight);
    gamevk::WallmarkPass pass(device.physical, device.device, 0.f);

    const auto draw = [&](Control control) {
        wallmark_fixture::Scene scene;
        wallmark_fixture::build(scene, control);
        const gamevk::LevelGpu level(device.physical, device.device, device.queue, device.family, scene.level);
        gamevk::WallmarkInputs in;
        in.wallmarks = &scene.marks;
        in.level = &level;
        in.levelTextures = &textures;
        in.objectId = id.sampledView();
        if (control == Control::CullNone)
            in.cull = VK_CULL_MODE_NONE;
        in.pinnedNormal = control == Control::PinnedNormal;

        constexpr raster_fixture::Rect all{0, 0, kWidth, kHeight};
        VkClearValue covered{}, empty{}, colour{}, receiver{}, occluder{}, split{};
        covered.color.uint32[0] = 7;
        for (int c = 0; c < 4; ++c)
            colour.color.float32[c] = static_cast<float>(wallmark_fixture::kAlbedo[c]) / 255.f;
        receiver.depthStencil.depth = raster_fixture::ndcDepth(wallmark_fixture::kReceiverZ);
        occluder.depthStencil.depth = control == Control::NoOccluder
            ? receiver.depthStencil.depth
            : raster_fixture::ndcDepth(wallmark_fixture::kOccluderZ);
        split.depthStencil.depth = wallmark_fixture::splitDepth(scene.marks);
        if (control == Control::NoBackground)
            empty = covered;
        device.submit([&](VkCommandBuffer command) {
            id.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            albedo.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
            prefill::apply(command, id, {{all, covered}, {wallmark_fixture::kBackground, empty}});
            prefill::apply(command, albedo, {{all, colour}});
            prefill::apply(command, depth, {{all, receiver}, {wallmark_fixture::kOccluder, occluder},
                {wallmark_fixture::kSplit, split}});
            id.transition(command, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            albedo.transition(
                command, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            depth.transition(command, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
            pass.record(command, in, albedo, depth);
        });
        return offscreen::readback(device, albedo, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    };

    const std::vector<uint8_t> first = draw(Control::None);
    const uint32_t wrong = wallmark_fixture::differing(want, first, tolerance);
    std::printf("wallmarks: changed=%zu unscored=%zu wrong=%u\n", want.changed, want.unscored, wrong);
    bool passed = !wrong && want.unscored <= want.changed * tolerance.maxUnscored;
    for (uint32_t c = 1; c < static_cast<uint32_t>(Control::Count); ++c)
    {
        const Control control = static_cast<Control>(c);
        const uint32_t differ = wallmark_fixture::differing(want, draw(control), tolerance);
        const bool detected = differ >= tolerance.minControlPixels;
        std::printf("wallmarks: control %s wrong=%u %s\n", wallmark_fixture::name(control), differ,
            detected ? "detected" : "MISSED");
        passed &= detected;
    }
    // The first frame again: the controls must not leave state behind.
    passed &= draw(Control::None) == first;
    offscreen::write(device, "albedo.rgba8", first.data(), first.size());
    offscreen::write(device, "expected.rgba8", want.albedo.data(), want.albedo.size());
    return {passed, offscreen::hash(first.data(), first.size())};
}
}

HOST_PASS(wallmarks, run);
