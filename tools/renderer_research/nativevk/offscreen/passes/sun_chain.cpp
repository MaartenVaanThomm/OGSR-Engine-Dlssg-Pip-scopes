// Pass "sun_chain": game/sun_shadow draws the three cascades of the synthetic
// sun-shadow level and game/local_lights accumulates the sun from those very
// targets, both recorded into one command buffer. Compared with the CPU
// expectation of sun_chain_fixture.h at sun quality 0 and 1. Negative controls
// change what the passes are given and must be detected.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "level_gpu.h"
#include "local_harness.h"
#include "sun_chain_fixture.h"
#include "sun_shadow.h"

#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace
{
using namespace local_harness;
namespace fx = sun_chain_fixture;

enum class Fault { None, NoCasters, SwappedCascades, WrongCascade };

void upload(gamevk::Textures& textures, const std::vector<sun_fixture::Texture>& images)
{
    for (uint32_t id = 0; id < images.size(); ++id)
    {
        constexpr uint32_t edge = sun_fixture::kTextureEdge;
        level_texture::Image image{id, edge, edge, level_texture::Format::RGBA8, {}};
        image.mips.push_back({edge, edge, images[id].texels.data(), edge * 4, size_t{edge} * edge * 4});
        textures.upload(image);
    }
    textures.seal();
}

offscreen::Outcome run(const offscreen::Device& device)
{
    local_fixture::Tolerance light;
    sun_fixture::Tolerance depth;
    if (!local_fixture::load(LOCAL_LIGHTS_TOLERANCE, light) || !sun_fixture::load(SUN_SHADOW_TOLERANCE, depth))
        throw std::runtime_error("cannot read the tolerance files");

    sun_fixture::Scene scene;
    sun_fixture::build(scene, sun_fixture::Control::None);
    sun_fixture::Expected maps[3];
    for (uint32_t c = 0; c < 3; ++c)
        maps[c] = sun_fixture::expect(scene, c, depth);

    gamevk::Textures level(device.physical, device.device, device.queue, device.family, 2, {}),
        images(device.physical, device.device, device.queue, device.family, 1, {});
    upload(level, {sun_fixture::alphaTexture(), sun_fixture::wavesTexture()});
    upload(images, {sun_fixture::alphaTexture()});
    const gamevk::LevelGpu geometry(device.physical, device.device, device.queue, device.family, scene.level);

    const GBuffer data;
    const Plane id(device, VK_FORMAT_R32_UINT, data.id.data(), kPixels * 4),
        albedo(device, VK_FORMAT_R8G8B8A8_UNORM, data.albedo.data(), kPixels * 4),
        position(device, VK_FORMAT_R16G16B16A16_SFLOAT, data.position.data(), kPixels * 8);
    const std::vector<float> hardware(kPixels, 1.f - 0.1f / local_fixture::kReceiverZ);
    const Plane camera(device, VK_FORMAT_R32_SFLOAT, hardware.data(), kPixels * 4);
    const gamevk::Target out(device.physical, device.device, VK_FORMAT_R16G16B16A16_SFLOAT, kWidth, kHeight);
    gamevk::SunShadowPass shadowPass(device.physical, device.device);
    gamevk::LocalLightPass lightPass(device.physical, device.device);

    const float view[16]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    float projection[16]{};
    projection[0] = fx::kProjectionX;
    projection[5] = fx::kProjectionY;
    projection[10] = projection[11] = 1.f;
    projection[14] = -0.1f;
    constexpr float unscaledSun[4]{}; // material 0: nothing reads it

    const auto render = [&](uint32_t quality, Fault fault) {
        vk_frame::SunShadows drawn = scene.sun;
        if (fault == Fault::NoCasters)
            for (vk_frame::CasterGraph& graph : drawn.cascades)
                graph.order.count = 0;
        vk_frame::SunShadows received = scene.sun;
        fx::receive(received, quality);
        if (fault == Fault::WrongCascade)
            std::swap(received.volume[0], received.volume[1]);

        const gamevk::SunCasters casters{&drawn, &scene.wind, scene.meshes.data(),
            static_cast<uint32_t>(scene.meshes.size()), &geometry, &level, &images, scene.twoSidedStatic};
        device.submit([&](VkCommandBuffer command) {
            shadowPass.record(command, casters);
            gamevk::LocalLightInputs in;
            in.view = view;
            in.projection = projection;
            in.response = local_fixture::kResponse;
            in.sunActive = 1;
            in.sunColor = fx::kSunColor;
            in.sunDirection = fx::kSunDirection;
            in.unscaledSun = unscaledSun;
            in.sun = &received;
            for (uint32_t c = 0; c < 3; ++c)
                in.cascades[c] = shadowPass.cascade(c).sampledView();
            if (fault == Fault::SwappedCascades)
                std::swap(in.cascades[0], in.cascades[2]);
            in.cameraDepth = camera.view;
            in.objectId = id.view;
            in.albedoGloss = albedo.view;
            in.position = position.view;
            lightPass.record(command, in, out);
        });
        return offscreen::readback(device, out, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    };

    offscreen::Outcome outcome{true, offscreen::hash(nullptr, 0)};
    vk_frame::SunShadows received = scene.sun;
    fx::Expected expected[2];
    std::vector<uint8_t> first;
    for (uint32_t quality = 0; quality < 2; ++quality)
    {
        fx::receive(received, quality);
        expected[quality] = fx::expected(received, maps, quality, light);
        const fx::Expected& want = expected[quality];
        const std::vector<uint8_t> bytes = render(quality, Fault::None);
        const std::vector<float> measured = rgb(bytes);
        const size_t unscored = std::count(want.image.scored.begin(), want.image.scored.end(), uint8_t{0});
        const uint32_t wrong = local_fixture::differing(want.image, measured.data(), light);
        std::printf("sun_chain: quality %u unscored=%zu shadowed=%zu (%zu,%zu,%zu) wrong=%u\n", quality, unscored,
            want.shadowed, want.cascade[0], want.cascade[1], want.cascade[2], wrong);
        outcome.passed &= !wrong && unscored <= kPixels * light.maxUnscored;
        outcome.digest = offscreen::hash(bytes.data(), bytes.size(), outcome.digest);
        offscreen::write(device, "accum_q" + std::to_string(quality) + ".rgba16f", bytes.data(), bytes.size());
        if (!quality)
            first = bytes;
    }

    constexpr const char* names[] = {"none", "no_casters", "swapped_cascades", "wrong_cascade"};
    for (const Fault fault : {Fault::NoCasters, Fault::SwappedCascades, Fault::WrongCascade})
    {
        const std::vector<float> planted = rgb(render(0, fault));
        const uint32_t differ = local_fixture::differing(expected[0].image, planted.data(), light);
        const bool detected = differ >= light.minControlPixels;
        std::printf("sun_chain: control %s wrong=%u %s\n", names[static_cast<int>(fault)], differ,
            detected ? "detected" : "MISSED");
        outcome.passed &= detected;
    }
    const bool repeated = render(0, Fault::None) == first;
    std::printf("sun_chain: second render %s\n", repeated ? "byte-equal" : "DIFFERS");
    outcome.passed &= repeated;
    return outcome;
}
}

HOST_PASS(sun_chain, run);
