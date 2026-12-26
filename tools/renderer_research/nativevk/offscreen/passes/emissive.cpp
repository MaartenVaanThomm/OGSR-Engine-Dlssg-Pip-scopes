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

namespace
{
// Pass "emissive_hud": one world lamp and one HUD emissive draw over it. The HUD
// draw is the last hudCount: near depth range, so the occluder does not hide it,
// and the HUD projection (here the view's after a shift in x).
offscreen::Outcome runHud(const offscreen::Device& device)
{
    emissive_fixture::Tolerance tolerance;
    if (!emissive_fixture::load(EMISSIVE_TOLERANCE, tolerance))
        throw std::runtime_error("cannot read the tolerance file");
    enum class Plant { None, FullDepth, WorldMatrix };
    constexpr float kShift = 0.5f;
    // placed: the HUD quad where it has to show, for the CPU expectation.
    // Otherwise its world is kShift short of that and hud, the HUD projection,
    // makes up the difference.
    const auto build = [](emissive_fixture::Scene& s, float* hudProjection, bool placed) {
        emissive_fixture::build(s);
        s.draws[1] = s.draws[0];
        s.draws[1].mode = static_cast<uint32_t>(level_emissive::Mode::Emissive);
        vk_frame::ModelDraw& hud = s.draws[1].model;
        const float world[16]{8, 0, 0, 0, 0, 7, 0, 0, 0, 0, 1, 0, placed ? kShift : 0.f, 0,
            emissive_fixture::kReceiverZ, 1};
        std::copy(std::begin(world), std::end(world), hud.world);
        std::copy(std::begin(world), std::end(world), hud.objectWorld);
        std::copy(std::begin(s.viewProjection), std::end(s.viewProjection), hudProjection);
        for (int c = 0; c < 4; ++c)
            hudProjection[12 + c] += kShift * s.viewProjection[c];
        const float* projection = placed ? s.viewProjection : hudProjection;
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
            {
                hud.wvp[r * 4 + c] = 0.f;
                for (int k = 0; k < 4; ++k)
                    hud.wvp[r * 4 + c] += world[r * 4 + k] * projection[k * 4 + c];
            }
        hud.ordinal = 1;
        s.emissive = {s.draws, 2, emissive_fixture::kAffects, 1, 0};
    };
    emissive_fixture::Scene nominal;
    float unusedProjection[16];
    build(nominal, unusedProjection, true);
    // The world draw stays clear of the occluder, and the HUD draw passes it.
    const emissive_fixture::Image want =
        emissive_fixture::expected(nominal, tolerance, emissive_fixture::Control::NoOccluder);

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

    const auto draw = [&](Plant plant) {
        emissive_fixture::Scene scene;
        float hudProjection[16];
        build(scene, hudProjection, false);
        gamevk::EmissiveInputs in;
        in.emissive = &scene.emissive;
        in.viewProjection = scene.viewProjection;
        in.meshes = scene.meshes;
        in.meshCount = 2;
        in.frameImages = &images;
        // The fault draws the HUD quad with the world's projection.
        in.hudViewProjection = plant == Plant::WorldMatrix ? scene.viewProjection : hudProjection;
        if (plant == Plant::FullDepth)
            in.hudDepth = 1.f;
        constexpr raster_fixture::Rect all{0, 0, kWidth, kHeight};
        VkClearValue colour{}, receiver{}, occluder{};
        std::memcpy(colour.color.float32, emissive_fixture::kAccum, sizeof(emissive_fixture::kAccum));
        receiver.depthStencil.depth =
            raster_fixture::ndcDepth(emissive_fixture::kReceiverZ) + emissive_fixture::kDepthMargin;
        occluder.depthStencil.depth = raster_fixture::ndcDepth(emissive_fixture::kOccluderZ);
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
    const auto differing = [&](const std::vector<uint8_t>& bytes) {
        std::vector<float> values(bytes.size() / 2);
        for (size_t i = 0; i < values.size(); ++i)
        {
            uint16_t h;
            std::memcpy(&h, &bytes[i * 2], 2);
            values[i] = raster_fixture::halfToFloat(h);
        }
        return emissive_fixture::differing(want, values, tolerance);
    };

    const std::vector<uint8_t> first = draw(Plant::None);
    const uint32_t wrong = differing(first);
    std::printf("emissive_hud: covered=%zu unscored=%zu wrong=%u\n", want.covered, want.unscored, wrong);
    bool passed = !wrong && want.unscored <= want.covered * tolerance.maxUnscored;
    for (const Plant plant : {Plant::FullDepth, Plant::WorldMatrix})
    {
        const uint32_t differ = differing(draw(plant));
        const bool detected = differ >= tolerance.minControlPixels;
        std::printf("emissive_hud: control %s wrong=%u %s\n",
            plant == Plant::FullDepth ? "full_depth_range" : "world_matrix", differ, detected ? "detected" : "MISSED");
        passed &= detected;
    }
    passed &= draw(Plant::None) == first;
    offscreen::write(device, "accum.rgba16f", first.data(), first.size());
    return {passed, offscreen::hash(first.data(), first.size())};
}
}

HOST_PASS(emissive_hud, runHud);

namespace
{
// Pass "emissive_tip": the cigarette tip's flat modes on rigid and one-bone
// meshes, the last draw as a HUD draw, into the accumulator and into the RGBA8
// bloom target (cleared to zero). No frame images are bound.
offscreen::Outcome runTip(const offscreen::Device& device)
{
    emissive_fixture::Tolerance tolerance;
    if (!emissive_fixture::load(EMISSIVE_TOLERANCE, tolerance))
        throw std::runtime_error("cannot read the tolerance file");
    enum class Plant { None, WrongColour, Skipped };
    const auto build = [](emissive_fixture::Scene& s, Plant plant) {
        emissive_fixture::build(s);
        const uint32_t modes[4]{3, 4, 4, 3}; // rigid red, one-bone low, rigid low, rigid red (HUD)
        for (uint32_t i = 0; i < 4; ++i)
        {
            s.draws[i].mode = plant == Plant::WrongColour ? 7u - modes[i] : modes[i];
            s.draws[i].image = vk_frame::unused;
        }
        s.draws[2].model.firstIndex = 0;
        s.emissive = {s.draws, 4, emissive_fixture::kAffects, 1, 0};
        if (plant == Plant::Skipped)
            s.emissive = {s.draws + 1, 3, emissive_fixture::kAffects, 1, 0};
    };
    emissive_fixture::Scene nominal;
    build(nominal, Plant::None);
    const emissive_fixture::Image want = emissive_fixture::expected(nominal, tolerance);
    // The bloom target: the same draws over zero, clamped to one.
    emissive_fixture::Image bloom = want;
    for (size_t at = 0; at < bloom.accum.size() / 4; ++at)
    {
        const bool covered = !std::equal(std::begin(emissive_fixture::kAccum), std::end(emissive_fixture::kAccum),
            &want.accum[at * 4]);
        for (int c = 0; c < 4; ++c)
            bloom.accum[at * 4 + c] = covered && c < 3 ? std::min(want.accum[at * 4 + c], 1.f) : 0.f;
    }

    const gamevk::Target accum(device.physical, device.device, VK_FORMAT_R16G16B16A16_SFLOAT, kWidth, kHeight);
    const gamevk::Target byte(device.physical, device.device, VK_FORMAT_R8G8B8A8_UNORM, kWidth, kHeight);
    const gamevk::Target depth(device.physical, device.device, VK_FORMAT_D32_SFLOAT, kWidth, kHeight);
    gamevk::EmissivePass accumPass(device.physical, device.device);
    gamevk::EmissivePass bytePass(device.physical, device.device, VK_FORMAT_R8G8B8A8_UNORM);

    const auto draw = [&](Plant plant, bool toByte) {
        emissive_fixture::Scene scene;
        build(scene, plant);
        gamevk::EmissiveInputs in;
        in.emissive = &scene.emissive;
        in.viewProjection = scene.viewProjection;
        in.hudViewProjection = scene.viewProjection;
        in.meshes = scene.meshes;
        in.meshCount = 2;
        const gamevk::Target& target = toByte ? byte : accum;
        constexpr raster_fixture::Rect all{0, 0, kWidth, kHeight};
        VkClearValue colour{}, receiver{}, occluder{};
        if (!toByte)
            std::memcpy(colour.color.float32, emissive_fixture::kAccum, sizeof(emissive_fixture::kAccum));
        receiver.depthStencil.depth =
            raster_fixture::ndcDepth(emissive_fixture::kReceiverZ) + emissive_fixture::kDepthMargin;
        occluder.depthStencil.depth = raster_fixture::ndcDepth(emissive_fixture::kOccluderZ);
        device.submit([&](VkCommandBuffer command) {
            target.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
            prefill::apply(command, target, {{all, colour}});
            prefill::apply(command, depth, {{all, receiver}, {emissive_fixture::kOccluder, occluder}});
            target.transition(
                command, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            depth.transition(command, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
            (toByte ? bytePass : accumPass).record(command, in, target, depth);
        });
        return offscreen::readback(device, target, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    };
    const auto differing = [&](const std::vector<uint8_t>& bytes, bool fromByte) {
        std::vector<float> values(fromByte ? bytes.size() : bytes.size() / 2);
        for (size_t i = 0; i < values.size(); ++i)
        {
            if (fromByte)
            {
                values[i] = bytes[i] / 255.f;
                continue;
            }
            uint16_t h;
            std::memcpy(&h, &bytes[i * 2], 2);
            values[i] = raster_fixture::halfToFloat(h);
        }
        return emissive_fixture::differing(fromByte ? bloom : want, values, tolerance);
    };

    const std::vector<uint8_t> first = draw(Plant::None, false), target = draw(Plant::None, true);
    const uint32_t wrong = differing(first, false), wrongByte = differing(target, true);
    std::printf("emissive_tip: covered=%zu unscored=%zu wrong=%u bloom_wrong=%u\n", want.covered, want.unscored,
        wrong, wrongByte);
    bool passed = !wrong && !wrongByte && want.unscored <= want.covered * tolerance.maxUnscored;
    for (const Plant plant : {Plant::WrongColour, Plant::Skipped})
    {
        const uint32_t differ = differing(draw(plant, false), false), differByte = differing(draw(plant, true), true);
        const bool detected = differ >= tolerance.minControlPixels && differByte >= tolerance.minControlPixels;
        std::printf("emissive_tip: control %s wrong=%u bloom_wrong=%u %s\n",
            plant == Plant::WrongColour ? "wrong_colour" : "item_skipped", differ, differByte,
            detected ? "detected" : "MISSED");
        passed &= detected;
    }
    offscreen::write(device, "accum.rgba16f", first.data(), first.size());
    offscreen::write(device, "bloom.rgba8", target.data(), target.size());
    return {passed, offscreen::hash(target.data(), target.size(), offscreen::hash(first.data(), first.size()))};
}
}

HOST_PASS(emissive_tip, runTip);

namespace
{
// Pass "emissive_skin2": an emissive draw and a lamp draw on two-bone meshes,
// weights 0.25/0.75 and 0/1. Planted faults change the input only.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
offscreen::Outcome runSkin2(const offscreen::Device& device)
{
    emissive_fixture::Tolerance tolerance;
    if (!emissive_fixture::load(EMISSIVE_TOLERANCE, tolerance))
        throw std::runtime_error("cannot read the tolerance file");
    enum class Plant { None, SecondJoint, SwappedWeights };
    const auto build = [](emissive_fixture::Scene& s, Plant plant) {
        emissive_fixture::build(s);
        for (uint32_t m = 0; m < 2; ++m)
        {
            s.meshes[m].influences = 2;
            s.meshes[m].maxJoint = 1;
            for (auto& v : s.vertices[m])
            {
                v.joints[0] = 0, v.joints[1] = 1;
                v.weights[0] = m ? 0.25f : 0.f, v.weights[1] = m ? 0.75f : 1.f;
                if (plant == Plant::SecondJoint)
                    v.joints[1] = 0;
                if (plant == Plant::SwappedWeights)
                    std::swap(v.weights[0], v.weights[1]);
            }
        }
        for (uint32_t i = 0; i < 2; ++i)
        {
            s.draws[i].model.boneCount = emissive_fixture::kBones;
            s.draws[i].model.palette = s.palette;
        }
        s.emissive = {s.draws, 2, emissive_fixture::kAffects};
    };
    emissive_fixture::Scene nominal;
    build(nominal, Plant::None);
    const emissive_fixture::Image want =
        emissive_fixture::expected(nominal, tolerance, emissive_fixture::Control::NoOccluder);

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

    const auto draw = [&](Plant plant) {
        emissive_fixture::Scene scene;
        build(scene, plant);
        gamevk::EmissiveInputs in;
        in.emissive = &scene.emissive;
        in.viewProjection = scene.viewProjection;
        in.meshes = scene.meshes;
        in.meshCount = 2;
        in.frameImages = &images;
        constexpr raster_fixture::Rect all{0, 0, kWidth, kHeight};
        VkClearValue colour{}, receiver{};
        std::memcpy(colour.color.float32, emissive_fixture::kAccum, sizeof(emissive_fixture::kAccum));
        receiver.depthStencil.depth =
            raster_fixture::ndcDepth(emissive_fixture::kReceiverZ) + emissive_fixture::kDepthMargin;
        device.submit([&](VkCommandBuffer command) {
            accum.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
            prefill::apply(command, accum, {{all, colour}});
            prefill::apply(command, depth, {{all, receiver}});
            accum.transition(
                command, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            depth.transition(command, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
            pass.record(command, in, accum, depth);
        });
        return offscreen::readback(device, accum, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    };
    const auto differing = [&](const std::vector<uint8_t>& bytes) {
        std::vector<float> values(bytes.size() / 2);
        for (size_t i = 0; i < values.size(); ++i)
        {
            uint16_t h;
            std::memcpy(&h, &bytes[i * 2], 2);
            values[i] = raster_fixture::halfToFloat(h);
        }
        return emissive_fixture::differing(want, values, tolerance);
    };

    const std::vector<uint8_t> first = draw(Plant::None);
    const uint32_t wrong = differing(first);
    std::printf("emissive_skin2: covered=%zu unscored=%zu wrong=%u\n", want.covered, want.unscored, wrong);
    bool passed = !wrong && want.unscored <= want.covered * tolerance.maxUnscored;
    for (const Plant plant : {Plant::SecondJoint, Plant::SwappedWeights})
    {
        const uint32_t differ = differing(draw(plant));
        const bool detected = differ >= tolerance.minControlPixels;
        std::printf("emissive_skin2: control %s wrong=%u %s\n",
            plant == Plant::SecondJoint ? "second_joint" : "swapped_weights", differ,
            detected ? "detected" : "MISSED");
        passed &= detected;
    }
    return {passed, offscreen::hash(first.data(), first.size())};
}
}

HOST_PASS(emissive_skin2, runSkin2);
