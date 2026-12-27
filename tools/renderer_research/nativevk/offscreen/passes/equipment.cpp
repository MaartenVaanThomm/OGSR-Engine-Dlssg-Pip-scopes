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

    // A progressive (PM) part whose slide window is not the first one: window 0
    // is the same quad wound backwards (culled), the window at index 6 is the
    // quad. The frame must be the first one; drawing from index 0 is the control.
    // Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
    uint16_t windowed[equipment_fixture::kDraws][12];
    for (uint32_t i = 0; i < equipment_fixture::kDraws; ++i)
    {
        for (uint32_t k = 0; k < 6; ++k)
        {
            windowed[i][6 + k] = scene.indices[i][k];
            windowed[i][k] = scene.indices[i][k % 3 ? k - k % 3 + 3 - k % 3 : k];
        }
        scene.draws[i].indices = windowed[i];
        scene.draws[i].indexCount = 12;
        scene.draws[i].words[8] = 6;
    }
    const bool window = draw(Control::None) == first;
    for (vk_game::SkinDraw& d : scene.draws)
        d.words[8] = 0;
    // Quad 4 is culled as built, so its backwards window 0 shows: still wrong.
    const uint32_t atZero = equipment_fixture::differing(want, pixels(draw(Control::None)), tolerance);
    const bool caught = atZero >= tolerance.minControlPixels;
    std::printf("equipment: PM window at 6 %s; control window 0 wrong=%u %s\n", window ? "matches" : "DIFFERS",
        atZero, caught ? "detected" : "MISSED");
    passed &= window && caught;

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

namespace
{
// Pass "equipment_hud": the two-bone HUD materials (plain OGSR weapons).
// Planted faults change the input only; the expectation stays.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
offscreen::Outcome runHud(const offscreen::Device& device)
{
    equipment_fixture::Tolerance tolerance;
    if (!equipment_fixture::load(EQUIPMENT_TOLERANCE, tolerance))
        throw std::runtime_error("cannot read the tolerance file");
    enum class Plant { None, SecondJoint, SwappedWeights, DefGloss };
    equipment_fixture::Scene nominal;
    equipment_fixture::build(nominal, equipment_fixture::Set::Hud);
    const equipment_fixture::Image want = equipment_fixture::expected(nominal, tolerance);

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

    // The HUD alpha cutout (deffer_base_hud_aref_flat.ps): the Aref quad's texture
    // has alpha 0 on its left half, over a coloured albedo that must survive there.
    const auto cut = [](equipment_fixture::Scene& scene) {
        constexpr uint32_t edge = 16;
        scene.texels[6].clear();
        for (uint32_t i = 0; i < edge * edge; ++i)
            scene.texels[6].insert(
                scene.texels[6].end(), {20, 50, 240, static_cast<uint8_t>(i % edge < edge / 2 ? 0 : 255)});
        equipment_fixture::image(scene, 6, edge);
    };
    constexpr uint8_t kBack[4]{64, 128, 191, 255};

    const auto draw = [&](Plant plant, bool cutout = false, bool noClip = false) {
        equipment_fixture::Scene scene;
        equipment_fixture::build(scene, equipment_fixture::Set::Hud);
        if (cutout)
            cut(scene);
        if (noClip)
            for (auto& binding : scene.bindings)
                binding.alphaRef = 0.f;
        for (auto& quad : scene.vertices)
            for (auto& v : quad)
            {
                if (!v.joints[1])
                    continue;
                if (plant == Plant::SecondJoint)
                    v.joints[1] = 0;
                if (plant == Plant::SwappedWeights)
                    std::swap(v.weights[0], v.weights[1]);
            }
        gamevk::EquipmentStyle style;
        style.hudFlatDefGloss = plant == Plant::DefGloss;
        gamevk::EquipmentPass pass(device.physical, device.device, level.sampler(), style);
        gamevk::EquipmentInputs in;
        in.equipment = &scene.equipment;
        in.generation = equipment_fixture::kGeneration;
        in.handsProjection = scene.handsProjection;
        in.view = scene.view;
        in.images = scene.images;
        in.imageCount = equipment_fixture::kImages;

        constexpr raster_fixture::Rect all{0, 0, kWidth, kHeight};
        VkClearValue clearId{}, black{}, world{}, nearer{};
        clearId.color.uint32[0] = equipment_fixture::kClearId;
        if (cutout)
            for (int c = 0; c < 4; ++c)
                black.color.float32[c] = kBack[c] / 255.f;
        world.depthStencil.depth = equipment_fixture::kWorldDepth;
        nearer.depthStencil.depth = 0.f;
        const auto colorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        const auto depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        device.submit([&](VkCommandBuffer command) {
            for (const gamevk::Target* target : {&id, &albedo, &position})
                target->transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
            depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, depthLayout);
            prefill::apply(command, id, {{all, clearId}});
            prefill::apply(command, albedo, {{all, black}});
            prefill::apply(command, position, {{all, VkClearValue{}}});
            prefill::apply(command, depth, {{all, world}, {equipment_fixture::kNearRect, nearer}});
            for (const gamevk::Target* target : {&id, &albedo, &position})
                target->transition(command, colorLayout, colorLayout);
            depth.transition(command, depthLayout, depthLayout);
            pass.record(command, in, id, albedo, position, depth);
        });
        const std::vector<uint8_t> ids = offscreen::readback(device, id, colorLayout),
                                   colors = offscreen::readback(device, albedo, colorLayout),
                                   positions = offscreen::readback(device, position, colorLayout),
                                   depths = offscreen::readback(device, depth, depthLayout);
        std::vector<equipment_fixture::Pixel> out(kPixels);
        for (size_t i = 0; i < kPixels; ++i)
        {
            std::memcpy(&out[i].id, &ids[i * 4], 4);
            std::memcpy(&out[i].ndc, &depths[i * 4], 4);
            for (int c = 0; c < 4; ++c)
            {
                out[i].albedo[c] = static_cast<float>(colors[i * 4 + c]);
                uint16_t half;
                std::memcpy(&half, &positions[i * 8 + c * 2], 2);
                out[i].position[c] = pass_common::fromHalf(half);
            }
        }
        return out;
    };
    // The albedo tolerance (2 codes) equals def_gloss, so dry HUD gloss is also
    // held exactly: 0 is representable.
    const auto glossy = [&](const std::vector<equipment_fixture::Pixel>& got) {
        uint32_t wrong = 0;
        for (size_t at = 0; at < kPixels; ++at)
        {
            const uint32_t i = want.pixels[at].id - equipment_fixture::kIdBase;
            if (want.scored[at] && i < equipment_fixture::kDraws &&
                equipment_fixture::kHudQuads[i].mode == level_model_surface::Mode::HudFlat)
                wrong += got[at].albedo[3] != 0.f;
        }
        return wrong;
    };

