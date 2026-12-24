// Pass "equipment": game/equipment draws the fixture's HUD quads over a
// prefilled G-buffer; all four planes are compared with the CPU expectation of
// equipment_fixture.h. Each planted fault must be detected against the
// unchanged expectation.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "draw_common.h"
#include "equipment.h"
#include "equipment_fixture.h"
#include "prefill.h"
#include "textures.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace
{
using equipment_fixture::Control;
using equipment_fixture::kHeight;
using equipment_fixture::kPixels;
using equipment_fixture::kWidth;

offscreen::Outcome run(const offscreen::Device& device)
{
    equipment_fixture::Tolerance tolerance;
    if (!equipment_fixture::load(EQUIPMENT_TOLERANCE, tolerance))
        throw std::runtime_error("cannot read the tolerance file");
    equipment_fixture::Scene scene;
    equipment_fixture::build(scene);
    const equipment_fixture::Image want = equipment_fixture::expected(scene, tolerance);

    // Only the level sampler is used here (wrap, linear).
    // Textures hands out its sampler only when sealed, so it gets one unused texel.
    gamevk::Textures level(device.physical, device.device, device.queue, device.family, 1, {});
    {
        const uint8_t texel[4]{};
        level_texture::Image image;
        image.width = image.height = 1;
        image.format = level_texture::Format::RGBA8;
        image.mips = {{1, 1, texel, 4, 4}};
        level.upload(image);
        level.seal();
    }
    const gamevk::Target id(device.physical, device.device, VK_FORMAT_R32_UINT, kWidth, kHeight);
    const gamevk::Target albedo(device.physical, device.device, VK_FORMAT_R8G8B8A8_UNORM, kWidth, kHeight);
    const gamevk::Target position(device.physical, device.device, VK_FORMAT_R16G16B16A16_SFLOAT, kWidth, kHeight);
    const gamevk::Target depth(device.physical, device.device, VK_FORMAT_D32_SFLOAT, kWidth, kHeight);

    struct Planes
    {
        std::vector<uint8_t> id, albedo, position, depth;
        bool operator==(const Planes&) const = default;
    };
    // unnamed: one more image that no binding names, as Frame::images holds
    // for the frame's other users.
    const auto draw = [&](Control control, bool unnamed = false) {
        gamevk::EquipmentStyle style;
        if (control == Control::CullNone)
            style.cull = VK_CULL_MODE_NONE;
        if (control == Control::DepthLess)
            style.depth = VK_COMPARE_OP_LESS;
        if (control == Control::FullRange)
            style.maxDepth = 1.f;
        if (control == Control::HandsIds)
            style.idBase = 0xe0000000u;
        gamevk::EquipmentPass pass(device.physical, device.device, level.sampler(), style);
        gamevk::EquipmentInputs in;
        in.equipment = &scene.equipment;
        in.generation = equipment_fixture::kGeneration;
        in.handsProjection =
            control == Control::WorldProjection ? scene.worldProjection : scene.handsProjection;
        in.view = scene.view;
        in.images = scene.images;
        in.imageCount = equipment_fixture::kImages;
        std::vector<vk_game::DeferredModelImage> wider(scene.images, scene.images + equipment_fixture::kImages);
        if (unnamed)
        {
            wider.insert(wider.begin(), scene.images[0]);
            wider.front().name = "unnamed";
            wider.front().nameBytes = 7;
            // The bindings move with their images.
            for (auto& binding : scene.bindings)
                for (uint32_t& image : binding.images)
                    if (image != vk_game::deferredImageUnused)
                        ++image;
            in.images = wider.data();
            in.imageCount = static_cast<uint32_t>(wider.size());
        }

        constexpr raster_fixture::Rect all{0, 0, kWidth, kHeight};
        VkClearValue clearId{}, black{}, world{}, nearer{};
        clearId.color.uint32[0] = equipment_fixture::kClearId;
        world.depthStencil.depth = equipment_fixture::kWorldDepth;
        nearer.depthStencil.depth = 0.f;
        device.submit([&](VkCommandBuffer command) {
            const auto colorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            const auto depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            for (const gamevk::Target* target : {&id, &albedo, &position})
                target->transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
            depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, depthLayout);
            prefill::apply(command, id, {{all, clearId}});
            prefill::apply(command, albedo, {{all, black}});
            prefill::apply(command, position, {{all, black}});
            prefill::apply(command, depth, {{all, world}, {equipment_fixture::kNearRect, nearer}});
            for (const gamevk::Target* target : {&id, &albedo, &position})
                target->transition(command, colorLayout, colorLayout);
            depth.transition(command, depthLayout, depthLayout);
            pass.record(command, in, id, albedo, position, depth);
        });
        if (unnamed)
            for (auto& binding : scene.bindings)
                for (uint32_t& image : binding.images)
                    if (image != vk_game::deferredImageUnused)
                        --image;
        const auto colorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        return Planes{offscreen::readback(device, id, colorLayout), offscreen::readback(device, albedo, colorLayout),
            offscreen::readback(device, position, colorLayout),
            offscreen::readback(device, depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL)};
    };
    const auto pixels = [](const Planes& p) {
        std::vector<equipment_fixture::Pixel> out(kPixels);
        for (size_t i = 0; i < kPixels; ++i)
        {
            std::memcpy(&out[i].id, &p.id[i * 4], 4);
            std::memcpy(&out[i].ndc, &p.depth[i * 4], 4);
            for (int c = 0; c < 4; ++c)
            {
                out[i].albedo[c] = static_cast<float>(p.albedo[i * 4 + c]);
                uint16_t half;
                std::memcpy(&half, &p.position[i * 8 + c * 2], 2);
                out[i].position[c] = pass_common::fromHalf(half);
            }
        }
        return out;
    };

    const Planes first = draw(Control::None);
    const uint32_t wrong = equipment_fixture::differing(want, pixels(first), tolerance);
    std::printf("equipment: covered=%zu unscored=%zu wrong=%u\n", want.covered, want.unscored, wrong);
    bool passed = !wrong && want.unscored <= want.covered * tolerance.maxUnscored;
    for (uint32_t c = 1; c < static_cast<uint32_t>(Control::Count); ++c)
    {
        const Control control = static_cast<Control>(c);
        const uint32_t differ = equipment_fixture::differing(want, pixels(draw(control)), tolerance);
        const bool detected = differ >= tolerance.minControlPixels;
        std::printf("equipment: control %s wrong=%u %s\n", equipment_fixture::name(control), differ,
            detected ? "detected" : "MISSED");
        passed &= detected;
    }
    // Without the pass keeping only the named images, record() throws here.
    const bool extra = draw(Control::None, true) == first;
    std::printf("equipment: an unnamed image in the table %s\n", extra ? "changes nothing" : "CHANGES THE FRAME");
    passed &= extra;
    // The first frame again: the controls must not leave state behind.
    passed &= draw(Control::None) == first;

    uint64_t digest = offscreen::hash(first.id.data(), first.id.size());
    for (const std::vector<uint8_t>* plane : {&first.albedo, &first.position, &first.depth})
        digest = offscreen::hash(plane->data(), plane->size(), digest);
    offscreen::write(device, "id.r32ui", first.id.data(), first.id.size());
    offscreen::write(device, "albedo.rgba8", first.albedo.data(), first.albedo.size());
    offscreen::write(device, "position.rgba16f", first.position.data(), first.position.size());
    offscreen::write(device, "depth.d32f", first.depth.data(), first.depth.size());
    return {passed, digest};
}
}

HOST_PASS(equipment, run);
