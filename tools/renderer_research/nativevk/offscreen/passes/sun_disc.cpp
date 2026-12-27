// Pass sun_disc: DeferredWeather draws a sky, the sun disc and clouds over half
// of the disc. The scratch plane (before the 2.2 power) and the scene plane are
// compared with the CPU expectation. Planted faults, against the unchanged
// expectation: no disc, the disc after the clouds, the disc after the power.
// R4: eff_LensFlare->Render in dxEnvironmentRender::RenderSky, effects_sun.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "deferred_weather.h"
#include "draw_common.h"
#include "level_weather.h"
#include "textures.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>

namespace
{
constexpr uint32_t kSize = 64;
using Colour = std::array<float, 4>;

struct Tolerance
{
    float halfAbsolute, halfRelative, minControl;
};
Tolerance loadTolerance()
{
    std::ifstream file(SUN_DISC_TOLERANCE);
    std::map<std::string, float> values;
    for (std::string line; std::getline(file, line);)
    {
        std::istringstream in(line);
        std::string key;
        float value = 0;
        if (in >> key && key[0] != '#' && in >> value)
            values[key] = value;
    }
    return {values.at("half_absolute"), values.at("half_relative"), values.at("min_control_pixels")};
}

constexpr uint32_t pack(uint32_t r, uint32_t g, uint32_t b, uint32_t a) { return r | g << 8 | b << 16 | a << 24; }

// Inputs, all as bytes so that the expectation is exact.
constexpr uint8_t kSkyTexel[4]{120, 90, 60, 255}, kCloudTexel[4]{64, 80, 96, 96}, kDiscTexel[4]{200, 180, 140, 192};
constexpr uint32_t kSkyTint = pack(128, 128, 128, 0), kCloudColour = pack(220, 220, 220, 200);
constexpr float kDiscColour[4]{1.f, 0.8f, 0.6f, 0.8f};

float unit(uint32_t byte) { return static_cast<float>(byte) / 255.f; }

// The disc covers pixels 16..47 both ways; the clouds cover rows 0..31.
bool discAt(uint32_t x, uint32_t y) { return x >= 16 && x < 48 && y >= 16 && y < 48; }
bool cloudAt(uint32_t y) { return y < 32; }

// The scratch plane in R4's order: sky, disc, clouds.
Colour expectedScratch(uint32_t x, uint32_t y)
{
    Colour out{0, 0, 0, 0};
    for (int c = 0; c < 3; ++c)
        out[c] = unit(kSkyTexel[c]) * unit(128) * 1.7f;
    if (discAt(x, y))
    {
        const float alpha = unit(kDiscTexel[3]) * kDiscColour[3];
        for (int c = 0; c < 3; ++c)
            out[c] += unit(kDiscTexel[c]) * kDiscColour[c] * alpha;
        out[3] += alpha * alpha;
    }
    if (cloudAt(y))
    {
        // Both cloud maps are the same texel.
        const float alpha = unit(200) * 2.f * unit(kCloudTexel[3]);
        for (int c = 0; c < 3; ++c)
            out[c] = unit(220) * 2.f * unit(kCloudTexel[c]) * alpha + out[c] * (1.f - alpha);
        out[3] = alpha;
    }
    return out;
}

Colour expectedScene(uint32_t x, uint32_t y)
{
    Colour out = expectedScratch(x, y);
    for (int c = 0; c < 3; ++c)
        out[c] = std::pow(std::max(out[c], 0.f), 2.2f);
    out[3] = 1.f;
    return out;
}

level_texture::Image texture(const uint8_t (&texel)[4])
{
    level_texture::Image image;
    image.width = image.height = 1;
    image.format = level_texture::Format::RGBA8;
    image.mips.push_back({1, 1, texel, 4, 4});
    return image;
}

// A weather packet whose matrices are the identity: positions are clip space.
struct Packet
{
    std::array<level_weather::Vertex, 12> sky{};
    std::array<uint16_t, 60> skyIndices{};
    std::array<level_weather::Vertex, 4> dome{};
    std::array<uint16_t, 6> domeIndices{0, 1, 2, 2, 1, 3};
    std::array<uint8_t, 24> skyFaces{};
    vk_game::DeferredWeatherImage images[2]{};
    vk_game::DeferredPacket packet{};

