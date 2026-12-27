// Pass "grass": game/grass draws the synthetic frame of grass_fixture.h into an
// id, albedo, position and depth target; all four are compared with the CPU
// expectation. Each planted fault changes the drawn inputs or the cull mode and
// must be detected against the unchanged expectation.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "grass.h"
#include "grass_fixture.h"
#include "textures.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace
{
using grass_fixture::Control;
using grass_fixture::kHeight;
using grass_fixture::kWidth;

void upload(gamevk::Textures& textures, uint32_t id, const grass_fixture::Texture& texels)
{
    const uint32_t edge = texels.edge;
    level_texture::Image image;
    image.id = id;
    image.width = image.height = edge;
    image.format = level_texture::Format::RGBA8;
    image.mips = {{edge, edge, texels.texels.data(), edge * 4, size_t{edge} * edge * 4}};
    textures.upload(image);
}

template <class T>
std::vector<T> plane(const offscreen::Device& device, const gamevk::Target& target, VkImageLayout layout)
{
    const std::vector<uint8_t> bytes = offscreen::readback(device, target, layout);
    std::vector<T> out(bytes.size() / sizeof(T));
    std::memcpy(out.data(), bytes.data(), bytes.size());
    return out;
}

offscreen::Outcome run(const offscreen::Device& device)
{
    grass_fixture::Tolerance tolerance;
    if (!grass_fixture::load(GRASS_TOLERANCE, tolerance))
        throw std::runtime_error("cannot read the tolerance file");
    grass_fixture::Scene nominal;
    grass_fixture::build(nominal);
    const grass_fixture::Image want = grass_fixture::expected(nominal, tolerance, false);

    gamevk::Textures level(device.physical, device.device, device.queue, device.family, 1, {});
    upload(level, grass_fixture::kFlowImage, grass_fixture::flowTexture());
    level.seal();
    gamevk::Textures images(device.physical, device.device, device.queue, device.family, grass_fixture::kBatches, {});
    for (uint32_t i = 0; i < grass_fixture::kBatches; ++i)
        upload(images, i, grass_fixture::baseTexture(i));
    images.seal();

    const gamevk::Target id(device.physical, device.device, VK_FORMAT_R32_UINT, kWidth, kHeight);
    const gamevk::Target albedo(device.physical, device.device, VK_FORMAT_R8G8B8A8_UNORM, kWidth, kHeight);
    const gamevk::Target position(device.physical, device.device, VK_FORMAT_R16G16B16A16_SFLOAT, kWidth, kHeight);
    const gamevk::Target depth(device.physical, device.device, VK_FORMAT_D32_SFLOAT, kWidth, kHeight);
    gamevk::GrassPass pass(device.physical, device.device, 0.f);

    const auto draw = [&](Control control) {
        grass_fixture::Scene scene;
        grass_fixture::build(scene, control);
        gamevk::GrassInputs in;
        in.meadow = &scene.meadow;
        in.wind = &scene.wind;
        in.view = scene.view;
        in.projection = scene.projection;
        in.viewProjection = scene.projection; // view is identity
        in.meshes = scene.meshes;
        in.meshCount = grass_fixture::kBatches;
        in.levelTextures = &level;
        in.frameImages = &images;
        if (control == Control::BackCull)
            in.cull = VK_CULL_MODE_BACK_BIT;
        device.submit([&](VkCommandBuffer command) {
            for (const gamevk::Target* t : {&id, &albedo, &position})
                t->transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
            pass.record(command, in, {&id, &albedo, &position, &depth}, VK_ATTACHMENT_LOAD_OP_CLEAR);
        });
        grass_fixture::Planes out;
        out.id = plane<uint32_t>(device, id, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        out.albedo = plane<uint8_t>(device, albedo, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        out.position = plane<uint16_t>(device, position, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        out.depth = plane<float>(device, depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        return out;
    };
    const auto digest = [](const grass_fixture::Planes& p) {
        uint64_t h = offscreen::hash(p.id.data(), p.id.size() * 4);
        h = offscreen::hash(p.albedo.data(), p.albedo.size(), h);
        h = offscreen::hash(p.position.data(), p.position.size() * 2, h);
        return offscreen::hash(p.depth.data(), p.depth.size() * 4, h);
    };

    const grass_fixture::Planes first = draw(Control::None);
    const uint32_t wrong = grass_fixture::differing(want, first, tolerance);
    std::printf("grass: covered=%zu unscored=%zu wrong=%u\n", want.covered, want.unscored, wrong);
    bool passed = !wrong && want.unscored <= want.covered * tolerance.maxUnscored;

    for (uint32_t c = 1; c < static_cast<uint32_t>(Control::Count); ++c)
    {
        const Control control = static_cast<Control>(c);
        const uint32_t differ = grass_fixture::differing(want, draw(control), tolerance);
        const bool detected = differ >= tolerance.minControlPixels;
        std::printf("grass: control %s wrong=%u %s\n", grass_fixture::name(control), differ,
            detected ? "detected" : "MISSED");
        passed &= detected;
    }
    // The first frame again: the controls must not leave state behind.
    passed &= digest(draw(Control::None)) == digest(first);

    offscreen::write(device, "id.r32ui", first.id.data(), first.id.size() * 4);
    offscreen::write(device, "albedo.rgba8", first.albedo.data(), first.albedo.size());
    offscreen::write(device, "position.rgba16f", first.position.data(), first.position.size() * 2);
    offscreen::write(device, "depth.r32f", first.depth.data(), first.depth.size() * 4);
    return {passed, digest(first)};
}
}

HOST_PASS(grass, run);
