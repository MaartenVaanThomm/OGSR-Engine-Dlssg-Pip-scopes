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

// gamevk::Textures has no cube support, so the fixture's cube is uploaded here.
struct Cube
{
    explicit Cube(const offscreen::Device& device) : device(device.device)
    {
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = VK_FORMAT_R8G8B8A8_UNORM;
        info.extent = {fx::kCubeEdge, fx::kCubeEdge, 1};
        info.mipLevels = 1;
        info.arrayLayers = 6;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        gamevk::require(vkCreateImage(device.device, &info, nullptr, &image), "cube image");
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device.device, image, &requirements);
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocation.allocationSize = requirements.size;
        allocation.memoryTypeIndex = gamevk::memoryType(device.memory, requirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        gamevk::require(vkAllocateMemory(device.device, &allocation, nullptr, &memory), "cube memory");
        gamevk::require(vkBindImageMemory(device.device, image, memory, 0), "cube bind");

        constexpr uint32_t face = fx::kCubeEdge * fx::kCubeEdge;
        gamevk::MappedBuffer staging(device.device);
        staging.ensure(device.memory, 6 * face * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        for (uint32_t i = 0; i < 6 * face; ++i)
            std::memcpy(staging.mapped + i * 4, fx::kCubeFaces[i / face].data(), 4);
        staging.flush();
        device.submit([&](VkCommandBuffer command) {
            VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = image;
            barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 6};
            vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0,
                nullptr, 0, nullptr, 1, &barrier);
            VkBufferImageCopy copy{};
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 6};
            copy.imageExtent = info.extent;
            vkCmdCopyBufferToImage(command, staging.buffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0,
                nullptr, 0, nullptr, 1, &barrier);
        });
        VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        viewInfo.image = image;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_CUBE;
        viewInfo.format = info.format;
        viewInfo.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 6};
        gamevk::require(vkCreateImageView(device.device, &viewInfo, nullptr, &view), "cube view");
    }
    ~Cube()
    {
        vkDestroyImageView(device, view, nullptr);
        vkDestroyImage(device, image, nullptr);
        vkFreeMemory(device, memory, nullptr);
    }
    Cube(const Cube&) = delete;
    Cube& operator=(const Cube&) = delete;

    VkDevice device;
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView view{};
};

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

struct Images
{
    std::vector<uint8_t> scene, mask; // readback bytes
};

struct Resources
{
    const gamevk::Textures &images, &levelTextures;
    const Cube& cube;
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
    transparent.prepare(scene.frame, 0, level, resources.images, resources.levelTextures, {&resources.cube.view, 1},
        resources.cube.view);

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
    const Cube cube(device);
    const Resources resources{images, levelTextures, cube};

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
