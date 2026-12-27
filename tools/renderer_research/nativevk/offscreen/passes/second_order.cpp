// Pass "second_order": game/second_order over one scene with forward draws, an
// additive and a sorted particle over the whole screen, two transparent models
// and a distortion list. The expectation is the single passes, each checked by
// its own pass, called here in R4's order; the result must equal it byte for
// byte. Without the sections the scene must stay byte for byte, the planted
// order (blended before forward) must differ, and so must each section alone
// and one wrong field of each.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "distortion.h"
#include "forward.h"
#include "forward_cube.h"
#include "interleave_fixture.h"
#include "level_gpu.h"
#include "n7_spv.h"
#include "particle_spv.h"
#include "particles.h"
#include "prefill.h"
#include "second_order.h"
#include "textures.h"
#include "transparent.h"

#include <cstdio>
#include <cstring>

namespace
{
namespace fx = forward_fixture;
namespace mix = interleave_fixture;
namespace glass = glass_fixture;
using fx::kHeight;
using fx::kWidth;

constexpr VkFormat kHalf = VK_FORMAT_R16G16B16A16_SFLOAT, kMask = VK_FORMAT_R8G8B8A8_UNORM,
                   kDepth = VK_FORMAT_D32_SFLOAT;
constexpr auto kColorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
constexpr auto kReadLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
constexpr auto kDepthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

enum class Variant
{
    Expected, // the single passes by hand
    Module,
    Off,
    ForwardOnly,
    BlendedOnly,
    BlendedFirst,
    WrongForwardField,
    WrongBlendedField
};

// interleave_fixture's scene plus the fixture's forward section and two
// particles that cover the screen.
struct Scene
{
    mix::Scene blended;
    fx::Scene forward;
    std::array<level_particles::Vertex, 4> full{};
    std::array<vk_frame::ParticleDraw, 6> particles{};
    std::vector<vk_frame::PassItem> additive, sorted;

