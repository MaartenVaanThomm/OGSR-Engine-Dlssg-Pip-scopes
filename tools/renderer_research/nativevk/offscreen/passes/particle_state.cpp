// Pass "particle_state": ABI 14's ParticleDraw::state through game/particles.
// Clamp: particle_uv_fixture's quad with uv moved by one texture: repeated
// sampling shows the four colours again, the clamped sprite the edge texel.
// Cull: the quad in both windings under the three states. HUD: a camera away
// from the origin, the matrix with the camera position (mFullTransform_hud2)
// against one without it (mFullTransform_hud), the depth range 0..0.02, and a
// normal draw after a HUD draw. Planted faults: clamp bit left out, cull states
// swapped, the matrix without the camera. Bad states are refused by name.
// Tolerance: the particle pass's colour tolerance.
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
#include <span>
#include <string>
#include <utility>
#include <stdexcept>
#include <string_view>

namespace
{
namespace fx = particles_fixture;
namespace ux = particle_uv_fixture;
constexpr VkFormat kScene = VK_FORMAT_R16G16B16A16_SFLOAT, kMask = VK_FORMAT_R8G8B8A8_UNORM,
                   kDepth = VK_FORMAT_D32_SFLOAT, kPosition = VK_FORMAT_R32G32B32A32_SFLOAT;
constexpr uint32_t kRepeat = 1, kBack = 2, kFront = 3, kClamp = 1 | 4, kHud = 1 | 8;
constexpr float kCamera[3]{40.f, -3.f, 7.f};

offscreen::Outcome run(const offscreen::Device& device)
{
    gamevk::Textures textures(device.physical, device.device, device.queue, device.family, 1,
        level_texture::Sampler{});
    level_texture::Image image{0, 2, 2, level_texture::Format::RGBA8, {}};
    image.mips.push_back({2, 2, ux::kTexels, 8, 16});
    textures.upload(image);
    textures.seal();

    const auto plain = ux::quad();
    auto moved = plain, reversed = plain, away = plain, grey = plain;
    for (auto& v : moved)
        v.uv[0] += 1, v.uv[1] += 1;
    std::swap(reversed[1], reversed[2]); // the other winding, same picture
    for (auto& v : away)
        for (int k = 0; k < 3; ++k)
            v.position[k] += kCamera[k];
    for (auto& v : grey)
        v.color = 0xff808080u;
    // Row vectors: translate by -camera, then kViewProjection.
    float hudMatrix[16];
    std::memcpy(hudMatrix, fx::kViewProjection, sizeof(hudMatrix));
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 3; ++r)
            hudMatrix[12 + c] -= kCamera[r] * fx::kViewProjection[r * 4 + c];

    vk_frame::ParticleDraw draws[2];
    for (auto& d : draws)
        d = {plain.data(), 4, 0, static_cast<uint32_t>(level_particles::Phase::Sorted),
            static_cast<uint32_t>(level_particles::Blend::Alpha), 0, 0};
    const vk_frame::PassItem items[2]{{0, static_cast<uint32_t>(vk_frame::ItemKind::Particle), 0},
        {1, static_cast<uint32_t>(vk_frame::ItemKind::Particle), 1}};
    vk_frame::Blended blended{};
    blended.particles = draws;
    blended.particleCount = 1;
    blended.sorted = {items, 1, 0};
    blended.fogPlane[3] = 1.f;

    const gamevk::Target color(device.physical, device.device, kScene, ux::kSize, ux::kSize);
    const gamevk::Target depth(device.physical, device.device, kDepth, ux::kSize, ux::kSize);
    const gamevk::Target position(device.physical, device.device, kPosition, ux::kSize, ux::kSize);
    gamevk::Particles particles(device.physical, device.device, 0.f,
        {{n7_spv::particle_VSMain, "VSMain"}, {particle_spv::PSMain, "PSMain"},
            {n7_spv::particle_PSDistort, "PSDistort"}},
        kScene, kMask, kDepth);