    Packet()
    {
        const float corner[4][2]{{-1, 1}, {1, 1}, {-1, -1}, {1, -1}};
        for (uint32_t i = 0; i < 12; ++i)
            sky[i] = {{corner[i % 4][0], corner[i % 4][1], 0.5f}, {0, 1, 0}};
        const uint16_t quad[6]{0, 1, 2, 2, 1, 3}; // the other 54 stay degenerate
        std::copy_n(quad, 6, skyIndices.begin());
        // y = 1 gives the cloud alpha factor 1; z becomes the screen height: the top half.
        const float cloud[4][2]{{-1, 1}, {1, 1}, {-1, 0}, {1, 0}};
        for (uint32_t i = 0; i < 4; ++i)
            dome[i] = {{cloud[i][0], 1.f, cloud[i][1]}, {0, 0, 0}};
        for (uint32_t i = 0; i < 24; ++i)
            skyFaces[i] = kSkyTexel[i % 4];
        images[0] = {"sky", 3, static_cast<uint32_t>(level_weather::Format::RGBA8), 1, true,
            level_weather::hashBytes(skyFaces.data(), skyFaces.size()), skyFaces.data(), skyFaces.size()};
        images[1] = {"cloud", 5, static_cast<uint32_t>(level_weather::Format::RGBA8), 1, false,
            level_weather::hashBytes(kCloudTexel, 4), kCloudTexel, 4};

        packet.generation = packet.weatherGeneration = 1;
        packet.weatherActive = packet.weatherClouds = true;
        for (auto* layer : {&packet.weatherSky, &packet.weatherDome})
            layer->wvp[0] = layer->wvp[5] = layer->wvp[10] = layer->wvp[15] = 1.f;
        // Screen y of a dome vertex comes from z.
        packet.weatherDome.wvp[5] = 0.f, packet.weatherDome.wvp[9] = 1.f, packet.weatherDome.wvp[10] = 0.f;
        packet.weatherSky.color = kSkyTint;
        packet.weatherSky.vertices = sky.data(), packet.weatherSky.vertexCount = 12;
        packet.weatherSky.indices = skyIndices.data(), packet.weatherSky.indexCount = 60;
        packet.weatherSky.images[0] = packet.weatherSky.images[1] = 0;
        packet.weatherDome.color = kCloudColour;
        packet.weatherDome.vertices = dome.data(), packet.weatherDome.vertexCount = 4;
        packet.weatherDome.indices = domeIndices.data(), packet.weatherDome.indexCount = 6;
        packet.weatherDome.images[0] = packet.weatherDome.images[1] = 1;
        packet.weatherEnvironment[0] = packet.weatherEnvironment[1] = 0;
        packet.weatherImages = images, packet.weatherImageCount = 2;
    }
};

enum class Order { Right, NoDisc, AfterClouds, AfterPower };

offscreen::Outcome run(const offscreen::Device& device)
{
    const Tolerance tolerance = loadTolerance();
    gamevk::DeferredWeather weather(device.physical, device.device, nullptr);
    gamevk::LightTargets targets(device.physical, device.device, nullptr);
    gamevk::Textures textures(device.physical, device.device, device.queue, device.family, 1, {});
    textures.upload(texture(kDiscTexel));
    textures.seal();

    gamevk::SunDisc disc{};
    disc.viewProjection[0] = disc.viewProjection[5] = disc.viewProjection[10] = disc.viewProjection[15] = 1.f;
    // The strip of level_flare::build: uv (0,0) (0,1) (1,0) (1,1).
    const float corners[4][4]{{-.5f, .5f, .5f, 1}, {-.5f, -.5f, .5f, 1}, {.5f, .5f, .5f, 1}, {.5f, -.5f, .5f, 1}};
    std::memcpy(disc.corners, corners, sizeof(corners));
    std::memcpy(disc.color, kDiscColour, sizeof(kDiscColour));
    disc.image = textures.view(0);
    disc.sampler = textures.sampler();

    const Packet packet;
    uint64_t serial = 0, digest = 14695981039346656037ULL;
    bool passed = true;
    struct Case
    {
        const char* name;
        Order order;
        gamevk::LightTargets::Raw plane;
    };
    using Raw = gamevk::LightTargets::Raw;
    const Case cases[]{{"scratch", Order::Right, Raw::Accum}, {"scene", Order::Right, Raw::Scene},
        {"fault_no_disc", Order::NoDisc, Raw::Scene}, {"fault_after_clouds", Order::AfterClouds, Raw::Accum},
        {"fault_after_power", Order::AfterPower, Raw::Scene}};
    for (const Case& c : cases)
    {
        vkwsi::Frame frame;
        frame.extent = {kSize, kSize};
        frame.slot = targets.slot() == gamevk::LightTargets::kUnboundSlot ? 0 : targets.slot();
        frame.serial = ++serial;
        targets.prepare(frame, kSize, kSize, true);
        device.submit([&](VkCommandBuffer command) {
            frame.cmd = command;
            targets.beginFrame(command);
            weather.record(frame, targets, packet.packet, c.order == Order::Right ? &disc : nullptr);
            using Plane = gamevk::LightTargets::Plane;
            if (c.order == Order::AfterClouds || c.order == Order::AfterPower)
            {
                const Plane plane = c.order == Order::AfterClouds ? Plane::Accum : Plane::Scene;
                targets.toAttachment(command, plane);
                weather.drawSunDisc(command, frame.slot, targets.view(plane), frame.extent, disc);
            }
            targets.stageCopies(frame, command);
        });
        std::array<std::vector<uint8_t>, gamevk::LightTargets::rawCount> raw;
        targets.drain(frame, raw);
        const std::vector<uint8_t>& data = raw[static_cast<uint32_t>(c.plane)];
        if (data.size() != size_t{kSize} * kSize * 8)
            throw std::runtime_error("sun_disc: plane size");

        uint32_t wrong = 0;
        for (uint32_t y = 0; y < kSize; ++y)
            for (uint32_t x = 0; x < kSize; ++x)
            {
                const Colour expected = c.plane == Raw::Accum ? expectedScratch(x, y) : expectedScene(x, y);
                uint16_t half[4];
                std::memcpy(half, data.data() + (size_t{y} * kSize + x) * 8, 8);
                bool equal = true;
                for (int i = 0; i < 4; ++i)
                    equal &= std::fabs(pass_common::fromHalf(half[i]) - expected[i]) <=
                        tolerance.halfAbsolute + tolerance.halfRelative * std::fabs(expected[i]);
                wrong += !equal;
            }
        const bool good = c.order == Order::Right ? wrong == 0 : wrong >= tolerance.minControl;
        std::printf("sun_disc %s: wrong pixels %u (%s)\n", c.name, wrong,
            c.order == Order::Right ? (good ? "ok" : "FAIL") : (good ? "detected" : "NOT DETECTED"));
        offscreen::write(device, std::string("sun_disc_") + c.name + ".raw", data.data(), data.size());
        digest = offscreen::hash(data.data(), data.size(), digest);
        passed &= good;
    }
    return {passed, digest};
}
}

HOST_PASS(sun_disc, run);
