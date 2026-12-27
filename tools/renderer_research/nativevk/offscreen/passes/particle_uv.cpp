// Pass "particle_uv": particle_uv_fixture.h through game/particles.cpp.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "draw_common.h"
#include "n7_spv.h"
#include "particle_spv.h"
#include "particle_uv_fixture.h"
#include "particles.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace ux = particle_uv_fixture;
namespace fx = particles_fixture;
using pass_common::attachment;
using pass_common::fromHalf;

namespace
{
constexpr VkFormat kScene = VK_FORMAT_R16G16B16A16_SFLOAT, kMask = VK_FORMAT_R8G8B8A8_UNORM,
                   kDepthFormat = VK_FORMAT_D32_SFLOAT, kPosition = VK_FORMAT_R32G32B32A32_SFLOAT;

std::vector<uint8_t> draw(const offscreen::Device& device, const gamevk::Textures& textures, ux::Fault fault)
{
    const auto vertices = ux::quad(fault);
    const vk_frame::ParticleDraw particle{vertices.data(), 4, 0, static_cast<uint32_t>(level_particles::Phase::Sorted),
        static_cast<uint32_t>(level_particles::Blend::Alpha), 0, 0};
    const vk_frame::PassItem item{0, static_cast<uint32_t>(vk_frame::ItemKind::Particle), 0};
    vk_frame::Blended blended{};
    blended.particles = &particle;
    blended.particleCount = 1;
    blended.sorted = {&item, 1, 0};
    blended.fogPlane[3] = 1.f;

    const gamevk::Target color(device.physical, device.device, kScene, ux::kSize, ux::kSize);
    const gamevk::Target depth(device.physical, device.device, kDepthFormat, ux::kSize, ux::kSize);
    const gamevk::Target position(device.physical, device.device, kPosition, ux::kSize, ux::kSize);
    gamevk::Particles particles(device.physical, device.device, 0.f,
        {{n7_spv::particle_VSMain, "VSMain"}, {particle_spv::PSMain, "PSMain"},
            {n7_spv::particle_PSDistort, "PSDistort"}},
        kScene, kMask, kDepthFormat);
    particles.prepare(blended, textures, 1, position.sampledView(), fx::kViewProjection);

    device.submit([&](VkCommandBuffer command) {
        constexpr VkImageLayout colorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        color.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
        position.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
        depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, depthLayout);
        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea.extent = {ux::kSize, ux::kSize};
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = 1;

        VkRenderingAttachmentInfo colorInfo = attachment(position, colorLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
        colorInfo.clearValue.color = {{0.f, 0.f, 10.f, 1.f}};
        rendering.pColorAttachments = &colorInfo;
        vkCmdBeginRendering(command, &rendering);
        vkCmdEndRendering(command);
        position.transition(command, colorLayout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

        colorInfo = attachment(color, colorLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
        std::memcpy(colorInfo.clearValue.color.float32, fx::kSceneClear, sizeof(fx::kSceneClear));
        VkRenderingAttachmentInfo depthInfo = attachment(depth, depthLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
        depthInfo.clearValue.depthStencil = {fx::wallDepth(10.f), 0};
        rendering.pDepthAttachment = &depthInfo;
        vkCmdBeginRendering(command, &rendering);
        gamevk::setViewport(command, {ux::kSize, ux::kSize});
        particles.record(command, gamevk::Particles::Stage::Scene);
        vkCmdEndRendering(command);
    });
    return offscreen::readback(device, color, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
}

offscreen::Outcome run(const offscreen::Device& device)
{
    gamevk::Textures textures(device.physical, device.device, device.queue, device.family, 1,
        level_texture::Sampler{});
    level_texture::Image image{0, 2, 2, level_texture::Format::RGBA8, {}};
    image.mips.push_back({2, 2, ux::kTexels, 8, 16});
    textures.upload(image);
    textures.seal();

    offscreen::Outcome outcome{true, offscreen::hash(nullptr, 0)};
    const struct
    {
        const char* name;
        ux::Fault fault;
    } cases[]{{"scored", ux::Fault::None}, {"mirrored_u", ux::Fault::MirroredU},
        {"mirrored_v", ux::Fault::MirroredV}};
    for (const auto& c : cases)
    {
        const std::vector<uint8_t> got = draw(device, textures, c.fault);
        // Against the fault-free values: every sample must match, or under a
        // planted fault every sample must differ.
        uint32_t wrong = 0;
        for (uint32_t i = 0; i < 4; ++i)
        {
            uint16_t half[4];
            std::memcpy(half, got.data() + (size_t(ux::kSamples[i][1]) * ux::kSize + ux::kSamples[i][0]) * 8, 8);
            const auto want = ux::expected(i);
            bool match = true;
            for (int k = 0; k < 3; ++k)
                match &= std::abs(fromHalf(half[k]) - want[k]) <= fx::kColourTolerance;
            wrong += !match;
            if (c.fault == ux::Fault::None)
                std::printf("particle_uv: sample %u,%u got %.3f %.3f %.3f\n", ux::kSamples[i][0], ux::kSamples[i][1],
                    fromHalf(half[0]), fromHalf(half[1]), fromHalf(half[2]));
        }
        const uint32_t predicted = c.fault == ux::Fault::None ? 0 : 4;
        const bool ok = wrong == predicted;
        std::printf("particle_uv: %s wrong_samples=%u predicted=%u %s\n", c.name, wrong, predicted, ok ? "ok" : "BAD");
        outcome.passed &= ok;
        outcome.digest = offscreen::hash(got.data(), got.size(), outcome.digest);
        offscreen::write(device, std::string(c.name) + ".rgba16f", got.data(), got.size());
    }
    return outcome;
}
}

HOST_PASS(particle_uv, run);