    Scene()
    {
        fx::build(forward);
        const auto a = glass::corners(0, false), b = glass::corners(15, false);
        const float x0 = a[0][0], x1 = b[2][0], y0 = b[0][1], y1 = a[1][1], z = a[0][2];
        const float at[4][2]{{x0, y0}, {x0, y1}, {x1, y0}, {x1, y1}};
        for (int i = 0; i < 4; ++i)
            full[i] = {{at[i][0], at[i][1], z}, 0x80c0a060u, {.5f, .5f}};
        for (uint32_t i = 0; i < 4; ++i)
            particles[i] = blended.particles[i];
        particles[4] = {full.data(), 4, glass::BaseHalf, static_cast<uint32_t>(level_particles::Phase::Sorted),
            static_cast<uint32_t>(level_particles::Blend::Alpha), 0, 0};
        particles[5] = particles[4];
        particles[5].blend = static_cast<uint32_t>(level_particles::Blend::Add);
        for (vk_frame::ParticleDraw& particle : particles)
            particle.state = 1; // no culling

        const auto kind = static_cast<uint32_t>(vk_frame::ItemKind::Particle);
        additive = {{0, kind, 5}};
        sorted = {{0, kind, 4}};
        for (vk_frame::PassItem item : blended.sorted)
        {
            item.ordinal += 1;
            sorted.push_back(item);
        }
        glass::Scene& base = blended.base;
        base.blended.particles = particles.data();
        base.blended.particleCount = static_cast<uint32_t>(particles.size());
        base.blended.additive = {additive.data(), 1, 0};
        base.blended.sorted = {sorted.data(), static_cast<uint32_t>(sorted.size()), 0};
        base.forward = forward.forward;
        // Water's sky reflection is sky_color times the cubes (forward.hlsl:254-263),
        // so the glass scene's black sky would hide the sky rotation.
        base.atmosphere = forward.atmosphere;
        std::memcpy(base.deferred.view, forward.view, sizeof(forward.view));
        std::memcpy(base.deferred.projection, forward.projection, sizeof(forward.projection));
        base.deferred.weatherTime = forward.time;
        base.deferred.rain = forward.rain;
        base.deferred.environment[3] = forward.skyBlend;
        base.frame.imageCount = mix::kImageCount;
    }
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;
};

offscreen::Outcome run(const offscreen::Device& device)
{
    gamevk::Textures level(device.physical, device.device, device.queue, device.family, 1, {});
    {
        const raster_fixture::Texture t = fx::pattern(0);
        level_texture::Image image{0, t.edge, t.edge, level_texture::Format::RGBA8, {}};
        image.mips.push_back({t.edge, t.edge, t.texels.data(), t.edge * 4, size_t{t.edge} * t.edge * 4});
        level.upload(image);
        level.seal();
    }
    gamevk::Textures images(device.physical, device.device, device.queue, device.family, mix::kImageCount, {});
    for (uint32_t id = 0; id < mix::kImageCount; ++id)
    {
        const glass::Texel texel = mix::image(id);
        level_texture::Image image{id, 1, 1, level_texture::Format::RGBA8, {}};
        image.mips.push_back({1, 1, texel.data(), 4, 4});
        images.upload(image);
    }
    images.seal();
    const Cube sky0(device, 0), sky1(device, 1);

    const auto target = [&](VkFormat format) {
        return gamevk::Target(device.physical, device.device, format, kWidth, kHeight);
    };
    const gamevk::Target color = target(kHalf), position = target(kHalf), accum = target(kHalf), depth = target(kDepth),
                         copy = target(kHalf), mask = target(kMask), distorted = target(kHalf);
    gamevk::SecondOrder module(device.physical, device.device, 0.f);
    gamevk::ForwardPass forward(device.physical, device.device, 0.f);
    gamevk::Transparent transparent(device.physical, device.device, 0.f, kHalf, kMask, kDepth);
    gamevk::Particles particles(device.physical, device.device, 0.f,
        {{n7_spv::particle_VSMain, "VSMain"}, {particle_spv::PSMain, "PSMain"},
            {n7_spv::particle_PSDistort, "PSDistort"}},
        kHalf, kMask, kDepth);
    gamevk::Distortion distortion(device.physical, device.device, kHalf);

    const auto draw = [&](Variant variant) {
        Scene s;
        glass::Scene& base = s.blended.base;
        if (variant == Variant::Off)
            base.view.forward = nullptr, base.view.blended = nullptr;
        if (variant == Variant::ForwardOnly)
            base.view.blended = nullptr;
        if (variant == Variant::BlendedOnly)
            base.forward.count = 0; // transparent draws still need the section
        if (variant == Variant::WrongForwardField)
            base.forward.heightFog = 0; // reaches every water pixel, unlike the sky rotation
        if (variant == Variant::WrongBlendedField)
            base.blended.fogPlane[3] -= .25f;
        const gamevk::LevelGpu geometry(device.physical, device.device, device.queue, device.family, s.forward.level);

        const auto full = [](VkCommandBuffer command, const gamevk::Target& t, const std::vector<fx::Band>& bands) {
            t.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, kColorLayout);
            for (const fx::Band& b : bands)
            {
                VkClearValue value{};
                std::memcpy(value.color.float32, b.value, sizeof(b.value));
                prefill::apply(command, t, {{b.rect, value}});
                t.transition(command, kColorLayout, kColorLayout);
            }
        };
        device.submit([&](VkCommandBuffer command) {
            full(command, position, fx::positionBands());
            position.transition(command, kColorLayout, kReadLayout);
            full(command, accum, fx::accumBands());
            accum.transition(command, kColorLayout, kReadLayout);
            full(command, color, fx::sceneBands());
            constexpr raster_fixture::Rect all{0, 0, kWidth, kHeight};
            VkClearValue world{}, nearer{};
            world.depthStencil.depth = 1.f;
            nearer.depthStencil.depth = fx::kOccluderDepth;
            depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, kDepthLayout);
            prefill::apply(command, depth, {{all, world}, {fx::kOccluder, nearer}});
            depth.transition(command, kDepthLayout, kDepthLayout);

            if (variant != Variant::Expected)
            {
                gamevk::SecondOrderInputs in;
                in.frame = &base.frame;
                in.level = &geometry;
                in.levelTextures = &level;
                in.frameImages = &images;
                in.sky[0] = sky0.view;
                in.sky[1] = sky1.view;
                in.scene = color.image();
                in.sceneView = color.view();
                in.position = position.sampledView();
                in.accum = accum.sampledView();
                in.depth = depth.view();
                in.extent = {kWidth, kHeight};
                in.blendedFirst = variant == Variant::BlendedFirst;
                module.record(command, in);
                return;
            }

            // R4's order by hand: scene copy, forward, additive and sorted,
            // distortion mask, distortion combine.
            color.transition(command, kColorLayout, kColorLayout);
            copy.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            color.transition(command, kColorLayout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            VkImageCopy region{};
            region.srcSubresource = region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            region.extent = {kWidth, kHeight, 1};
            vkCmdCopyImage(command, color.image(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, copy.image(),
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
            color.transition(command, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, kColorLayout);
            copy.transition(command, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, kReadLayout);

            gamevk::ForwardInputs f;
            f.forward = &base.forward;
            f.level = &geometry;
            f.levelTextures = &level;
            f.frameImages = &images;
            f.view = base.deferred.view;
            f.projection = base.deferred.projection;
            f.atmosphere = &base.atmosphere;
            f.time = base.deferred.weatherTime;
            f.rain = base.deferred.rain;
            f.skyBlend = base.deferred.environment[3];
            f.position = position.sampledView();
            f.accum = accum.sampledView();
            f.scene = copy.sampledView();
            f.sky[0] = sky0.view;
            f.sky[1] = sky1.view;
            forward.record(command, f, color, depth);
            color.transition(command, kColorLayout, kColorLayout);

            transparent.prepare(base.frame, 0, geometry, images, level, {}, VK_NULL_HANDLE);
            particles.prepare(base.blended, images, mix::kImageCount, position.sampledView(), base.flat.vp);
            const auto other = [&](const vk_frame::PassItem& item) { transparent.draw(command, item); };
            const auto pass = [&](const gamevk::Target& into, VkAttachmentLoadOp load,
                                  gamevk::Particles::Stage stage) {
                VkRenderingAttachmentInfo attachment{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
                attachment.imageView = into.view();
                attachment.imageLayout = kColorLayout;
                attachment.loadOp = load;
                attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                for (int i = 0; i < 4; ++i)
                    attachment.clearValue.color.float32[i] = glass::kMaskClear[i] / 255.f;
                VkRenderingAttachmentInfo tested = attachment;
                tested.imageView = depth.view();
                tested.imageLayout = kDepthLayout;
                tested.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
                VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
                rendering.renderArea.extent = {kWidth, kHeight};
                rendering.layerCount = 1;
                rendering.colorAttachmentCount = 1;
                rendering.pColorAttachments = &attachment;
                rendering.pDepthAttachment = &tested;
                vkCmdBeginRendering(command, &rendering);
                gamevk::setViewport(command, {kWidth, kHeight});
                particles.record(command, stage, other);
                vkCmdEndRendering(command);
            };
            pass(color, VK_ATTACHMENT_LOAD_OP_LOAD, gamevk::Particles::Stage::Scene);
            mask.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, kColorLayout);
            pass(mask, VK_ATTACHMENT_LOAD_OP_CLEAR, gamevk::Particles::Stage::Mask);
            mask.transition(command, kColorLayout, kReadLayout);
            color.transition(command, kColorLayout, kReadLayout);
            distorted.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, kColorLayout);
            distortion.prepare(mask.sampledView(), position.sampledView(), color.sampledView(), {kWidth, kHeight});
            VkRenderingAttachmentInfo out{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            out.imageView = distorted.view();
            out.imageLayout = kColorLayout;
            out.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            out.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
            rendering.renderArea.extent = {kWidth, kHeight};
            rendering.layerCount = 1;
            rendering.colorAttachmentCount = 1;
            rendering.pColorAttachments = &out;
            vkCmdBeginRendering(command, &rendering);
            gamevk::setViewport(command, {kWidth, kHeight});
            distortion.record(command);
            vkCmdEndRendering(command);
        });
        if (variant == Variant::Expected)
            return offscreen::readback(device, distorted, kColorLayout);
        return offscreen::readback(device, color, kColorLayout);
    };
    const auto differing = [](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
        uint32_t pixels = 0;
        for (size_t i = 0; i < a.size(); i += 8)
            pixels += std::memcmp(&a[i], &b[i], 8) != 0;
        return pixels;
    };

    const std::vector<uint8_t> want = draw(Variant::Expected), got = draw(Variant::Module);
    const std::vector<uint8_t> off = draw(Variant::Off);
    std::vector<uint8_t> prefilled(off.size());
    for (const fx::Band& b : fx::sceneBands())
        for (uint32_t y = 0; y < kHeight; ++y)
            for (uint32_t x = 0; x < kWidth; ++x)
                if (b.rect.contains(x, y))
                    for (int c = 0; c < 4; ++c)
                    {
                        // Every band value is a multiple of 1/8: exact in half.
                        int exponent = 0;
                        const float m = std::frexp(b.value[c], &exponent);
                        const uint16_t h = b.value[c] == 0.f
                            ? 0
                            : static_cast<uint16_t>(((exponent + 14) << 10) | (static_cast<int>(m * 2048) - 1024));
                        std::memcpy(&prefilled[(size_t{y} * kWidth + x) * 8 + c * 2], &h, 2);
                    }

    const uint32_t wrong = differing(want, got), untouched = differing(off, prefilled);
    std::printf("second_order: wrong=%u off_changed=%u\n", wrong, untouched);
    bool passed = !wrong && !untouched;
    constexpr uint32_t kMinPixels = 500; // of 256 x 192
    const std::pair<Variant, const char*> controls[]{{Variant::ForwardOnly, "forward_only"},
        {Variant::BlendedOnly, "blended_only"}, {Variant::BlendedFirst, "blended_before_forward"},
        {Variant::WrongForwardField, "wrong_forward_field"}, {Variant::WrongBlendedField, "wrong_blended_field"}};
    for (const auto& [variant, name] : controls)
    {
        const uint32_t count = differing(want, draw(variant));
        std::printf("second_order: control %s wrong=%u %s\n", name, count, count >= kMinPixels ? "detected" : "MISSED");
        passed &= count >= kMinPixels;
    }
    passed &= draw(Variant::Module) == got; // the controls leave no state behind
    offscreen::write(device, "scene.rgba16f", got.data(), got.size());
    return {passed, offscreen::hash(got.data(), got.size())};
}
}

HOST_PASS(second_order, run);
