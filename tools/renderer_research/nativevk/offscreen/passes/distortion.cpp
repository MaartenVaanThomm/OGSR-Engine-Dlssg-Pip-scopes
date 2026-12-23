// Pass "distortion": the synthetic inputs of distortion_fixture.h through
// game/distortion.cpp. Every output pixel is compared exactly, then each
// planted fault must miss exactly as many pixels as the CPU model says.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "distortion.h"
#include "distortion_fixture.h"
#include "draw_common.h"

#include <cstdio>
#include <cstring>

namespace fx = distortion_fixture;
using pass_common::attachment;
using pass_common::fromHalf;

namespace
{
constexpr VkFormat kColor = VK_FORMAT_R16G16B16A16_SFLOAT, kMask = VK_FORMAT_R8G8B8A8_UNORM,
                   kPosition = VK_FORMAT_R32G32B32A32_SFLOAT;

std::vector<uint8_t> draw(const offscreen::Device& device, fx::Fault fault)
{
    const gamevk::Target mask(device.physical, device.device, kMask, fx::kSize, fx::kSize);
    const gamevk::Target position(device.physical, device.device, kPosition, fx::kSize, fx::kSize);
    const gamevk::Target scene(device.physical, device.device, kColor, fx::kSize, fx::kSize);
    const gamevk::Target output(device.physical, device.device, kColor, fx::kSize, fx::kSize);
    gamevk::Distortion distortion(device.physical, device.device, kColor,
        static_cast<VkCullModeFlags>(fault == fx::Fault::CullFront ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_BACK_BIT));
    distortion.prepare(mask.sampledView(), position.sampledView(), scene.sampledView(), {fx::kSize, fx::kSize});

    device.submit([&](VkCommandBuffer command) {
        constexpr VkImageLayout colorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea.extent = {fx::kSize, fx::kSize};
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = 1;
        // The inputs are constant over kTile squares: cleared one by one.
        const auto fill = [&](const gamevk::Target& target, const auto& value) {
            target.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
            const VkRenderingAttachmentInfo info = attachment(target, colorLayout, VK_ATTACHMENT_LOAD_OP_DONT_CARE);
            rendering.pColorAttachments = &info;
            vkCmdBeginRendering(command, &rendering);
            for (uint32_t y = 0; y < fx::kSize; y += fx::kTile)
                for (uint32_t x = 0; x < fx::kSize; x += fx::kTile)
                    pass_common::clearSquare(command, x, y, fx::kTile, VK_IMAGE_ASPECT_COLOR_BIT, value(x, y));
            vkCmdEndRendering(command);
            target.transition(command, colorLayout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        };
        fill(mask, [](uint32_t x, uint32_t y) {
            const auto t = fx::maskTexel(x, y);
            VkClearValue v{};
            for (int i = 0; i < 4; ++i)
                v.color.float32[i] = t[i] / 255.f;
            return v;
        });
        fill(position, [&](uint32_t x, uint32_t y) {
            VkClearValue v{};
            v.color = {{0.f, 0.f, fault == fx::Fault::NoDepthTest ? 10.f : fx::depthTexel(x, y), 1.f}};
            return v;
        });
        fill(scene, [](uint32_t x, uint32_t y) {
            const auto t = fx::sceneTexel(x, y);
            VkClearValue v{};
            v.color = {{t[0], t[1], t[2], t[3]}};
            return v;
        });
        output.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
        VkRenderingAttachmentInfo info = attachment(output, colorLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
        std::memcpy(info.clearValue.color.float32, fx::kOutputClear, sizeof(fx::kOutputClear));
        rendering.pColorAttachments = &info;
        vkCmdBeginRendering(command, &rendering);
        gamevk::setViewport(command, {fx::kSize, fx::kSize});
        distortion.record(command);
        vkCmdEndRendering(command);
    });
    return offscreen::readback(device, output, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
}

offscreen::Outcome run(const offscreen::Device& device)
{
    offscreen::Outcome outcome{true, offscreen::hash(nullptr, 0)};
    const struct
    {
        const char* name;
        fx::Fault fault;
    } cases[]{{"scored", fx::Fault::None}, {"no_depth", fx::Fault::NoDepthTest}, {"cull_front", fx::Fault::CullFront}};
    for (const auto& c : cases)
    {
        const std::vector<uint8_t> got = draw(device, c.fault);
        uint32_t pixels = 0;
        for (uint32_t y = 0; y < fx::kSize; ++y)
            for (uint32_t x = 0; x < fx::kSize; ++x)
            {
                uint16_t half[4];
                std::memcpy(half, got.data() + (size_t(y) * fx::kSize + x) * 8, 8);
                const std::array<float, 4> value{
                    fromHalf(half[0]), fromHalf(half[1]), fromHalf(half[2]), fromHalf(half[3])};
                pixels += value != fx::expected(x, y);
            }
        const uint32_t predicted = fx::differingPixels(c.fault);
        const bool ok = pixels == predicted && (c.fault == fx::Fault::None) == !pixels;
        std::printf("distortion: %s wrong_pixels=%u predicted=%u %s\n", c.name, pixels, predicted, ok ? "ok" : "BAD");
        outcome.passed &= ok;
        outcome.digest = offscreen::hash(got.data(), got.size(), outcome.digest);
        offscreen::write(device, std::string(c.name) + ".rgba16f", got.data(), got.size());
    }
    return outcome;
}
}

HOST_PASS(distortion, run);
