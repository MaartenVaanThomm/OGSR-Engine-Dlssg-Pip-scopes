// Pass "forward": game/forward draws the fixture's water, vert, base_lplanes and
// SelfLight draws over a prefilled scene colour and depth; the colour is
// compared with the CPU expectation of forward_fixture.h, with and without
// rain. Each planted fault must be detected against the unchanged expectation.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "buffers.h"
#include "forward.h"
#include "forward_fixture.h"
#include "level_gpu.h"
#include "prefill.h"
#include "textures.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace
{
namespace fx = forward_fixture;
using fx::Control;
using fx::kHeight;
using fx::kWidth;

// gamevk::Textures has no cube support.
struct Cube
{
    Cube(const offscreen::Device& device, uint32_t which) : device(device.device)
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
            std::memcpy(staging.mapped + i * 4, fx::cubeColour(which, i / face).data(), 4);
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

void upload(gamevk::Textures& textures, uint32_t first, uint32_t count)
{
    for (uint32_t id = 0; id < count; ++id)
    {
        const raster_fixture::Texture t = fx::pattern(first + id);
        level_texture::Image image{id, t.edge, t.edge, level_texture::Format::RGBA8, {}};
        image.mips.push_back({t.edge, t.edge, t.texels.data(), t.edge * 4, size_t{t.edge} * t.edge * 4});
        textures.upload(image);
    }
    textures.seal();
}

offscreen::Outcome run(const offscreen::Device& device)
{
    fx::Tolerance tolerance;
    if (!fx::load(FORWARD_TOLERANCE, tolerance))
        throw std::runtime_error("cannot read the tolerance file");

    gamevk::Textures level(device.physical, device.device, device.queue, device.family, 1, {});
    upload(level, 0, 1);
    gamevk::Textures images(device.physical, device.device, device.queue, device.family, fx::kFrameImages, {});
    upload(images, 1, fx::kFrameImages);
    const Cube sky0(device, 0), sky1(device, 1);

    const auto target = [&](VkFormat format) {
        return gamevk::Target(device.physical, device.device, format, kWidth, kHeight);
    };
    constexpr VkFormat half = VK_FORMAT_R16G16B16A16_SFLOAT;
    const gamevk::Target color = target(half), position = target(half), accum = target(half), scene = target(half),
                         depth = target(VK_FORMAT_D32_SFLOAT);
    gamevk::ForwardPass pass(device.physical, device.device);

    const auto draw = [&](Control control, bool rain) {
        fx::Scene s;
        fx::build(s, control, rain);
        const gamevk::LevelGpu geometry(device.physical, device.device, device.queue, device.family, s.level);
        gamevk::ForwardInputs in;
        in.forward = &s.forward;
        in.level = &geometry;
        in.levelTextures = &level;
        in.frameImages = &images;
        in.view = s.view;
        in.projection = s.projection;
        in.atmosphere = &s.atmosphere;
        in.time = s.time;
        in.rain = s.rain;
        in.skyBlend = s.skyBlend;
        in.position = position.sampledView();
        in.accum = accum.sampledView();
        in.scene = scene.sampledView();
        in.sky[0] = sky0.view;
        in.sky[1] = sky1.view;
        if (control == Control::CullNone)
            in.cull = VK_CULL_MODE_NONE;
        if (control == Control::DepthAlways)
            in.depthCompare = VK_COMPARE_OP_ALWAYS;

        constexpr auto colorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        constexpr auto depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        device.submit([&](VkCommandBuffer command) {
            const auto bands = [&](const gamevk::Target& t, const std::vector<fx::Band>& values) {
                t.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
                for (const fx::Band& b : values)
                {
                    VkClearValue value{};
                    std::memcpy(value.color.float32, b.value, sizeof(b.value));
                    prefill::apply(command, t, {{b.rect, value}});
                    t.transition(command, colorLayout, colorLayout);
                }
                t.transition(command, colorLayout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            };
            bands(position, fx::positionBands());
            bands(accum, fx::accumBands());
            bands(scene, fx::sceneBands());

            constexpr raster_fixture::Rect all{0, 0, kWidth, kHeight};
            VkClearValue background{}, world{}, nearer{};
            std::memcpy(background.color.float32, fx::kColor, sizeof(fx::kColor));
            world.depthStencil.depth = 1.f;
            nearer.depthStencil.depth = fx::kOccluderDepth;
            color.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
            depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, depthLayout);
            prefill::apply(command, color, {{all, background}});
            prefill::apply(command, depth, {{all, world}, {fx::kOccluder, nearer}});
            color.transition(command, colorLayout, colorLayout);
            depth.transition(command, depthLayout, depthLayout);
            pass.record(command, in, color, depth);
        });
        return std::pair{offscreen::readback(device, color, colorLayout),
            offscreen::readback(device, depth, depthLayout)};
    };
    const auto values = [](const std::vector<uint8_t>& bytes) {
        std::vector<std::array<float, 4>> out(bytes.size() / 8);
        for (size_t i = 0; i < out.size(); ++i)
            for (int c = 0; c < 4; ++c)
            {
                uint16_t h;
                std::memcpy(&h, &bytes[i * 8 + c * 2], 2);
                out[i][c] = raster_fixture::halfToFloat(h);
            }
        return out;
    };

    bool passed = true;
    uint64_t digest = 0;
    const auto score = [&](const char* label, bool rain) {
        fx::Scene s;
        fx::build(s, Control::None, rain);
        fx::Image want = fx::expected(s, tolerance);
        const auto first = draw(Control::None, rain);
        const uint32_t wrong = fx::differing(want, values(first.first), tolerance);
        std::printf("forward: %s covered=%zu unscored=%zu wrong=%u water=%zu vertex=%zu plane=%zu\n", label,
            want.covered, want.unscored, wrong, want.water, want.vertex, want.plane);
        passed &= !wrong && want.unscored <= want.covered * tolerance.maxUnscored;
        digest ^= offscreen::hash(first.first.data(), first.first.size());
        offscreen::write(device, std::string(label) + ".rgba16f", first.first.data(), first.first.size());
        offscreen::write(device, std::string(label) + "_expected.rgba32f", want.colour.data(),
            want.colour.size() * sizeof(want.colour[0]));
        return std::pair{std::move(want), first};
    };
    score("dry", false);
    const auto [want, first] = score("rain", true);
    for (uint32_t c = 1; c < static_cast<uint32_t>(Control::Count); ++c)
    {
        const Control control = static_cast<Control>(c);
        const uint32_t differ = fx::differing(want, values(draw(control, true).first), tolerance);
        const bool detected = differ >= tolerance.minControlPixels;
        std::printf("forward: control %s wrong=%u %s\n", fx::name(control), differ, detected ? "detected" : "MISSED");
        passed &= detected;
    }
    // The first frame again, depth included: nothing is written to it and the
    // controls leave no state behind.
    const auto again = draw(Control::None, true);
    passed &= again == first;
    for (uint32_t y = 0; y < kHeight; ++y)
        for (uint32_t x = 0; x < kWidth; ++x)
        {
            float d;
            std::memcpy(&d, &again.second[(size_t{y} * kWidth + x) * 4], 4);
            passed &= d == (fx::kOccluder.contains(x, y) ? fx::kOccluderDepth : 1.f);
        }
    return {passed, digest};
}
}

HOST_PASS(forward, run);
