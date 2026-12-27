// Pass "weather_mips": game/deferred_weather draws a cloud quad whose texture is
// pure red in level 0 and pure green in every further level, so the weather
// snapshot says which levels were sampled. A strongly minified quad must be all
// green; a quad at two texels a pixel must follow the sampler's mip bias. The
// planted faults are the old packet (level 0 only) and the old constant sampler
// that stopped at level 0.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "deferred_weather.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <stdexcept>

namespace
{
constexpr uint32_t kSize = 64;
constexpr uint32_t kTexture = 64;
constexpr uint32_t kLevels = 7;

std::map<std::string, float> tolerances()
{
    std::ifstream file(WEATHER_MIPS_TOLERANCE);
    std::map<std::string, float> out;
    std::string line;
    while (std::getline(file, line))
    {
        char name[64]{};
        float value = 0;
        if (!line.empty() && line[0] != '#' && sscanf_s(line.c_str(), "%63s %f", name, 64u, &value) == 2)
            out[name] = value;
    }
    if (!out.count("max_error") || !out.count("max_wrong_pixels") || !out.count("min_control_pixels"))
        throw std::runtime_error("cannot read the tolerance file");
    return out;
}

float half(const uint8_t* at)
{
    uint16_t h;
    std::memcpy(&h, at, 2);
    const int exponent = (h >> 10) & 31;
    const float mantissa = static_cast<float>(h & 1023);
    const float value = exponent ? std::ldexp(1024.f + mantissa, exponent - 25) : std::ldexp(mantissa, -24);
    return h & 0x8000 ? -value : value;
}

struct Texels
{
    std::vector<uint8_t> bytes;
    std::vector<uint8_t> mips;
};

// RGBA8 at half alpha, so the two cloud samples add up to alpha 1.
Texels cloudTexels(uint32_t faces, uint32_t edge, uint32_t levels)
{
    Texels t;
    for (uint32_t face = 0; face < faces; ++face)
        for (uint32_t level = 0; level < levels; ++level)
        {
            std::vector<uint8_t>& out = level ? t.mips : t.bytes;
            const uint32_t side = edge >> level;
            for (uint32_t i = 0; i < side * side; ++i)
                out.insert(out.end(), {uint8_t(level ? 0 : 255), uint8_t(level ? 255 : 0), 0, 128});
        }
    return t;
}

vk_game::DeferredWeatherImage describe(const char* name, const Texels& t, uint32_t edge, bool cube, uint32_t levels)
{
    vk_game::DeferredWeatherImage image{};
    image.name = name;
    image.nameBytes = static_cast<uint32_t>(std::strlen(name));
    image.format = static_cast<uint32_t>(level_weather::Format::RGBA8);
    image.edge = edge;
    image.cube = cube;
    image.hash = level_weather::hashBytes(t.bytes.data(), t.bytes.size());
    image.bytes = t.bytes.data();
    image.byteCount = static_cast<uint32_t>(t.bytes.size());
    image.extraLevels = levels - 1;
    image.mips = levels > 1 ? t.mips.data() : nullptr;
    image.mipByteCount = levels > 1 ? static_cast<uint32_t>(t.mips.size()) : 0u;
    return image;
}

// Red and green of the whole snapshot when the dome covers it. reach: the quad
// spans [-reach, reach] in x and z, and the cloud UVs are 0.7 and 2.8 times that.
std::vector<uint8_t> draw(const offscreen::Device& device, float reach, float bias, bool mips, bool level0Only)
{
    VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sampler.mipLodBias = bias;
    sampler.maxLod = level0Only ? 0.f : VK_LOD_CLAMP_NONE;
    gamevk::DeferredWeather weather(device.physical, device.device, sampler, nullptr);
    gamevk::LightTargets targets(device.physical, device.device, nullptr);

    // Black sky cubes with further levels, so their upload runs too.
    Texels black = cloudTexels(6, 4, 3);
    for (std::vector<uint8_t>* bytes : {&black.bytes, &black.mips})
        for (size_t i = 0; i < bytes->size(); i += 4)
            (*bytes)[i] = (*bytes)[i + 1] = 0;
    const Texels cloud = cloudTexels(1, kTexture, kLevels);
    const vk_game::DeferredWeatherImage images[2]{describe("sky\\black", black, 4, true, 3),
        describe("sky\\cloud", cloud, kTexture, false, mips ? kLevels : 1u)};

    const level_weather::Vertex skyVertices[12]{{{0, 0, 1}, {0, 0, 1}}, {{0, 0, 1}, {0, 0, 1}},
        {{0, 0, 1}, {0, 0, 1}}, {{0, 0, 1}, {0, 0, 1}}, {{0, 0, 1}, {0, 0, 1}}, {{0, 0, 1}, {0, 0, 1}},
        {{0, 0, 1}, {0, 0, 1}}, {{0, 0, 1}, {0, 0, 1}}, {{0, 0, 1}, {0, 0, 1}}, {{0, 0, 1}, {0, 0, 1}},
        {{0, 0, 1}, {0, 0, 1}}, {{0, 0, 1}, {0, 0, 1}}};
    const uint16_t skyIndices[60]{};
    level_weather::Vertex dome[4]{};
    const float corners[4][2]{{-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
    for (int i = 0; i < 4; ++i)
        dome[i].position[0] = corners[i][0] * reach, dome[i].position[1] = 1.f,
        dome[i].position[2] = corners[i][1] * reach;
    const uint16_t domeIndices[6]{0, 1, 2, 2, 1, 3};

    vk_game::DeferredPacket packet{};
    packet.weatherActive = true;
    packet.weatherClouds = true;
    packet.generation = packet.weatherGeneration = 1;
    packet.weatherImages = images;
    packet.weatherImageCount = 2;
    packet.weatherSky.vertices = skyVertices;
    packet.weatherSky.vertexCount = 12;
    packet.weatherSky.indices = skyIndices;
    packet.weatherSky.indexCount = 60;
    packet.weatherSky.color = 0xff000000u;
    packet.weatherSky.images[0] = packet.weatherSky.images[1] = 0;
    packet.weatherEnvironment[0] = packet.weatherEnvironment[1] = 0;
    // Row vectors: x to clip x, z to clip y, y dropped.
    const float wvp[16]{1.f / reach, 0, 0, 0, 0, 0, 0, 0, 0, 1.f / reach, 0, 0, 0, 0, 0.5f, 1};
    std::memcpy(packet.weatherSky.wvp, wvp, sizeof(wvp));
    std::memcpy(packet.weatherDome.wvp, wvp, sizeof(wvp));
    packet.weatherDome.vertices = dome;
    packet.weatherDome.vertexCount = 4;
    packet.weatherDome.indices = domeIndices;
    packet.weatherDome.indexCount = 6;
    packet.weatherDome.color = 0xffffffffu;
    packet.weatherDome.images[0] = packet.weatherDome.images[1] = 1;

    gamevk::DeferredWeather::validate(packet); // the fixture itself must be a legal packet
    vkwsi::Frame frame{};
    frame.extent = {kSize, kSize};
    frame.serial = 1;
    targets.prepare(frame, kSize, kSize, true);
    device.submit([&](VkCommandBuffer command) {
        frame.cmd = command;
        targets.beginFrame(command);
        targets.toSampled(command, gamevk::LightTargets::Plane::Albedo);
        targets.toSampled(command, gamevk::LightTargets::Plane::Position);
        weather.record(frame, targets, packet, nullptr);
        targets.stageCopies(frame, command);
    });
    std::array<std::vector<uint8_t>, gamevk::LightTargets::rawCount> raw;
    targets.drain(frame, raw);
    return raw[static_cast<size_t>(gamevk::LightTargets::Raw::Weather)];
}

uint32_t wrong(const std::vector<uint8_t>& raw, float red, float green, float error)
{
    if (raw.size() != size_t{kSize} * kSize * 8)
        throw std::runtime_error("weather snapshot size");
    uint32_t count = 0;
    for (size_t i = 0; i < size_t{kSize} * kSize; ++i)
    {
        const uint8_t* texel = raw.data() + i * 8;
        count += std::fabs(half(texel) - red) > error || std::fabs(half(texel + 2) - green) > error ||
            std::fabs(half(texel + 4)) > error;
    }
    return count;
}

// T02, not part of the digest: one weather instance over several images (so later
// draws meet its cache), every cube face in its own colour under a real sky quad,
// and BC1 and BC3 clouds of 4x4, 2x2 and 1x1 with one colour a level. Sky cubes
// sample level 0 only (R06), so their further levels are not observable here.
using Rgb = std::array<float, 3>;
constexpr Rgb kFaces[6]{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0}, {0, 1, 1}, {1, 0, 1}};
constexpr Rgb kLevelColour[3]{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};

// One solid BC1 block (index 0 everywhere), with BC3's alpha block of 128 first.
void block(std::vector<uint8_t>& out, bool bc3, const Rgb& colour)
{
    const uint16_t c = static_cast<uint16_t>((colour[0] > 0 ? 0xf800 : 0) | (colour[1] > 0 ? 0x07e0 : 0) |
        (colour[2] > 0 ? 0x001f : 0));
    if (bc3)
        out.insert(out.end(), {128, 128, 0, 0, 0, 0, 0, 0});
    const uint8_t lo = static_cast<uint8_t>(c), hi = static_cast<uint8_t>(c >> 8);
    out.insert(out.end(), {lo, hi, lo, hi, 0, 0, 0, 0});
}

uint32_t differingPixels(const std::vector<uint8_t>& raw, const Rgb& want, float error)
{
    if (raw.size() != size_t{kSize} * kSize * 8)
        throw std::runtime_error("weather snapshot size");
    uint32_t count = 0;
    for (size_t i = 0; i < size_t{kSize} * kSize; ++i)
    {
        const uint8_t* texel = raw.data() + i * 8;
        bool bad = false;
        for (int ch = 0; ch < 3; ++ch)
            bad |= !(std::fabs(half(texel + ch * 2) - want[ch]) <= error);
        count += bad;
    }
    return count;
}

bool runChains(const offscreen::Device& device, float error, float maxWrong, float minControl)
{
    VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sampler.maxLod = VK_LOD_CLAMP_NONE;
    gamevk::DeferredWeather weather(device.physical, device.device, sampler, nullptr);
    gamevk::LightTargets targets(device.physical, device.device, nullptr);
    uint64_t serial = 0;

    Texels sky;
    for (const Rgb& face : kFaces)
    {
        for (uint32_t i = 0; i < 16; ++i)
            sky.bytes.insert(sky.bytes.end(), {uint8_t(face[0] * 255), uint8_t(face[1] * 255),
                uint8_t(face[2] * 255), 255});
        sky.mips.insert(sky.mips.end(), (4 + 1) * 4, 255);
    }
    struct Cloud
    {
        Texels texels;
        vk_game::DeferredWeatherImage image;
    };
    const auto cloud = [](const char* name, bool bc3, bool swapped) {
        Cloud out;
        block(out.texels.bytes, bc3, kLevelColour[0]);
        block(out.texels.mips, bc3, kLevelColour[swapped ? 2 : 1]);
        block(out.texels.mips, bc3, kLevelColour[swapped ? 1 : 2]);
        out.image = describe(name, out.texels, 4, false, 3);
        out.image.format = static_cast<uint32_t>(bc3 ? level_weather::Format::BC3 : level_weather::Format::BC1);
        return out;
    };

    // face < 0: the clouds over a black sky colour; else the sky alone on that face.
    const auto render = [&](const vk_game::DeferredWeatherImage& cloudImage, float reach, int face) {
        const vk_game::DeferredWeatherImage images[2]{describe("sky\\faces", sky, 4, true, 3), cloudImage};
        const bool clouds = face < 0;
        const float corners[4][2]{{-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
        level_weather::Vertex skyVertices[12]{}, dome[4]{};
        for (int i = 0; i < 4; ++i)
        {
            dome[i].position[0] = skyVertices[i].position[0] = corners[i][0] * reach;
            dome[i].position[1] = skyVertices[i].position[1] = 1.f;
            dome[i].position[2] = skyVertices[i].position[2] = corners[i][1] * reach;
        }
        for (level_weather::Vertex& vertex : skyVertices)
        {
            const int f = clouds ? 4 : face;
            vertex.direction[f / 2] = f % 2 ? -1.f : 1.f;
        }
        const uint16_t skyIndices[60]{0, 1, 2, 2, 1, 3, 0, 2, 1, 2, 3, 1}; // both windings
        const uint16_t domeIndices[6]{0, 1, 2, 2, 1, 3};

        vk_game::DeferredPacket packet{};
        packet.weatherActive = true;
        packet.weatherClouds = clouds;
        packet.generation = packet.weatherGeneration = 1;
        packet.weatherImages = images;
        packet.weatherImageCount = clouds ? 2 : 1;
        packet.weatherSky.vertices = skyVertices;
        packet.weatherSky.vertexCount = 12;
        packet.weatherSky.indices = skyIndices;
        packet.weatherSky.indexCount = 60;
        packet.weatherSky.color = face < 0 ? 0xff000000u : 0x00ffffffu;
        packet.weatherSky.images[0] = packet.weatherSky.images[1] = 0;
        packet.weatherEnvironment[0] = packet.weatherEnvironment[1] = 0;
        const float wvp[16]{1.f / reach, 0, 0, 0, 0, 0, 0, 0, 0, 1.f / reach, 0, 0, 0, 0, 0.5f, 1};
        std::memcpy(packet.weatherSky.wvp, wvp, sizeof(wvp));
        std::memcpy(packet.weatherDome.wvp, wvp, sizeof(wvp));
        if (clouds)
        {
            packet.weatherDome.vertices = dome;
            packet.weatherDome.vertexCount = 4;
            packet.weatherDome.indices = domeIndices;
            packet.weatherDome.indexCount = 6;
        }
        packet.weatherDome.color = 0xffffffffu;
        packet.weatherDome.images[0] = packet.weatherDome.images[1] =
            clouds ? 1u : vk_game::deferredImageUnused;

        gamevk::DeferredWeather::validate(packet); // the fixture itself must be a legal packet
        vkwsi::Frame frame{};
        frame.extent = {kSize, kSize};
        frame.serial = ++serial;
        targets.prepare(frame, kSize, kSize, true);
        device.submit([&](VkCommandBuffer command) {
            frame.cmd = command;
            targets.beginFrame(command);
            targets.toSampled(command, gamevk::LightTargets::Plane::Albedo);
            targets.toSampled(command, gamevk::LightTargets::Plane::Position);
            weather.record(frame, targets, packet, nullptr);
            targets.stageCopies(frame, command);
        });
        std::array<std::vector<uint8_t>, gamevk::LightTargets::rawCount> raw;
        targets.drain(frame, raw);
        return raw[static_cast<size_t>(gamevk::LightTargets::Raw::Weather)];
    };

    bool passed = true;
    const Cloud bc1 = cloud("sky\\bc1", false, false), bc3 = cloud("sky\\bc3", true, false),
                swapped = cloud("sky\\bc1swapped", false, true);
    // tc0 samples level log2(reach * 0.0875), tc1 two levels further, both clamped to 0..2.
    const struct
    {
        float reach;
        int first, second;
    } lods[]{{0.5f / 0.0875f, 0, 1}, {1.f / 0.0875f, 0, 2}, {2.f / 0.0875f, 1, 2}};
    // Twice over: the second round finds every image cached.
    for (int round = 0; round < 2; ++round)
    {
        uint32_t faces = 0, chains = 0;
        for (int face = 0; face < 6; ++face)
        {
            const Rgb want{kFaces[face][0] * 1.7f, kFaces[face][1] * 1.7f, kFaces[face][2] * 1.7f};
            faces += differingPixels(render(bc1.image, 2.f, face), want, error);
        }
        for (const Cloud* c : {&bc1, &bc3})
            for (const auto& l : lods)
            {
                const float alpha = c == &bc1 ? 2.f : 2.f * 128.f / 255.f;
                Rgb want{};
                for (int ch = 0; ch < 3; ++ch)
                    want[ch] = (kLevelColour[l.first][ch] + kLevelColour[l.second][ch]) * alpha;
                chains += differingPixels(render(c->image, l.reach, -1), want, error);
            }
        const bool ok = faces <= maxWrong && chains <= maxWrong;
        std::printf("weather_mips: round %d cube_faces wrong=%u bc_tails wrong=%u %s\n", round, faces, chains,
            ok ? "ok" : "BAD");
        passed &= ok;
    }
    // Control: the two equal-size tail blocks swapped must show.
    const Rgb want{2.f, 2.f, 0.f}; // levels 0 and 1
    const uint32_t differ = differingPixels(render(swapped.image, lods[0].reach, -1), want, error);
    const bool detected = differ >= minControl;
    std::printf("weather_mips: control swapped tail blocks wrong=%u %s\n", differ, detected ? "detected" : "MISSED");
    return passed && detected;
}

offscreen::Outcome run(const offscreen::Device& device)
{
    std::map<std::string, float> t = tolerances();
    // UV span 1.4 * reach over 64 pixels of a 64 texel texture: 1.4 * reach texels a pixel.
    constexpr float kFar = 8.f, kNear = 2.f / 1.4f;
    struct Case
    {
        const char* name;
        float reach, bias;
        float red, green;
    };
    // Far: both samples many levels down. Near: tc0 at level 1 (level 0 with bias -1), tc1 at level 3.
    const Case cases[]{{"minified", kFar, -0.5f, 0, 2}, {"near bias 0", kNear, 0.f, 0, 2},
        {"near bias -1", kNear, -1.f, 1, 1}};
    bool passed = true;
    uint64_t digest = 14695981039346656037ULL;
    for (const Case& c : cases)
    {
        const std::vector<uint8_t> raw = draw(device, c.reach, c.bias, true, false);
        const uint32_t count = wrong(raw, c.red, c.green, t["max_error"]);
        std::printf("weather_mips: %s wrong=%u\n", c.name, count);
        passed &= count <= t["max_wrong_pixels"];
        digest = offscreen::hash(raw.data(), raw.size(), digest);
    }
    for (const bool level0Only : {false, true})
    {
        const uint32_t count = wrong(draw(device, kFar, -0.5f, level0Only, level0Only), 0, 2, t["max_error"]);
        const bool detected = count >= t["min_control_pixels"];
        std::printf("weather_mips: control %s wrong=%u %s\n", level0Only ? "sampler stops at level 0" : "level 0 only",
            count, detected ? "detected" : "MISSED");
        passed &= detected;
    }
    passed &= runChains(device, t["max_error"], t["max_wrong_pixels"], t["min_control_pixels"]);
    return {passed, digest};
}
}

HOST_PASS(weather_mips, run);
