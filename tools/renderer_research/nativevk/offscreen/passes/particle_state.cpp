// Pass "particle_state": ABI 14's ParticleDraw::state through game/particles.
// particle_uv_fixture's quad with uv moved by one texture: repeated sampling
// shows the four colours again, the clamped sprite shows the edge texel
// (yellow) at all four samples. Planted fault: the clamp bit left out, so three
// samples differ. A culled or HUD particle and an unknown bit are refused by
// name. Tolerance: the particle pass's colour tolerance.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "draw_common.h"
#include "n7_spv.h"
#include "particle_spv.h"
#include "particle_uv_fixture.h"
#include "particles.h"
#include "textures.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string_view>

namespace
{
namespace fx = particles_fixture;
namespace ux = particle_uv_fixture;
constexpr VkFormat kScene = VK_FORMAT_R16G16B16A16_SFLOAT, kMask = VK_FORMAT_R8G8B8A8_UNORM,
                   kDepth = VK_FORMAT_D32_SFLOAT, kPosition = VK_FORMAT_R32G32B32A32_SFLOAT;
constexpr uint32_t kRepeat = 1, kClamp = 3; // state bits: no culling, clamped sprite

offscreen::Outcome run(const offscreen::Device& device)
{
    gamevk::Textures textures(device.physical, device.device, device.queue, device.family, 1,
        level_texture::Sampler{});
    level_texture::Image image{0, 2, 2, level_texture::Format::RGBA8, {}};
    image.mips.push_back({2, 2, ux::kTexels, 8, 16});
    textures.upload(image);
    textures.seal();

    auto vertices = ux::quad();
    for (auto& v : vertices)
        v.uv[0] += 1, v.uv[1] += 1;
    const vk_frame::ParticleDraw particle{vertices.data(), 4, 0,
        static_cast<uint32_t>(level_particles::Phase::Sorted), static_cast<uint32_t>(level_particles::Blend::Alpha),
        0, 0};
    const vk_frame::PassItem item{0, static_cast<uint32_t>(vk_frame::ItemKind::Particle), 0};
    vk_frame::Blended blended{};
    blended.particles = &particle;
    blended.particleCount = 1;
    blended.sorted = {&item, 1, 0};
    blended.fogPlane[3] = 1.f;

    const gamevk::Target color(device.physical, device.device, kScene, ux::kSize, ux::kSize);
    const gamevk::Target depth(device.physical, device.device, kDepth, ux::kSize, ux::kSize);
    const gamevk::Target position(device.physical, device.device, kPosition, ux::kSize, ux::kSize);
    gamevk::Particles particles(device.physical, device.device,
        {{n7_spv::particle_VSMain, "VSMain"}, {particle_spv::PSMain, "PSMain"},
            {n7_spv::particle_PSDistort, "PSDistort"}},
        kScene, kMask, kDepth);

    const auto draw = [&](uint32_t state) {
        particles.prepare(blended, textures, 1, position.sampledView(), fx::kViewProjection, {&state, 1});
        device.submit([&](VkCommandBuffer command) {
            constexpr auto colorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            constexpr auto depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            color.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
            position.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
            depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, depthLayout);
            VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
            rendering.renderArea.extent = {ux::kSize, ux::kSize};
            rendering.layerCount = 1;
            rendering.colorAttachmentCount = 1;

            // Far behind the quad: soft factor 1.
            auto attachment = pass_common::attachment(position, colorLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
            attachment.clearValue.color = {{100.f, -100.f, 100.f, 1.f}};
            rendering.pColorAttachments = &attachment;
            vkCmdBeginRendering(command, &rendering);
            vkCmdEndRendering(command);
            position.transition(command, colorLayout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

            attachment = pass_common::attachment(color, colorLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
            auto tested = pass_common::attachment(depth, depthLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
            tested.clearValue.depthStencil = {1.f, 0};
            rendering.pDepthAttachment = &tested;
            vkCmdBeginRendering(command, &rendering);
            gamevk::setViewport(command, {ux::kSize, ux::kSize});
            particles.record(command, gamevk::Particles::Stage::Scene);
            vkCmdEndRendering(command);
        });
        return offscreen::readback(device, color, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    };
    // Samples that differ from the expected rgb; want(i) is a texel of kTexels.
    const auto wrong = [](const std::vector<uint8_t>& got, bool clamped) {
        uint32_t count = 0;
        for (uint32_t i = 0; i < 4; ++i)
        {
            uint16_t half[4];
            std::memcpy(half, got.data() + (size_t(ux::kSamples[i][1]) * ux::kSize + ux::kSamples[i][0]) * 8, 8);
            const auto want = ux::expected(clamped ? 3 : i);
            bool match = true;
            for (int k = 0; k < 3; ++k)
                match &= std::abs(pass_common::fromHalf(half[k]) - want[k]) <= fx::kColourTolerance;
            count += !match;
        }
        return count;
    };

    const std::vector<uint8_t> repeated = draw(kRepeat), clamped = draw(kClamp);
    const uint32_t repeatedWrong = wrong(repeated, false), clampedWrong = wrong(clamped, true),
                   control = wrong(repeated, true);
    std::printf("particle_state: repeated wrong=%u clamped wrong=%u control clamp_ignored wrong=%u\n", repeatedWrong,
        clampedWrong, control);
    bool passed = !repeatedWrong && !clampedWrong && control == 3;

    const struct
    {
        uint32_t state;
        std::string_view word;
    } refusals[]{{0, "culled"}, {5, "HUD"}, {9, "unknown state bit"}};
    for (const auto& r : refusals)
    {
        std::string message = "accepted";
        try
        {
            particles.prepare(blended, textures, 1, position.sampledView(), fx::kViewProjection, {&r.state, 1});
        }
        catch (const std::runtime_error& error)
        {
            message = error.what();
        }
        std::printf("particle_state: state %u: %s\n", r.state, message.c_str());
        passed &= message.find(r.word) != std::string::npos;
    }

    offscreen::write(device, "clamped.rgba16f", clamped.data(), clamped.size());
    return {passed, offscreen::hash(clamped.data(), clamped.size(),
                        offscreen::hash(repeated.data(), repeated.size()))};
}
}

HOST_PASS(particle_state, run);
