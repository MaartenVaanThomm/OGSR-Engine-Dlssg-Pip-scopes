// Pass sun_disc: DeferredWeather draws a sky, the sun or moon disc and clouds over
// part of the disc. The disc has four colours (two opaque, two half-transparent)
// and a world transform that is neither identity nor centred. The scratch plane
// (before the 2.2 power) and the scene plane are compared with the CPU
// expectation. Planted faults: no disc, the disc after the clouds, the disc after
// the power, the moon with the sun's blend. Each fault must reproduce its own
// expected picture and differ from the right one.
// R4: eff_LensFlare->Render in dxEnvironmentRender::RenderSky, effects_sun.s
// (source alpha plus one) and effects_moon.s (no blending).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "deferred_weather.h"
#include "draw_common.h"
#include "level_weather.h"
#include "textures.h"

#include <algorithm>
#include <array>
#include <cmath>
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
constexpr uint8_t kSkyTexel[4]{120, 90, 60, 255}, kCloudTexel[4]{64, 80, 96, 96};
// 2x2, row by row: two opaque and two half-transparent texels.
constexpr uint8_t kDiscTexels[16]{200, 60, 40, 255, 40, 200, 60, 128, 60, 40, 200, 128, 220, 220, 120, 255};
constexpr uint32_t kSkyTint = pack(128, 128, 128, 0), kCloudColour = pack(220, 220, 220, 200);
constexpr float kDiscColour[4]{1.f, 0.8f, 0.6f, 0.8f};

float unit(uint32_t byte) { return static_cast<float>(byte) / 255.f; }

// World x 2..4, y -1..1 under discVp: pixels 8..39 across and 20..51 down. The
// clouds cover rows 0..31.
constexpr uint32_t kDiscX = 8, kDiscY = 20, kDiscSide = 32;
bool discAt(uint32_t x, uint32_t y)
{
    return x >= kDiscX && x < kDiscX + kDiscSide && y >= kDiscY && y < kDiscY + kDiscSide;
}
bool cloudAt(uint32_t y) { return y < 32; }

// Bilinear with wrap, as smp_base samples the 2x2 disc.
Colour discSample(uint32_t x, uint32_t y)
{
    const float s = (x + 0.5f - kDiscX) / kDiscSide * 2.f - 0.5f;
    const float t = (y + 0.5f - kDiscY) / kDiscSide * 2.f - 0.5f;
    const float fs = s - std::floor(s), ft = t - std::floor(t);
    const int i = static_cast<int>(std::floor(s)), j = static_cast<int>(std::floor(t));
    Colour out{};
    for (int dy = 0; dy < 2; ++dy)
        for (int dx = 0; dx < 2; ++dx)
        {
            const uint8_t* texel = kDiscTexels + 4 * ((((j + dy) & 1) * 2) + ((i + dx) & 1));
            const float weight = (dx ? fs : 1.f - fs) * (dy ? ft : 1.f - ft);
            for (int c = 0; c < 4; ++c)
                out[c] += weight * unit(texel[c]);
        }
    return out;
}

enum class Order { Right, NoDisc, AfterClouds, AfterPower };
enum class Blend { Add, Replace };

void drawDisc(Colour& out, uint32_t x, uint32_t y, Blend blend)
{
    if (!discAt(x, y))
        return;
    Colour source = discSample(x, y);
    for (int c = 0; c < 4; ++c)
        source[c] *= kDiscColour[c];
    if (blend == Blend::Replace)
    {
        out = source;
        return;
    }
    for (int c = 0; c < 3; ++c)
        out[c] += source[c] * source[3];
    out[3] += source[3] * source[3];
}

// The picture of one order and blend: R4's is Order::Right with the source's blend.
Colour expected(uint32_t x, uint32_t y, Order order, Blend blend, bool scene)
{
    Colour out{0, 0, 0, 0};
    for (int c = 0; c < 3; ++c)
        out[c] = unit(kSkyTexel[c]) * unit(128) * 1.7f;
    if (order == Order::Right)
        drawDisc(out, x, y, blend);
    if (cloudAt(y))
    {
        // Both cloud maps are the same texel.
        const float alpha = unit(200) * 2.f * unit(kCloudTexel[3]);
        for (int c = 0; c < 3; ++c)
            out[c] = unit(220) * 2.f * unit(kCloudTexel[c]) * alpha + out[c] * (1.f - alpha);
        out[3] = alpha;
    }
    if (order == Order::AfterClouds)
        drawDisc(out, x, y, blend);
    if (scene)
    {
        for (int c = 0; c < 3; ++c)
            out[c] = std::pow(std::max(out[c], 0.f), 2.2f);
        out[3] = 1.f;
    }
    if (order == Order::AfterPower)
        drawDisc(out, x, y, blend);
    return out;
}