    const auto draw = [&](std::span<const uint32_t> states, const float* hud = nullptr, float clearDepth = 1.f) {
        particles.prepare(blended, textures, 1, position.sampledView(), fx::kViewProjection, states, hud,
            {ux::kSize, ux::kSize});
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
            tested.clearValue.depthStencil = {clearDepth, 0};
            rendering.pDepthAttachment = &tested;
            vkCmdBeginRendering(command, &rendering);
            gamevk::setViewport(command, {ux::kSize, ux::kSize});
            particles.record(command, gamevk::Particles::Stage::Scene);
            vkCmdEndRendering(command);
        });
        return offscreen::readback(device, color, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    };
    // Samples that differ from the expected rgb: texel i, the clamped edge texel,
    // or the clear colour where nothing may be drawn.
    enum class Want { Texels, Edge, Nothing };
    const auto wrong = [](const std::vector<uint8_t>& got, Want want) {
        uint32_t count = 0;
        for (uint32_t i = 0; i < 4; ++i)
        {
            uint16_t half[4];
            std::memcpy(half, got.data() + (size_t(ux::kSamples[i][1]) * ux::kSize + ux::kSamples[i][0]) * 8, 8);
            const auto texel = want == Want::Nothing ? std::array<float, 3>{} : ux::expected(want == Want::Edge ? 3 : i);
            bool match = true;
            for (int k = 0; k < 3; ++k)
                match &= std::abs(pass_common::fromHalf(half[k]) - texel[k]) <= fx::kColourTolerance;
            count += !match;
        }
        return count;
    };
    const auto one = [&](uint32_t state, const float* hud = nullptr, float clearDepth = 1.f) {
        return draw({&state, 1}, hud, clearDepth);
    };
    uint64_t digest = offscreen::hash("", 0);
    bool passed = true;
    const auto check = [&](const char* name, const std::vector<uint8_t>& got, Want want) {
        const uint32_t count = wrong(got, want);
        std::printf("particle_state: %s wrong=%u\n", name, count);
        passed &= !count;
        digest = offscreen::hash(got.data(), got.size(), digest);
    };

    draws[0].vertices = moved.data();
    const std::vector<uint8_t> repeated = one(kRepeat), clamped = one(kClamp);
    check("repeated", repeated, Want::Texels);
    check("clamped", clamped, Want::Edge);
    const uint32_t ignored = wrong(repeated, Want::Edge);
    std::printf("particle_state: control clamp_ignored wrong=%u\n", ignored);
    passed &= ignored == 3;

    // The plain quad is clockwise on screen, D3D's front face.
    const struct
    {
        const char* name;
        bool reversed;
        uint32_t state;
        Want want;
    } culls[]{{"front_none", false, kRepeat, Want::Texels}, {"front_cull_back", false, kBack, Want::Texels},
        {"front_cull_front", false, kFront, Want::Nothing}, {"back_none", true, kRepeat, Want::Texels},
        {"back_cull_back", true, kBack, Want::Nothing}, {"back_cull_front", true, kFront, Want::Texels}};
    uint32_t swappedMissed = 0;
    for (const auto& c : culls)
    {
        draws[0].vertices = c.reversed ? reversed.data() : plain.data();
        check(c.name, one(c.state), c.want);
        const uint32_t swapped = c.state == kBack ? kFront : c.state == kFront ? kBack : c.state;
        swappedMissed += wrong(one(swapped), c.want) != 0;
    }
    std::printf("particle_state: control cull_swapped failing cases=%u\n", swappedMissed);
    passed &= swappedMissed == 4;

    draws[0].vertices = away.data();
    check("hud", one(kHud, hudMatrix), Want::Texels);
    check("hud_depth_0.03", one(kHud, hudMatrix, 0.03f), Want::Texels);
    check("hud_depth_0", one(kHud, hudMatrix, 0.f), Want::Nothing);
    const uint32_t noCamera = wrong(one(kHud, fx::kViewProjection), Want::Texels);
    std::printf("particle_state: control hud_matrix_without_camera wrong=%u\n", noCamera);
    passed &= noCamera == 4;
    // A normal draw behind the cleared depth, after the HUD draw: it stays
    // hidden only if the depth range was restored.
    draws[1].vertices = grey.data();
    blended.particleCount = 2;
    blended.sorted = {items, 2, 0};
    const uint32_t both[2]{kHud, kRepeat};
    check("hud_then_normal", draw(both, hudMatrix, 0.03f), Want::Texels);
    blended.particleCount = 1;
    blended.sorted = {items, 1, 0};

    const struct
    {
        uint32_t state;
        const float* hud;
        std::string_view word;
    } refusals[]{{0, nullptr, "cull state 0"}, {17, nullptr, "unknown state bit"}, {kHud, nullptr, "HUD matrix"},
        {kRepeat, hudMatrix, "HUD matrix"}};
    for (const auto& r : refusals)
    {
        std::string message = "accepted";
        try
        {
            particles.prepare(blended, textures, 1, position.sampledView(), fx::kViewProjection, {&r.state, 1}, r.hud,
                {ux::kSize, ux::kSize});
        }
        catch (const std::runtime_error& error)
        {
            message = error.what();
        }
        std::printf("particle_state: state %u%s: %s\n", r.state, r.hud ? " with a HUD matrix" : "", message.c_str());
        passed &= message.find(r.word) != std::string::npos;
    }

    offscreen::write(device, "clamped.rgba16f", clamped.data(), clamped.size());
    return {passed, digest};
}
}

HOST_PASS(particle_state, run);
