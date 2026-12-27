// Pass "interleave": interleave_fixture.h through game/particles.cpp and
// game/transparent.cpp. Every pixel is compared, then the reversed lists must
// fail on exactly the two used tiles.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "draw_common.h"
#include "interleave_fixture.h"
#include "n7_spv.h"
#include "particle_spv.h"
#include "particles.h"
#include "transparent.h"

#include <cstdio>
#include <cstring>

namespace fx = interleave_fixture;
namespace glass = glass_fixture;
using pass_common::attachment;
using pass_common::fromHalf;

namespace
{
constexpr VkFormat kScene = VK_FORMAT_R16G16B16A16_SFLOAT, kMask = VK_FORMAT_R8G8B8A8_UNORM,
                   kDepthFormat = VK_FORMAT_D32_SFLOAT, kPosition = VK_FORMAT_R32G32B32A32_SFLOAT;

struct Images
{
    std::vector<uint8_t> scene, mask;
};

Images draw(const offscreen::Device& device, const gamevk::Textures& textures, bool reversed)
{
    fx::Scene scene(reversed);
    const gamevk::LevelGpu level(device.physical, device.device, device.queue, device.family, scene.base.level);
    const gamevk::Target color(device.physical, device.device, kScene, glass::kSize, glass::kSize);
    const gamevk::Target mask(device.physical, device.device, kMask, glass::kSize, glass::kSize);
    const gamevk::Target depth(device.physical, device.device, kDepthFormat, glass::kSize, glass::kSize);
    const gamevk::Target position(device.physical, device.device, kPosition, glass::kSize, glass::kSize);

    gamevk::Transparent transparent(device.physical, device.device, 0.f, kScene, kMask, kDepthFormat);
    // The two draws are a diffuse and a glass model: no cube or level texture
    // is read, so none is passed.
    transparent.prepare(scene.base.frame, 0, level, textures, textures, {}, VK_NULL_HANDLE);
    gamevk::Particles particles(device.physical, device.device, 0.f,
        {{n7_spv::particle_VSMain, "VSMain"}, {particle_spv::PSMain, "PSMain"},
            {n7_spv::particle_PSDistort, "PSDistort"}},
        kScene, kMask, kDepthFormat);
    particles.prepare(scene.base.blended, textures, fx::kImageCount, position.sampledView(), glass::kViewProjection);

    device.submit([&](VkCommandBuffer command) {
        constexpr VkImageLayout colorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        color.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
        mask.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
        position.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
        depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, depthLayout);
        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea.extent = {glass::kSize, glass::kSize};
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = 1;

        VkRenderingAttachmentInfo colorInfo = attachment(position, colorLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
        colorInfo.clearValue.color = {{0.f, 0.f, 10.f, 1.f}};
        rendering.pColorAttachments = &colorInfo;
        vkCmdBeginRendering(command, &rendering);
        vkCmdEndRendering(command);
        position.transition(command, colorLayout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

        colorInfo = attachment(color, colorLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
        std::memcpy(colorInfo.clearValue.color.float32, glass::kSceneClear, sizeof(glass::kSceneClear));
        VkRenderingAttachmentInfo depthInfo = attachment(depth, depthLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
        depthInfo.clearValue.depthStencil = {glass::wallDepth(10.f), 0};
        rendering.pDepthAttachment = &depthInfo;
        vkCmdBeginRendering(command, &rendering);
        gamevk::setViewport(command, {glass::kSize, glass::kSize});
        particles.record(command, gamevk::Particles::Stage::Scene,
            [&](const vk_frame::PassItem& item) { transparent.draw(command, item); });
        vkCmdEndRendering(command);
        depth.transition(command, depthLayout, depthLayout);

        colorInfo = attachment(mask, colorLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
        for (int i = 0; i < 4; ++i)
            colorInfo.clearValue.color.float32[i] = glass::kMaskClear[i] / 255.f;
        depthInfo.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        vkCmdBeginRendering(command, &rendering);
        gamevk::setViewport(command, {glass::kSize, glass::kSize});
        particles.record(command, gamevk::Particles::Stage::Mask,
            [&](const vk_frame::PassItem& item) { transparent.draw(command, item); });
        vkCmdEndRendering(command);
    });
    return {offscreen::readback(device, color, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL),
        offscreen::readback(device, mask, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)};
}

offscreen::Outcome run(const offscreen::Device& device)
{
    gamevk::Textures textures(device.physical, device.device, device.queue, device.family, fx::kImageCount,
        level_texture::Sampler{});
    for (uint32_t id = 0; id < fx::kImageCount; ++id)
    {
        const glass::Texel texel = fx::image(id);
        level_texture::Image image{id, 1, 1, level_texture::Format::RGBA8, {}};
        image.mips.push_back({1, 1, texel.data(), 4, 4});
        textures.upload(image);
    }
    textures.seal();

    const std::vector<glass::Pixel> want = fx::expected();
    offscreen::Outcome outcome{true, offscreen::hash(nullptr, 0)};
    for (const bool reversed : {false, true})
    {
        const char* name = reversed ? "reversed" : "scored";
        const Images got = draw(device, textures, reversed);
        uint32_t tiles = 0;
        for (size_t i = 0; i < want.size(); ++i)
        {
            uint16_t half[4];
            std::memcpy(half, got.scene.data() + i * 8, 8);
            const float scene[4]{fromHalf(half[0]), fromHalf(half[1]), fromHalf(half[2]), fromHalf(half[3])};
            if (!glass::sceneMatches(want[i], scene) || !glass::maskMatches(want[i], got.mask.data() + i * 4))
                tiles |= 1u << (i / glass::kSize / glass::kTile * 4 + i % glass::kSize / glass::kTile);
        }
        // Stated by the CPU model alone.
        const uint32_t predicted = glass::differingTiles(want, fx::expected(reversed));
        const bool ok = tiles == predicted && reversed == (tiles != 0);
        std::printf("interleave: %s wrong_tiles=%04x predicted=%04x %s\n", name, tiles, predicted, ok ? "ok" : "BAD");
        outcome.passed &= ok;
        outcome.digest = offscreen::hash(got.scene.data(), got.scene.size(), outcome.digest);
        outcome.digest = offscreen::hash(got.mask.data(), got.mask.size(), outcome.digest);
        offscreen::write(device, std::string(name) + "_scene.rgba16f", got.scene.data(), got.scene.size());
        offscreen::write(device, std::string(name) + "_mask.rgba8", got.mask.data(), got.mask.size());
    }
    return outcome;
}
}

HOST_PASS(interleave, run);
