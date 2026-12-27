// Pass "particles": the synthetic scene of particles_fixture.h through
// game/particles.cpp. Every pixel of the scene and the distortion mask is
// compared, then each planted fault must fail on exactly the predicted tiles.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "n7_spv.h"
#include "particle_spv.h"
#include "particles.h"
#include "particles_fixture.h"

#include <cstdio>
#include <cstring>

namespace fx = particles_fixture;

namespace
{
constexpr VkFormat kScene = VK_FORMAT_R16G16B16A16_SFLOAT, kMask = VK_FORMAT_R8G8B8A8_UNORM,
                   kDepthFormat = VK_FORMAT_D32_SFLOAT, kPosition = VK_FORMAT_R32G32B32A32_SFLOAT;

float fromHalf(uint16_t h)
{
    const int exponent = (h >> 10) & 31, mantissa = h & 1023;
    const float value = exponent ? std::ldexp(static_cast<float>(1024 + mantissa), exponent - 25)
                                 : std::ldexp(static_cast<float>(mantissa), -24);
    return exponent == 31 ? NAN : (h & 0x8000 ? -value : value);
}

VkRenderingAttachmentInfo attachment(const gamevk::Target& target, VkImageLayout layout, VkAttachmentLoadOp load)
{
    VkRenderingAttachmentInfo info{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    info.imageView = target.view();
    info.imageLayout = layout;
    info.loadOp = load;
    info.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    return info;
}

void clearTile(VkCommandBuffer command, uint32_t tile, VkImageAspectFlags aspect, const VkClearValue& value)
{
    const VkClearAttachment clear{aspect, 0, value};
    const VkClearRect rect{{{static_cast<int32_t>(tile % 4 * fx::kTile), static_cast<int32_t>(tile / 4 * fx::kTile)},
                              {fx::kTile, fx::kTile}},
        0, 1};
    vkCmdClearAttachments(command, 1, &clear, 1, &rect);
}

struct Images
{
    std::vector<uint8_t> scene, mask; // readback bytes
};

Images draw(const offscreen::Device& device, const gamevk::Textures& textures, fx::Scene& scene, fx::Fault fault)
{
    if (fault == fx::Fault::SortedReversed)
        std::reverse(scene.sorted.begin(), scene.sorted.end());
    if (fault == fx::Fault::NoFog)
    {
        const float none[4]{0.f, 0.f, 0.f, 1.f};
        std::memcpy(scene.blended.fogPlane, none, sizeof(none));
    }
    const gamevk::Target color(device.physical, device.device, kScene, fx::kSize, fx::kSize);
    const gamevk::Target mask(device.physical, device.device, kMask, fx::kSize, fx::kSize);
    const gamevk::Target depth(device.physical, device.device, kDepthFormat, fx::kSize, fx::kSize);
    const gamevk::Target position(device.physical, device.device, kPosition, fx::kSize, fx::kSize);

    gamevk::Particles::Shaders shaders{{n7_spv::particle_VSMain, "VSMain"}, {particle_spv::PSMain, "PSMain"},
        {n7_spv::particle_PSDistort, "PSDistort"}};
    if (fault == fx::Fault::Linearised)
        shaders.pixel = {n7_spv::particle_PSMain, "PSMain"};
    gamevk::Particles particles(device.physical, device.device, 0.f, shaders, kScene, kMask, kDepthFormat,
        static_cast<VkCullModeFlags>(fault == fx::Fault::CullBack ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE));
    particles.prepare(scene.blended, textures, static_cast<uint32_t>(scene.images.size()), position.sampledView(),
        fx::kViewProjection);

    device.submit([&](VkCommandBuffer command) {
        constexpr VkImageLayout colorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        color.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
        mask.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
        position.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
        depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, depthLayout);
        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea.extent = {fx::kSize, fx::kSize};
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = 1;

        VkRenderingAttachmentInfo colorInfo = attachment(position, colorLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
        rendering.pColorAttachments = &colorInfo;
        vkCmdBeginRendering(command, &rendering);
        for (uint32_t t = 0; t < fx::kTiles; ++t)
        {
            VkClearValue value{};
            value.color = {{100.f, -100.f, fault == fx::Fault::NoSoft ? 0.f : fx::kTileCases[t].positionZ, 1.f}};
            clearTile(command, t, VK_IMAGE_ASPECT_COLOR_BIT, value);
        }
        vkCmdEndRendering(command);
        position.transition(command, colorLayout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

        colorInfo = attachment(color, colorLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
        std::memcpy(colorInfo.clearValue.color.float32, fx::kSceneClear, sizeof(fx::kSceneClear));
        VkRenderingAttachmentInfo depthInfo = attachment(depth, depthLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
        depthInfo.clearValue.depthStencil = {fx::wallDepth(10.f), 0};
        rendering.pDepthAttachment = &depthInfo;
        vkCmdBeginRendering(command, &rendering);
        for (uint32_t t = 0; t < fx::kTiles; ++t)
        {
            VkClearValue value{};
            value.depthStencil = {fx::wallDepth(fx::kTileCases[t].wallZ), 0};
            clearTile(command, t, VK_IMAGE_ASPECT_DEPTH_BIT, value);
        }
        gamevk::setViewport(command, {fx::kSize, fx::kSize});
        particles.record(command, gamevk::Particles::Stage::Scene);
        vkCmdEndRendering(command);
        depth.transition(command, depthLayout, depthLayout);

        colorInfo = attachment(mask, colorLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
        for (int i = 0; i < 4; ++i)
            colorInfo.clearValue.color.float32[i] = fx::kMaskClear[i] / 255.f;
        depthInfo.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        vkCmdBeginRendering(command, &rendering);
        gamevk::setViewport(command, {fx::kSize, fx::kSize});
        particles.record(command, gamevk::Particles::Stage::Mask);
        vkCmdEndRendering(command);
    });
    return {offscreen::readback(device, color, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL),
        offscreen::readback(device, mask, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)};
}

// Bit t set: tile t has a pixel outside tolerance of the fault-free values.
uint32_t wrongTiles(const Images& images, uint32_t& wrongPixels)
{
    uint32_t tiles = 0;
    wrongPixels = 0;
    for (uint32_t y = 0; y < fx::kSize; ++y)
        for (uint32_t x = 0; x < fx::kSize; ++x)
        {
            const uint32_t tile = y / fx::kTile * 4 + x / fx::kTile;
            const fx::Pixel want = fx::expected(tile);
            const size_t i = size_t(y) * fx::kSize + x;
            uint16_t half[4];
            std::memcpy(half, images.scene.data() + i * 8, 8);
            const float got[4]{fromHalf(half[0]), fromHalf(half[1]), fromHalf(half[2]), fromHalf(half[3])};
            if (!fx::sceneMatches(want, got) || !fx::maskMatches(want, images.mask.data() + i * 4))
            {
                tiles |= 1u << tile;
                ++wrongPixels;
            }
        }
    return tiles;
}

// The same set from the CPU model alone, stated before any GPU output is seen.
uint32_t predictedTiles(fx::Fault fault)
{
    uint32_t tiles = 0;
    for (uint32_t t = 0; t < fx::kTiles; ++t)
    {
        const fx::Pixel want = fx::expected(t), bad = fx::expected(t, fault);
        uint8_t mask[4];
        for (int i = 0; i < 4; ++i)
            mask[i] = static_cast<uint8_t>(bad.mask[i]);
        if (!fx::sceneMatches(want, bad.scene.data()) || !fx::maskMatches(want, mask))
            tiles |= 1u << t;
    }
    return tiles;
}

offscreen::Outcome run(const offscreen::Device& device)
{
    fx::Scene source;
    gamevk::Textures textures(device.physical, device.device, device.queue, device.family,
        static_cast<uint32_t>(source.images.size()), level_texture::Sampler{});
    for (uint32_t id = 0; id < source.images.size(); ++id)
    {
        const vk_game::DeferredModelImage& image = source.images[id];
        level_texture::Image upload{id, image.width, image.height, level_texture::Format::RGBA8, {}};
        upload.mips.push_back({image.width, image.height, image.bytes, image.width * 4ull, image.byteCount});
        textures.upload(upload);
    }
    textures.seal();

    offscreen::Outcome outcome{true, offscreen::hash(nullptr, 0)};
    const struct
    {
        const char* name;
        fx::Fault fault;
    } cases[]{{"scored", fx::Fault::None}, {"linearised", fx::Fault::Linearised},
        {"sorted_reversed", fx::Fault::SortedReversed}, {"no_fog", fx::Fault::NoFog}, {"no_soft", fx::Fault::NoSoft},
        {"cull_back", fx::Fault::CullBack}};
    for (const auto& c : cases)
    {
        fx::Scene scene;
        const Images images = draw(device, textures, scene, c.fault);
        uint32_t pixels = 0;
        const uint32_t tiles = wrongTiles(images, pixels), predicted = predictedTiles(c.fault);
        const bool ok = tiles == predicted && (c.fault == fx::Fault::None) == !tiles;
        std::printf("particles: %s wrong_pixels=%u wrong_tiles=%04x predicted=%04x %s\n", c.name, pixels, tiles,
            predicted, ok ? "ok" : "BAD");
        for (uint32_t t = 0; t < fx::kTiles; ++t)
            if (c.fault == fx::Fault::None && (tiles & (1u << t)))
            {
                const size_t i = size_t(t / 4 * fx::kTile + 8) * fx::kSize + t % 4 * fx::kTile + 8;
                uint16_t half[4];
                std::memcpy(half, images.scene.data() + i * 8, 8);
                const fx::Pixel want = fx::expected(t);
                const uint8_t* m = images.mask.data() + i * 4;
                std::printf("particles:   %s scene got %.5f %.5f %.5f %.5f want %.5f %.5f %.5f %.5f mask got %d %d "
                            "%d %d want %d %d %d %d\n",
                    fx::kTileCases[t].name, fromHalf(half[0]), fromHalf(half[1]), fromHalf(half[2]), fromHalf(half[3]),
                    want.scene[0], want.scene[1], want.scene[2], want.scene[3], m[0], m[1], m[2], m[3], want.mask[0],
                    want.mask[1], want.mask[2], want.mask[3]);
            }
        outcome.passed &= ok;
        outcome.digest = offscreen::hash(images.scene.data(), images.scene.size(), outcome.digest);
        outcome.digest = offscreen::hash(images.mask.data(), images.mask.size(), outcome.digest);
        offscreen::write(device, std::string(c.name) + "_scene.rgba16f", images.scene.data(), images.scene.size());
        offscreen::write(device, std::string(c.name) + "_mask.rgba8", images.mask.data(), images.mask.size());
    }
    return outcome;
}
}

HOST_PASS(particles, run);
