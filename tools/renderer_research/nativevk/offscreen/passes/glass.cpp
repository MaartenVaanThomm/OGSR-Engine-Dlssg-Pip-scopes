// Pass "glass": the synthetic scene of glass_fixture.h through
// game/transparent.cpp. Every pixel of the scene and the distortion mask is
// compared, then each planted fault must fail on exactly the predicted tiles.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "buffers.h"
#include "draw_common.h"
#include "glass_fixture.h"
#include "transparent.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace fx = glass_fixture;
using pass_common::attachment;
using pass_common::fromHalf;

namespace
{
constexpr VkFormat kScene = VK_FORMAT_R16G16B16A16_SFLOAT, kMask = VK_FORMAT_R8G8B8A8_UNORM,
                   kDepthFormat = VK_FORMAT_D32_SFLOAT;

void upload(gamevk::Textures& textures, const fx::Texel* texels, uint32_t count)
{
    for (uint32_t id = 0; id < count; ++id)
    {
        level_texture::Image image{id, 1, 1, level_texture::Format::RGBA8, {}};
        image.mips.push_back({1, 1, texels[id].data(), 4, 4});
        textures.upload(image);
    }
    textures.seal();
}

// The fixture's one mip, six faces, through Textures' cube path.
void uploadCube(gamevk::Textures& textures)
{
    constexpr uint32_t edge = fx::kCubeEdge, face = edge * edge;
    std::vector<uint8_t> texels(size_t{6} * face * 4);
    for (uint32_t i = 0; i < 6 * face; ++i)
        std::memcpy(&texels[size_t{i} * 4], fx::kCubeFaces[i / face].data(), 4);
    level_texture::Image image{0, edge, edge, level_texture::Format::RGBA8, {}};
    image.mips.push_back({edge, edge, texels.data(), edge * 4, size_t{face} * 4});
    textures.uploadCube(image);
    textures.seal();
}

struct Images
{
    std::vector<uint8_t> scene, mask; // readback bytes
};

struct Resources
{
    const gamevk::Textures &images, &levelTextures;
    VkImageView cube;
};

Images draw(const offscreen::Device& device, const Resources& resources, fx::Fault fault)
{
    fx::Scene scene(fault == fx::Fault::WorldFog);
    if (fault == fx::Fault::SortedReversed)
        std::reverse(scene.sorted.begin(), scene.sorted.end());
    if (fault == fx::Fault::NoFog)
    {
        const float none[4]{0.f, 0.f, 0.f, 1.f};
        std::memcpy(scene.blended.fogPlane, none, sizeof(none));
    }
    const gamevk::LevelGpu level(device.physical, device.device, device.queue, device.family, scene.level);
    const gamevk::Target color(device.physical, device.device, kScene, fx::kSize, fx::kSize);
    const gamevk::Target mask(device.physical, device.device, kMask, fx::kSize, fx::kSize);
    const gamevk::Target depth(device.physical, device.device, kDepthFormat, fx::kSize, fx::kSize);
    gamevk::Transparent transparent(device.physical, device.device, kScene, kMask, kDepthFormat,
        static_cast<VkCullModeFlags>(fault == fx::Fault::CullNone ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT));
    transparent.prepare(scene.frame, 0, level, resources.images, resources.levelTextures, {&resources.cube, 1},
        resources.cube);

    device.submit([&](VkCommandBuffer command) {
        constexpr VkImageLayout colorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        color.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
        mask.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
        depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, depthLayout);
        VkRenderingAttachmentInfo colorInfo = attachment(color, colorLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
        std::memcpy(colorInfo.clearValue.color.float32, fx::kSceneClear, sizeof(fx::kSceneClear));
        VkRenderingAttachmentInfo depthInfo = attachment(depth, depthLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
        depthInfo.clearValue.depthStencil = {fx::wallDepth(10.f), 0};
        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea.extent = {fx::kSize, fx::kSize};
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachments = &colorInfo;
        rendering.pDepthAttachment = &depthInfo;
        vkCmdBeginRendering(command, &rendering);
        for (uint32_t t = 0; t < fx::kTiles; ++t)
        {
            VkClearValue value{};
            value.depthStencil = {fx::wallDepth(fx::kTileCases[t].wallZ), 0};
            pass_common::clearSquare(command, t % 4 * fx::kTile, t / 4 * fx::kTile, fx::kTile,
                VK_IMAGE_ASPECT_DEPTH_BIT, value);
        }
        gamevk::setViewport(command, {fx::kSize, fx::kSize});
        transparent.record(command, gamevk::Transparent::Stage::Scene);
        vkCmdEndRendering(command);
        depth.transition(command, depthLayout, depthLayout);

        colorInfo = attachment(mask, colorLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
        for (int i = 0; i < 4; ++i)
            colorInfo.clearValue.color.float32[i] = fx::kMaskClear[i] / 255.f;
        depthInfo.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        vkCmdBeginRendering(command, &rendering);
        gamevk::setViewport(command, {fx::kSize, fx::kSize});
        transparent.record(command, gamevk::Transparent::Stage::Mask);
        vkCmdEndRendering(command);
    });
    return {offscreen::readback(device, color, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL),
        offscreen::readback(device, mask, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)};
}

offscreen::Outcome run(const offscreen::Device& device)
{
    gamevk::Textures images(device.physical, device.device, device.queue, device.family, fx::ImageCount,
        level_texture::Sampler{});
    upload(images, fx::kImages, fx::ImageCount);
    gamevk::Textures levelTextures(device.physical, device.device, device.queue, device.family, fx::LevelImageCount,
        level_texture::Sampler{});
    upload(levelTextures, fx::kLevelImages, fx::LevelImageCount);
    gamevk::Textures cubes(device.physical, device.device, device.queue, device.family, 1, {});
    uploadCube(cubes);
    const Resources resources{images, levelTextures, cubes.view(0)};

    offscreen::Outcome outcome{true, offscreen::hash(nullptr, 0)};
    const struct
    {
        const char* name;
        fx::Fault fault;
    } cases[]{{"scored", fx::Fault::None}, {"cull_none", fx::Fault::CullNone},
        {"sorted_reversed", fx::Fault::SortedReversed}, {"no_fog", fx::Fault::NoFog},
        {"world_fog", fx::Fault::WorldFog}};
    const std::vector<fx::Pixel> want = fx::expected();
    for (const auto& c : cases)
    {
        const Images got = draw(device, resources, c.fault);
        uint32_t tiles = 0, pixels = 0;
        for (size_t i = 0; i < want.size(); ++i)
        {
            uint16_t half[4];
            std::memcpy(half, got.scene.data() + i * 8, 8);
            const float scene[4]{fromHalf(half[0]), fromHalf(half[1]), fromHalf(half[2]), fromHalf(half[3])};
            const uint32_t tile = static_cast<uint32_t>(i / fx::kSize / fx::kTile * 4 + i % fx::kSize / fx::kTile);
            if (fx::sceneMatches(want[i], scene) && fx::maskMatches(want[i], got.mask.data() + i * 4))
                continue;
            if (c.fault == fx::Fault::None && !(tiles & (1u << tile)))
            {
                const uint8_t* m = got.mask.data() + i * 4;
                std::printf("glass:   %s pixel %zu scene got %.5f %.5f %.5f %.5f want %.5f %.5f %.5f %.5f mask got "
                            "%d %d %d %d want %d %d %d %d\n",
                    fx::kTileCases[tile].name, i, scene[0], scene[1], scene[2], scene[3], want[i].scene[0],
                    want[i].scene[1], want[i].scene[2], want[i].scene[3], m[0], m[1], m[2], m[3], want[i].mask[0],
                    want[i].mask[1], want[i].mask[2], want[i].mask[3]);
            }
            tiles |= 1u << tile;
            ++pixels;
        }
        // Stated by the CPU model alone.
        const uint32_t predicted = fx::differingTiles(want, fx::expected(c.fault));
        const bool ok = tiles == predicted && (c.fault == fx::Fault::None) == !tiles;
        std::printf("glass: %s wrong_pixels=%u wrong_tiles=%04x predicted=%04x %s\n", c.name, pixels, tiles, predicted,
            ok ? "ok" : "BAD");
        outcome.passed &= ok;
        outcome.digest = offscreen::hash(got.scene.data(), got.scene.size(), outcome.digest);
        outcome.digest = offscreen::hash(got.mask.data(), got.mask.size(), outcome.digest);
        offscreen::write(device, std::string(c.name) + "_scene.rgba16f", got.scene.data(), got.scene.size());
        offscreen::write(device, std::string(c.name) + "_mask.rgba8", got.mask.data(), got.mask.size());
    }
    return outcome;
}
}

HOST_PASS(glass, run);