level_texture::Image discImage()
{
    level_texture::Image image;
    image.width = image.height = 2;
    image.format = level_texture::Format::RGBA8;
    image.mips.push_back({2, 2, kDiscTexels, 8, 16});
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

offscreen::Outcome run(const offscreen::Device& device)
{
    const Tolerance tolerance = loadTolerance();
    gamevk::LightTargets targets(device.physical, device.device, nullptr);
    gamevk::Textures textures(device.physical, device.device, device.queue, device.family, 1, {});
    textures.upload(discImage());
    textures.seal();
    gamevk::DeferredWeather weather(device.physical, device.device, textures.samplerInfo(), nullptr);

    gamevk::SunDisc disc{};
    // Row vectors: x' = x/2 - 1.75, y' = y/2 - 0.125, z' = 0.5.
    float* vp = disc.viewProjection;
    vp[0] = 0.5f, vp[5] = 0.5f, vp[12] = -1.75f, vp[13] = -0.125f, vp[14] = 0.5f, vp[15] = 1.f;
    // The strip of level_flare::build: uv (0,0) (0,1) (1,0) (1,1).
    const float corners[4][4]{{2, 1, 3, 1}, {2, -1, 3, 1}, {4, 1, 3, 1}, {4, -1, 3, 1}};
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
        Blend source, drawn; // R4's blend for the source, and the one asked of the module
        gamevk::LightTargets::Raw plane;
    };
    using Raw = gamevk::LightTargets::Raw;
    constexpr Blend add = Blend::Add, replace = Blend::Replace;
    const Case cases[]{{"sun_scratch", Order::Right, add, add, Raw::Accum},
        {"sun_scene", Order::Right, add, add, Raw::Scene},
        {"moon_scratch", Order::Right, replace, replace, Raw::Accum},
        {"moon_scene", Order::Right, replace, replace, Raw::Scene},
        {"fault_no_disc", Order::NoDisc, add, add, Raw::Scene},
        {"fault_after_clouds", Order::AfterClouds, add, add, Raw::Accum},
        {"fault_after_power", Order::AfterPower, add, add, Raw::Scene},
        {"fault_moon_sun_blend", Order::Right, replace, add, Raw::Accum}};
    for (const Case& c : cases)
    {
        vkwsi::Frame frame;
        frame.extent = {kSize, kSize};
        frame.slot = targets.slot() == gamevk::LightTargets::kUnboundSlot ? 0 : targets.slot();
        frame.serial = ++serial;
        targets.prepare(frame, kSize, kSize, true);
        device.submit([&](VkCommandBuffer command) {
            frame.cmd = command;
            disc.blend = c.drawn == replace ? 1u : 0u;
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

        const bool planted = c.order != Order::Right || c.source != c.drawn;
        // wrong: against R4's picture. unlike: against the picture this case must give.
        uint32_t wrong = 0, unlike = 0;
        for (uint32_t y = 0; y < kSize; ++y)
            for (uint32_t x = 0; x < kSize; ++x)
            {
                const bool scene = c.plane == Raw::Scene;
                const Colour right = expected(x, y, Order::Right, c.source, scene);
                const Colour own = expected(x, y, c.order, c.drawn, scene);
                uint16_t half[4];
                std::memcpy(half, data.data() + (size_t{y} * kSize + x) * 8, 8);
                bool isRight = true, isOwn = true;
                for (int i = 0; i < 4; ++i)
                {
                    const float got = pass_common::fromHalf(half[i]);
                    const auto close = [&](float want) {
                        return std::fabs(got - want) <= tolerance.halfAbsolute + tolerance.halfRelative * std::fabs(want);
                    };
                    isRight &= close(right[i]);
                    isOwn &= close(own[i]);
                }
                wrong += !isRight;
                unlike += !isOwn;
            }
        const bool good = unlike == 0 && (planted ? wrong >= tolerance.minControl : wrong == 0);
        std::printf("sun_disc %s: wrong pixels %u, unlike its own picture %u (%s)\n", c.name, wrong, unlike,
            !good ? "FAIL" : planted ? "detected" : "ok");
        offscreen::write(device, std::string("sun_disc_") + c.name + ".raw", data.data(), data.size());
        digest = offscreen::hash(data.data(), data.size(), digest);
        passed &= good;
    }
    return {passed, digest};
}
}

HOST_PASS(sun_disc, run);
