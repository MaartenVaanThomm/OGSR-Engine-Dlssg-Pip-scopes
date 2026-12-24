// Pass "grass_distant": game/grass draws LOD quads and mipmapped grass with LOAD
// over a prefilled G-buffer; all four planes are compared with the CPU
// expectation of grass_distant_fixture.h. Each planted fault must be detected
// against the unchanged expectation.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "grass.h"
#include "grass_distant_fixture.h"
#include "prefill.h"
#include "textures.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace
{
namespace fx = grass_distant_fixture;
using fx::Control;
using fx::kHeight;
using fx::kWidth;

// Every level of one image, or level 0 only.
void upload(gamevk::Textures& textures, uint32_t id, uint32_t image, bool mips)
{
    std::vector<raster_fixture::Texture> levels;
    for (uint32_t level = 0; level < (mips ? fx::kLevels : 1u); ++level)
        levels.push_back(fx::mip(image, level));
    level_texture::Image out{id, fx::kEdge, fx::kEdge, level_texture::Format::RGBA8, {}};
    for (const raster_fixture::Texture& t : levels)
        out.mips.push_back({t.edge, t.edge, t.texels.data(), t.edge * 4, size_t{t.edge} * t.edge * 4});
    textures.upload(out);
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
    fx::Tolerance tolerance;
    if (!fx::load(GRASS_DISTANT_TOLERANCE, tolerance))
        throw std::runtime_error("cannot read the tolerance file");
    const fx::Image want = fx::expected(tolerance);

    const gamevk::Target id(device.physical, device.device, VK_FORMAT_R32_UINT, kWidth, kHeight);
    const gamevk::Target albedo(device.physical, device.device, VK_FORMAT_R8G8B8A8_UNORM, kWidth, kHeight);
    const gamevk::Target position(device.physical, device.device, VK_FORMAT_R16G16B16A16_SFLOAT, kWidth, kHeight);
    const gamevk::Target depth(device.physical, device.device, VK_FORMAT_D32_SFLOAT, kWidth, kHeight);

    const auto draw = [&](Control control, uint32_t anisotropy = 1, bool floor = false) {
        fx::Scene scene;
        fx::build(scene, control);
        if (floor)
            fx::floorScene(scene);
        const float bias = control == Control::NoBias ? 0.f : fx::kBias;
        // The level set holds the grass flow map; no batch waves, so any image does.
        gamevk::Textures level(device.physical, device.device, device.queue, device.family, 1, {});
        upload(level, 0, 0, false);
        level.seal();
        gamevk::Textures images(
            device.physical, device.device, device.queue, device.family, fx::kImages, {anisotropy, bias});
        for (uint32_t i = 0; i < fx::kImages; ++i)
            upload(images, i, i, control != Control::NoMips);
        images.seal();
        gamevk::GrassPass pass(device.physical, device.device, bias);

        gamevk::GrassInputs in;
        in.meadow = &scene.meadow;
        in.wind = &scene.wind;
        in.view = scene.view;
        in.projection = scene.projection;
        in.viewProjection = scene.projection; // view is identity
        in.meshes = scene.meshes;
        in.meshCount = 3;
        in.levelTextures = &level;
        in.frameImages = &images;
        if (control == Control::LodCullNone)
            in.lodCull = VK_CULL_MODE_NONE;

        constexpr auto colorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        constexpr auto depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        constexpr raster_fixture::Rect all{0, 0, kWidth, kHeight};
        VkClearValue below{}, colour{}, surface{}, behind{}, nearer{};
        below.color.uint32[0] = fx::kBelowId;
        for (int c = 0; c < 4; ++c)
        {
            colour.color.float32[c] = static_cast<float>(fx::kBelowAlbedo[c]) / 255.f;
            surface.color.float32[c] = fx::kBelowPosition[c];
        }
        behind.depthStencil.depth = raster_fixture::ndcDepth(fx::kBelowPosition[2]);
        nearer.depthStencil.depth = raster_fixture::ndcDepth(0.5f);
        device.submit([&](VkCommandBuffer command) {
            for (const gamevk::Target* t : {&id, &albedo, &position})
                t->transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
            depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, depthLayout);
            prefill::apply(command, id, {{all, below}});
            prefill::apply(command, albedo, {{all, colour}});
            prefill::apply(command, position, {{all, surface}});
            prefill::apply(command, depth, {{all, behind}, {fx::kNear, nearer}});
            for (const gamevk::Target* t : {&id, &albedo, &position})
                t->transition(command, colorLayout, colorLayout);
            depth.transition(command, depthLayout, depthLayout);
            pass.record(command, in, {&id, &albedo, &position, &depth},
                control == Control::Clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD);
        });
        grass_fixture::Planes out;
        out.id = plane<uint32_t>(device, id, colorLayout);
        out.albedo = plane<uint8_t>(device, albedo, colorLayout);
        out.position = plane<uint16_t>(device, position, colorLayout);
        out.depth = plane<float>(device, depth, depthLayout);
        return out;
    };
    const auto digest = [](const grass_fixture::Planes& p) {
        uint64_t h = offscreen::hash(p.id.data(), p.id.size() * 4);
        h = offscreen::hash(p.albedo.data(), p.albedo.size(), h);
        h = offscreen::hash(p.position.data(), p.position.size() * 2, h);
        return offscreen::hash(p.depth.data(), p.depth.size() * 4, h);
    };

    const grass_fixture::Planes first = draw(Control::None);
    const uint32_t wrong = fx::differing(want.g, first, tolerance);
    std::printf("grass_distant: lod=%zu grass=%zu below=%zu unscored=%zu wrong=%u\n", want.lod, want.grass,
        want.below, want.g.unscored, wrong);
    bool passed = !wrong && want.g.unscored <= want.g.covered * tolerance.maxUnscored;
    for (uint32_t c = 1; c < static_cast<uint32_t>(Control::Count); ++c)
    {
        const Control control = static_cast<Control>(c);
        const uint32_t differ = fx::differing(want.g, draw(control), tolerance);
        const bool detected = differ >= tolerance.minControlPixels;
        std::printf("grass_distant: control %s wrong=%u %s\n", fx::name(control), differ,
            detected ? "detected" : "MISSED");
        passed &= detected;
    }
    const uint32_t unresolved = fx::unresolvedLod(want.g, first);
    std::printf("grass_distant: unresolved lod pixels=%u\n", unresolved);
    passed &= !unresolved;
    // The same oblique surface at anisotropy 1 and 16 must differ.
    const grass_fixture::Planes flat = draw(Control::None, 1, true);
    const grass_fixture::Planes sharp = draw(Control::None, 16, true);
    uint32_t surface = 0, filtered = 0;
    for (size_t at = 0; at < fx::kPixels; ++at)
    {
        if (flat.id[at] != fx::kGrassFloorId)
            continue;
        ++surface;
        bool differs = false;
        for (int k = 0; k < 4; ++k)
            differs |= std::abs(int{flat.albedo[at * 4 + k]} - int{sharp.albedo[at * 4 + k]}) >
                tolerance.albedoCodes;
        filtered += differs;
    }
    std::printf("grass_distant: aniso 1 vs 16 surface=%u differ=%u\n", surface, filtered);
    passed &= filtered >= tolerance.minControlPixels;
    // The first frame again: the controls must not leave state behind.
    passed &= digest(draw(Control::None)) == digest(first);

    offscreen::write(device, "id.r32ui", first.id.data(), first.id.size() * 4);
    offscreen::write(device, "albedo.rgba8", first.albedo.data(), first.albedo.size());
    offscreen::write(device, "position.rgba16f", first.position.data(), first.position.size() * 2);
    offscreen::write(device, "depth.r32f", first.depth.data(), first.depth.size() * 4);
    return {passed, digest(first)};
}
}

HOST_PASS(grass_distant, run);
