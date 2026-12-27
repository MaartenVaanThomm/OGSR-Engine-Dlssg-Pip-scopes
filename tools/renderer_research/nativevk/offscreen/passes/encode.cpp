// Pass "encode": game/scene_encode over four linear colours (below 1, above 1,
// negative, a plain one), then an alpha particle blended on the encoded scene,
// as R4 does. Planted faults, each run on the GPU: blended on linear values and
// encoded afterwards; encoded twice.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "draw_common.h"
#include "n7_spv.h"
#include "particle_spv.h"
#include "particle_uv_fixture.h"
#include "particles.h"
#include "scene_encode.h"
#include "textures.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>

namespace
{
namespace fx = particles_fixture;
namespace ux = particle_uv_fixture;
constexpr VkFormat kScene = VK_FORMAT_R16G16B16A16_SFLOAT, kMask = VK_FORMAT_R8G8B8A8_UNORM,
                   kDepth = VK_FORMAT_D32_SFLOAT, kPosition = VK_FORMAT_R32G32B32A32_SFLOAT;
constexpr uint32_t kSize = 64, kHalf = kSize / 2;
constexpr float kLinear[4][4]{{0.02f, 0.18f, 0.5f, 0.25f}, {1.f, 2.f, 4.f, 1.f}, {-0.5f, 0.f, 0.001f, 0.5f},
    {0.25f, 0.5f, 0.75f, 1.f}};
constexpr uint8_t kSprite[4]{128, 64, 255, 128};

enum class Order
{
    Right,       // encode, blend
    BlendLinear, // blend, encode
    Twice        // encode, encode, blend
};

float encodeValue(float c) { return std::pow(std::max(c, 0.f), 1.f / 2.2f); }

offscreen::Outcome run(const offscreen::Device& device)
{
    float absolute = -1, relative = -1;
    uint32_t minControl = 0;
    {
        std::ifstream file(ENCODE_TOLERANCE);
        for (std::string key; file >> key;)
            if (key == "absolute") file >> absolute;
            else if (key == "relative") file >> relative;
            else if (key == "min_control_pixels") file >> minControl;
            else std::getline(file, key);
        if (absolute < 0 || relative < 0 || !minControl)
            throw std::runtime_error("cannot read the tolerance file");
    }

    gamevk::Textures textures(device.physical, device.device, device.queue, device.family, 1,
        level_texture::Sampler{});
    level_texture::Image image{0, 1, 1, level_texture::Format::RGBA8, {}};
    image.mips.push_back({1, 1, kSprite, 4, 4});
    textures.upload(image);
    textures.seal();

    const auto vertices = ux::quad();
    const vk_frame::ParticleDraw particle{vertices.data(), 4, 0,
        static_cast<uint32_t>(level_particles::Phase::Sorted), static_cast<uint32_t>(level_particles::Blend::Alpha),
        0, 0};
    const vk_frame::PassItem item{0, static_cast<uint32_t>(vk_frame::ItemKind::Particle), 0};
    vk_frame::Blended blended{};
    blended.particles = &particle;
    blended.particleCount = 1;
    blended.sorted = {&item, 1, 0};
    blended.fogPlane[3] = 1.f;

    const gamevk::Target color(device.physical, device.device, kScene, kSize, kSize);
    const gamevk::Target depth(device.physical, device.device, kDepth, kSize, kSize);
    const gamevk::Target position(device.physical, device.device, kPosition, kSize, kSize);
    gamevk::SceneEncode sceneEncode(device.physical, device.device, kScene);
    gamevk::Particles particles(device.physical, device.device, 0.f,
        {{n7_spv::particle_VSMain, "VSMain"}, {particle_spv::PSMain, "PSMain"},
            {n7_spv::particle_PSDistort, "PSDistort"}},
        kScene, kMask, kDepth);
    particles.prepare(blended, textures, 1, position.sampledView(), fx::kViewProjection);

    const auto draw = [&](Order order, bool blend) {
        device.submit([&](VkCommandBuffer command) {
            constexpr auto colorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            constexpr auto depthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            color.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
            position.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
            depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, depthLayout);
            VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
            rendering.renderArea.extent = {kSize, kSize};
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
            vkCmdBeginRendering(command, &rendering);
            for (uint32_t i = 0; i < 4; ++i)
            {
                VkClearValue value{};
                std::memcpy(value.color.float32, kLinear[i], sizeof(kLinear[i]));
                pass_common::clearSquare(command, (i & 1) * kHalf, (i / 2) * kHalf, kHalf, VK_IMAGE_ASPECT_COLOR_BIT,
                    value);
            }
            vkCmdEndRendering(command);

            const auto doEncode = [&] { sceneEncode.record(command, color.image(), color.view(), {kSize, kSize}); };
            const auto doBlend = [&] {
                if (!blend)
                    return;
                color.transition(command, colorLayout, colorLayout);
                auto loaded = pass_common::attachment(color, colorLayout, VK_ATTACHMENT_LOAD_OP_LOAD);
                auto tested = pass_common::attachment(depth, depthLayout, VK_ATTACHMENT_LOAD_OP_CLEAR);
                tested.clearValue.depthStencil = {1.f, 0};
                rendering.pColorAttachments = &loaded;
                rendering.pDepthAttachment = &tested;
                vkCmdBeginRendering(command, &rendering);
                gamevk::setViewport(command, {kSize, kSize});
                particles.record(command, gamevk::Particles::Stage::Scene);
                vkCmdEndRendering(command);
                color.transition(command, colorLayout, colorLayout);
            };
            // sceneEncode keeps one descriptor set and copy, so encoding twice in
            // one command buffer is the same work twice.
            if (order == Order::BlendLinear)
            {
                doBlend();
                doEncode();
            }
            else
            {
                doEncode();
                if (order == Order::Twice)
                    doEncode();
                doBlend();
            }
        });
        return offscreen::readback(device, color, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    };
    // Pixels outside the tolerance of the right order's expectation.
    const auto wrong = [&](const std::vector<uint8_t>& got, bool blend) {
        uint32_t count = 0;
        for (uint32_t y = 0; y < kSize; ++y)
            for (uint32_t x = 0; x < kSize; ++x)
            {
                const float* linear = kLinear[(y / kHalf) * 2 + x / kHalf];
                const float alpha = blend ? kSprite[3] / 255.f : 0.f;
                uint16_t half[4];
                std::memcpy(half, got.data() + (size_t(y) * kSize + x) * 8, 8);
                bool match = true;
                for (int k = 0; k < 4; ++k)
                {
                    const float want =
                        k == 3 ? linear[3] : kSprite[k] / 255.f * alpha + encodeValue(linear[k]) * (1 - alpha);
                    match &= std::abs(pass_common::fromHalf(half[k]) - want) <= absolute + relative * std::abs(want);
                }
                count += !match;
            }
        return count;
    };

    const std::vector<uint8_t> encoded = draw(Order::Right, false), blendedImage = draw(Order::Right, true);
    const uint32_t encodedWrong = wrong(encoded, false), blendedWrong = wrong(blendedImage, true);
    std::printf("encode: encoded wrong=%u blended wrong=%u\n", encodedWrong, blendedWrong);
    bool passed = !encodedWrong && !blendedWrong;
    const struct
    {
        Order order;
        bool blend;
        const char* name;
    } controls[]{{Order::BlendLinear, true, "blend_on_linear"}, {Order::Twice, false, "encode_twice"},
        {Order::Twice, true, "encode_twice_blended"}};
    for (const auto& c : controls)
    {
        const uint32_t count = wrong(draw(c.order, c.blend), c.blend);
        std::printf("encode: control %s wrong=%u %s\n", c.name, count, count >= minControl ? "detected" : "MISSED");
        passed &= count >= minControl;
    }
    offscreen::write(device, "encoded.rgba16f", encoded.data(), encoded.size());
    offscreen::write(device, "blended.rgba16f", blendedImage.data(), blendedImage.size());
    return {passed, offscreen::hash(blendedImage.data(), blendedImage.size(),
                        offscreen::hash(encoded.data(), encoded.size()))};
}
}

HOST_PASS(encode, run);