    const std::vector<equipment_fixture::Pixel> first = draw(Plant::None);
    const uint32_t wrong = equipment_fixture::differing(want, first, tolerance);
    const uint32_t shine = glossy(first);
    std::printf("equipment_hud: covered=%zu unscored=%zu wrong=%u glossy=%u\n", want.covered, want.unscored,
        wrong, shine);
    bool passed = !wrong && !shine && want.unscored <= want.covered * tolerance.maxUnscored;
    for (const Plant plant : {Plant::SecondJoint, Plant::SwappedWeights, Plant::DefGloss})
    {
        const std::vector<equipment_fixture::Pixel> got = draw(plant);
        const uint32_t differ = equipment_fixture::differing(want, got, tolerance);
        const uint32_t lit = glossy(got);
        const bool detected = (plant == Plant::DefGloss ? lit : differ) >= tolerance.minControlPixels;
        std::printf("equipment_hud: control %s wrong=%u glossy=%u %s\n",
            plant == Plant::SecondJoint ? "second_joint"
                : plant == Plant::SwappedWeights ? "swapped_weights"
                                                 : "def_gloss",
            differ, lit, detected ? "detected" : "MISSED");
        passed &= detected;
    }
    // Not part of the digest. The control removes the clip (alphaRef 0 in the
    // input, the expectation unchanged).
    {
        equipment_fixture::Scene scene;
        equipment_fixture::build(scene, equipment_fixture::Set::Hud);
        cut(scene);
        equipment_fixture::Image holed = equipment_fixture::expected(scene, tolerance);
        for (equipment_fixture::Pixel& pixel : holed.pixels)
            if (pixel.id == equipment_fixture::kClearId)
                for (int c = 0; c < 4; ++c)
                    pixel.albedo[c] = kBack[c];
        uint32_t cutPixels = 0; // scored pixels the uncut texture would cover
        for (size_t at = 0; at < kPixels; ++at)
            cutPixels += holed.scored[at] && holed.pixels[at].id == equipment_fixture::kClearId &&
                want.pixels[at].id != equipment_fixture::kClearId;
        const uint32_t holedWrong = equipment_fixture::differing(holed, draw(Plant::None, true), tolerance);
        const uint32_t unclipped = equipment_fixture::differing(holed, draw(Plant::None, true, true), tolerance);
        const bool ok = !holedWrong && cutPixels >= tolerance.minControlPixels &&
            unclipped >= tolerance.minControlPixels;
        std::printf("equipment_hud: alpha cutout pixels=%u wrong=%u control no_clip wrong=%u %s\n", cutPixels,
            holedWrong, unclipped, ok ? "ok" : "BAD");
        passed &= ok;
    }
    uint64_t digest = offscreen::hash(first.data(), first.size() * sizeof(first[0]));
    return {passed, digest};
}
}

HOST_PASS(equipment_hud, runHud);
