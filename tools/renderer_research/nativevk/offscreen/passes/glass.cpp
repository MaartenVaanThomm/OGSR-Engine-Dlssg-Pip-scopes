// Pass "glass": the synthetic scene of glass_fixture.h through
// game/transparent.cpp. Every pixel of the scene and the distortion mask is
// compared, then each planted fault must fail on exactly the predicted tiles.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "buffers.h"
#include "draw_common.h"
#include "glass_fixture.h"
#include "mip_chain.h"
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

Images draw(const offscreen::Device& device, const Resources& resources, fx::Fault fault, float mipBias = 0.f,
    bool varyingUv = false)
{
    fx::Scene scene(fault == fx::Fault::WorldFog, varyingUv);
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
    gamevk::Transparent transparent(device.physical, device.device, mipBias, kScene, kMask, kDepthFormat,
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

    // r__tf_mipbias, one sampled image at a time. Level 0 is the fixture colour and
    // only the varied image has another colour in its further levels, so a bias
    // of 2 must give exactly the unbiased picture of that image wholly in the
    // other colour, on the tiles that sample it. No bias keeps the expected picture.
    // As in the game, the bias goes to both texture sets and to the pass. Not part of
    // the digest.
    constexpr uint32_t kNone = ~0u;
    const auto chains = [&](gamevk::Textures& textures, const fx::Texel* texels, uint32_t count, uint32_t varied,
                            bool allLevels) {
        for (uint32_t id = 0; id < count; ++id)
        {
            const fx::Texel first = id == varied && allLevels ? mip_chain::kOther : texels[id];
            // One texel a pixel over a 16 pixel tile: LOD 0 unbiased, so a bias of 2
            // (every device allows it) is past level 0 and into the one-colour tail.
            std::vector<uint8_t> level0(fx::kTile * fx::kTile * 4);
            for (size_t i = 0; i < level0.size(); ++i)
                level0[i] = first[i % 4];
            mip_chain::upload(textures, id, fx::kTile, level0, id == varied ? mip_chain::kOther : texels[id]);
        }
        textures.seal();
    };
    const auto drawChains = [&](uint32_t image, uint32_t levelImage, bool allLevels, float bias) {
        const level_texture::Sampler sampler{1, bias};
        gamevk::Textures mipImages(
            device.physical, device.device, device.queue, device.family, fx::ImageCount, sampler);
        chains(mipImages, fx::kImages, fx::ImageCount, image, allLevels);
        gamevk::Textures mipLevel(
            device.physical, device.device, device.queue, device.family, fx::LevelImageCount, sampler);
        chains(mipLevel, fx::kLevelImages, fx::LevelImageCount, levelImage, allLevels);
        return draw(device, {mipImages, mipLevel, cubes.view(0)}, fx::Fault::None, bias, true);
    };
    for (uint32_t n = 0; n < uint32_t{fx::ImageCount} + uint32_t{fx::LevelImageCount}; ++n)
    {
        const uint32_t image = n < fx::ImageCount ? n : kNone;
        const uint32_t levelImage = n < fx::ImageCount ? kNone : n - fx::ImageCount;
        uint32_t sampled = 0; // visible tiles that sample the varied image
        for (uint32_t t = 0; t < fx::kTiles; ++t)
        {
            const auto uses = [&](const fx::Tile& c) {
                if (!c.family || c.reversed || c.wallZ < fx::kDepth)
                    return false;
                return c.family == 5 ? levelImage != kNone : c.image == image;
            };
            if (uses(fx::kTileCases[t]) || (t == fx::kStackTile && uses(fx::kStackSecond)))
                sampled |= 1u << t;
        }
        const Images unbiased = drawChains(image, levelImage, false, 0.f);
        const Images biased = drawChains(image, levelImage, false, 2.f);
        const Images reference = drawChains(image, levelImage, true, 0.f);
        uint32_t wrongUnbiased = 0, wrongBiased = 0, moved = 0;
        for (size_t i = 0; i < want.size(); ++i)
        {
            uint16_t half[4];
            std::memcpy(half, unbiased.scene.data() + i * 8, 8);
            const float scene[4]{fromHalf(half[0]), fromHalf(half[1]), fromHalf(half[2]), fromHalf(half[3])};
            wrongUnbiased +=
                !(fx::sceneMatches(want[i], scene) && fx::maskMatches(want[i], unbiased.mask.data() + i * 4));
            const auto differs = [&](const Images& other) {
                return std::memcmp(biased.scene.data() + i * 8, other.scene.data() + i * 8, 8) != 0 ||
                    std::memcmp(biased.mask.data() + i * 4, other.mask.data() + i * 4, 4) != 0;
            };
            wrongBiased += differs(reference);
            if (differs(unbiased))
                moved |= 1u << (i / fx::kSize / fx::kTile * 4 + i % fx::kSize / fx::kTile);
        }
        const bool ok = !wrongUnbiased && !wrongBiased && sampled && moved == sampled;
        std::printf("glass: mip_bias %s %u unbiased wrong_pixels=%u biased wrong_pixels=%u moved_tiles=%04x "
                    "sampled=%04x %s\n",
            image != kNone ? "image" : "level_image", image != kNone ? image : levelImage, wrongUnbiased, wrongBiased,
            moved, sampled, ok ? "ok" : "BAD");
        outcome.passed &= ok;
    }
    return outcome;
}

// A HUD draw (kHudState) over a world draw with the same footprint, both
// diffuse, the HUD without hemi and sun so that its colour differs.
offscreen::Outcome runHud(const offscreen::Device& device)
{
    gamevk::Textures images(device.physical, device.device, device.queue, device.family, fx::ImageCount,
        level_texture::Sampler{});
    upload(images, fx::kImages, fx::ImageCount);
    gamevk::Textures levelTextures(device.physical, device.device, device.queue, device.family, fx::LevelImageCount,
        level_texture::Sampler{});
    upload(levelTextures, fx::kLevelImages, fx::LevelImageCount);
    gamevk::Textures cubes(device.physical, device.device, device.queue, device.family, 1, {});
    uploadCube(cubes);
    const VkImageView cube = cubes.view(0);

    fx::Scene scene;
    constexpr uint32_t kDiffuse = 3; // tile and draw index
    vk_frame::TransparentDraw world = scene.draws[kDiffuse];
    world.state = 1;
    vk_frame::TransparentDraw hud = world;
    hud.state |= vk_frame::kHudState;
    hud.hemi = hud.sun = 0.f;
    scene.draws = {world, hud};
    scene.blended.transparent = scene.draws.data();
    scene.blended.transparentCount = 2;
    // The HUD projection: the view's, or moved half a unit in x.
    float shifted[16];
    std::copy(std::begin(fx::kViewProjection), std::end(fx::kViewProjection), shifted);
    shifted[12] += .5f * fx::kViewProjection[0];
    scene.flat.handsProjection = fx::kViewProjection;
    const gamevk::LevelGpu level(device.physical, device.device, device.queue, device.family, scene.level);

    const auto draw = [&](std::vector<uint32_t> order, float wall, float hudDepth) {
        scene.sorted.clear();
        for (uint32_t i = 0; i < order.size(); ++i)
            scene.sorted.push_back({i, static_cast<uint32_t>(vk_frame::ItemKind::Transparent), order[i]});
        scene.blended.sorted = {scene.sorted.data(), static_cast<uint32_t>(scene.sorted.size()), 0};
        const gamevk::Target color(device.physical, device.device, kScene, fx::kSize, fx::kSize);
        const gamevk::Target depth(device.physical, device.device, kDepthFormat, fx::kSize, fx::kSize);
        gamevk::Transparent transparent(device.physical, device.device, 0.f, kScene, kMask, kDepthFormat);
        transparent.prepare(scene.frame, 0, level, images, levelTextures, {&cube, 1}, cube,
            {fx::kSize, fx::kSize}, hudDepth);
        device.submit([&](VkCommandBuffer command) {
            constexpr VkImageLayout colorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                    depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            color.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
            depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, depthLayout);
            VkRenderingAttachmentInfo colorInfo = attachment(color, colorLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
            std::memcpy(colorInfo.clearValue.color.float32, fx::kSceneClear, sizeof(fx::kSceneClear));
            VkRenderingAttachmentInfo depthInfo = attachment(depth, depthLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
            depthInfo.clearValue.depthStencil = {wall, 0};
            VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
            rendering.renderArea.extent = {fx::kSize, fx::kSize};
            rendering.layerCount = 1;
            rendering.colorAttachmentCount = 1;
            rendering.pColorAttachments = &colorInfo;
            rendering.pDepthAttachment = &depthInfo;
            vkCmdBeginRendering(command, &rendering);
            gamevk::setViewport(command, {fx::kSize, fx::kSize});
            transparent.record(command, gamevk::Transparent::Stage::Scene);
            vkCmdEndRendering(command);
        });
        return offscreen::readback(device, color, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    };

    // The quads lie at depth 0.81: a wall at 0.5 hides them at full range.
    constexpr float kFarWall = 1.f, kNearWall = .5f, kHudDepth = .02f;
    const auto empty = draw({}, kFarWall, kHudDepth);
    const auto worldOnly = draw({0}, kFarWall, kHudDepth);
    const auto ordered = draw({0, 1}, kFarWall, kHudDepth);
    const auto hudOnly = draw({1}, kNearWall, kHudDepth);
    const auto walled = draw({0, 1}, kNearWall, kHudDepth);
    scene.flat.handsProjection = shifted;
    const auto movedHud = draw({1}, kNearWall, kHudDepth);
    const auto movedWorld = draw({0}, kFarWall, kHudDepth);
    scene.flat.handsProjection = fx::kViewProjection;
    bool passed = true;
    const auto expect = [&](const char* name, bool ok) {
        std::printf("transparent_hud: %s %s\n", name, ok ? "ok" : "BAD");
        passed &= ok;
    };
    expect("world drawn", worldOnly != empty);
    expect("hud takes the hands projection", movedHud != empty && movedHud != hudOnly);
    expect("world ignores the hands projection", movedWorld == worldOnly);
    expect("hud over world", ordered != worldOnly);
    expect("hud through a near wall", walled != empty && walled == hudOnly);
    expect("range restored after hud", draw({1, 0}, kNearWall, kHudDepth) == walled);
    expect("control full_depth_range detected", draw({0, 1}, kNearWall, 1.f) != walled);
    expect("control hud_before_world detected", draw({1, 0}, kFarWall, kHudDepth) != ordered);
    offscreen::write(device, "scene.rgba16f", ordered.data(), ordered.size());
    return {passed, offscreen::hash(ordered.data(), ordered.size())};
}
}

// The scene's sorted list over the clear colour, depth at z 10.
std::vector<uint8_t> drawSorted(const offscreen::Device& device, const Resources& resources, fx::Scene& scene)
{
    const gamevk::LevelGpu level(device.physical, device.device, device.queue, device.family, scene.level);
    const gamevk::Target color(device.physical, device.device, kScene, fx::kSize, fx::kSize);
    const gamevk::Target depth(device.physical, device.device, kDepthFormat, fx::kSize, fx::kSize);
    gamevk::Transparent transparent(device.physical, device.device, 0.f, kScene, kMask, kDepthFormat);
    transparent.prepare(scene.frame, 0, level, resources.images, resources.levelTextures, {&resources.cube, 1},
        resources.cube);
    device.submit([&](VkCommandBuffer command) {
        constexpr VkImageLayout colorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        color.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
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
        gamevk::setViewport(command, {fx::kSize, fx::kSize});
        transparent.record(command, gamevk::Transparent::Stage::Scene);
        vkCmdEndRendering(command);
    });
    return offscreen::readback(device, color, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
}

// A rigid and a one-bone collimator: tile 0's mesh as family 4 and tile 4. The
// collimator formula with m_affects 0 is the planes', so fx::expected() holds
// for both tiles. State 1 instead of 3 is the planted wrong blend.
offscreen::Outcome runCollimator(const offscreen::Device& device)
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
    const std::vector<fx::Pixel> want = fx::expected();

    offscreen::Outcome outcome{true, offscreen::hash(nullptr, 0)};
    for (const uint32_t state : {3u, 1u})
    {
        fx::Scene scene;
        vk_frame::TransparentDraw rigid = scene.draws[0], skinned = scene.draws[4];
        rigid.family = 4;
        rigid.state = skinned.state = state;
        scene.draws = {rigid, skinned};
        scene.sorted = {{0, static_cast<uint32_t>(vk_frame::ItemKind::Transparent), 0},
            {1, static_cast<uint32_t>(vk_frame::ItemKind::Transparent), 1}};
        scene.blended.transparent = scene.draws.data();
        scene.blended.transparentCount = 2;
        scene.blended.sorted = {scene.sorted.data(), 2, 0};
        const std::vector<uint8_t> got = drawSorted(device, resources, scene);
        uint32_t wrong[2]{};
        for (size_t i = 0; i < want.size(); ++i)
        {
            const uint32_t x = static_cast<uint32_t>(i % fx::kSize), y = static_cast<uint32_t>(i / fx::kSize);
            const uint32_t tile = y / fx::kTile * 4 + x / fx::kTile;
            if (tile != 0 && tile != 4)
                continue;
            uint16_t half[4];
            std::memcpy(half, got.data() + i * 8, 8);
            const float scene4[4]{fromHalf(half[0]), fromHalf(half[1]), fromHalf(half[2]), fromHalf(half[3])};
            wrong[tile != 0] += !fx::sceneMatches(want[i], scene4);
        }
        const bool scored = state == 3u;
        const bool ok = scored ? !wrong[0] && !wrong[1] : wrong[0] && wrong[1];
        std::printf("collimator: %s rigid_wrong=%u skinned_wrong=%u %s\n", scored ? "scored" : "control blend_state_1",
            wrong[0], wrong[1], ok ? "ok" : "BAD");
        outcome.passed &= ok;
        if (scored)
        {
            outcome.digest = offscreen::hash(got.data(), got.size(), outcome.digest);
            offscreen::write(device, "scene.rgba16f", got.data(), got.size());
        }
    }
    return outcome;
}

// A BGRX8 image (display images may be 5:6:5 decoded to it) reads alpha as one:
// the planes tile with it equals the tile with the RGBA8 texel at alpha 255.
// The same bytes as BGRA8, X = 0 read as alpha, is the control.
offscreen::Outcome runBgrx8(const offscreen::Device& device)
{
    gamevk::Textures levelTextures(device.physical, device.device, device.queue, device.family, fx::LevelImageCount,
        level_texture::Sampler{});
    upload(levelTextures, fx::kLevelImages, fx::LevelImageCount);
    gamevk::Textures cubes(device.physical, device.device, device.queue, device.family, 1, {});
    uploadCube(cubes);

    const auto draw = [&](level_texture::Format format, fx::Texel texel) {
        gamevk::Textures images(device.physical, device.device, device.queue, device.family, fx::ImageCount,
            level_texture::Sampler{});
        for (uint32_t id = 0; id < fx::ImageCount; ++id)
        {
            const bool base = id == fx::BaseHalf;
            const fx::Texel& data = base ? texel : fx::kImages[id];
            level_texture::Image image{id, 1, 1, base ? format : level_texture::Format::RGBA8, {}};
            image.mips.push_back({1, 1, data.data(), 4, 4});
            images.upload(image);
        }
        images.seal();
        fx::Scene scene;
        vk_frame::TransparentDraw planes = scene.draws[0];
        planes.state = 1;
        scene.draws = {planes};
        scene.sorted = {{0, static_cast<uint32_t>(vk_frame::ItemKind::Transparent), 0}};
        scene.blended.transparent = scene.draws.data();
        scene.blended.transparentCount = 1;
        scene.blended.sorted = {scene.sorted.data(), 1, 0};
        return drawSorted(device, {images, levelTextures, cubes.view(0)}, scene);
    };
    const fx::Texel rgba = fx::kImages[fx::BaseHalf];
    const fx::Texel bgrx{rgba[2], rgba[1], rgba[0], 0};
    const auto want = draw(level_texture::Format::RGBA8, {rgba[0], rgba[1], rgba[2], 255});
    const auto got = draw(level_texture::Format::BGRX8, bgrx);
    const bool same = got == want;
    const bool control = draw(level_texture::Format::BGRA8, bgrx) != want;
    std::printf("bgrx8: alpha_one %s, control x_as_alpha %s\n", same ? "ok" : "BAD",
        control ? "detected" : "MISSED");
    offscreen::write(device, "scene.rgba16f", got.data(), got.size());
    return {same && control, offscreen::hash(got.data(), got.size())};
}

HOST_PASS(glass, run);
HOST_PASS(collimator, runCollimator);
HOST_PASS(bgrx8, runBgrx8);
HOST_PASS(transparent_hud, runHud);
