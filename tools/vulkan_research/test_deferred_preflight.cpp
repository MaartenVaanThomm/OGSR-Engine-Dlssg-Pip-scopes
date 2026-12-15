// test_deferred_preflight.cpp - N7 M1 deferred packet preflight guard test.
//
// Pure CPU portable executable for the coordinator: exercises the static
// CPU-only pre-acquire validators gamevk::DeferredWeather::validate and
// gamevk::DeferredLighting::validate over borrowed packet fixtures. No
// Vulkan context creation, no device work, no live Vulkan calls and no
// instance of either pass class is ever constructed; the binary links the
// real C++ objects only so the real validator code runs. Safe to launch
// from automation (CPU only).
//
// Author: GLM 5.3 Flash (Z.AI, T3 Code), 15 December 2026.
// AI-Model: GLM 5.3 Flash (glm-5.3-flash, z.ai).
//
// Consumed contracts keep their original authors; no ABI, shader, class or
// frozen-header bytes are changed by this test:
// - Coordination brief n7/coord-preflight.md by GPT-6.3 Astra (Codex);
//   prior briefs coord-lighting.md, coord-pass.md and coord-light-test.md
//   by GPT-6.3 Astra (Codex).
// - gamevk::DeferredLighting (deferred_lighting.*) by GLM 5.3 Flash (Z.AI,
//   T3 Code) with the N71LightJoint revision by Gemini 4 Hydrogen (Medium)
//   and the N71Preflight revision by GLM 5.3 Flash (Z.AI, T3 Code);
//   gamevk::DeferredWeather (deferred_weather.*) by GLM 5.3 Flash (Z.AI,
//   T3 Code) with the N71WeatherPass2 revision by Gemini 4 Hydrogen
//   (gemini-4-hydrogen, Google Antigravity in T3 Code) and the N71Preflight
//   revision by GLM 5.3 Flash (Z.AI, T3 Code).
// - Fixture syntax (solid weather images, packet reseat/rebuild, frozen
//   lighting words, mustThrow) is borrowed from test_deferred_light.cpp by
//   GLM 5.3 Flash (Z.AI, T3 Code) with the N71LightTest2 and N71LightJoint
//   corrections by Gemini 4 Hydrogen (Medium).
// - Deferred packet ABI 12 (vk_game_api.h, vk_deferred_packet.h) by GLM 5.3
//   Flash (Z.ai, T3 Code) with the ABI 12 correction by Claude Sonnet 5.5;
//   earlier vk_game ABI authors preserved in that header.
// - Portable level_lighting.h by Qwen3.8-Max (OpenAI, T3 Code);
//   level_weather.h by Muse Spark (Meta, T3 Code); level_view.h and the
//   level_gbuffer / level_deferred / level_weather HLSL contracts by Muse
//   Spark 1.3 (T3 Code harness).
//
// What it exercises, CPU only: accepted packets across clouds off and on,
// shared (aliased) cube entries, weather metadata mutations and active
// zero-light, one-light and mixed point/spot light rows; and required
// rejections with the exact record() messages for unreferenced image
// entries, excessive image counts (hostile indices over tiny backing
// arrays, checked before any indexing), malformed image bytes (null and
// empty names, embedded NUL, zero hash, illegal format/edge shapes, byte
// span mismatches, the frozen byte bound), content hash drift (including a
// stale shared entry and a stale same-name entry), array failures (vertex
// and index counts, out-of-bounds indices, null streams, missing light
// rows, light rows past the 1024-row table), non-finite matrices and
// weather time, invalid direct terms and fog endpoints, and generation
// mismatches (zero and lighting/weather disagreement).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef VK_USE_PLATFORM_WIN32_KHR
#define VK_USE_PLATFORM_WIN32_KHR
#endif

#include "deferred_lighting.h"
#include "deferred_weather.h"

#include "level_lighting.h"
#include "level_weather.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{

constexpr uint32_t kCubeEdge = 64;
constexpr uint32_t kCloudEdge = 64;

// Frozen synthetic lighting input (identity view, real row-vector
// perspective), borrowed from test_deferred_light.cpp.
constexpr float kNear = 1.0f;
constexpr float kFar = 40.0f;

// Atmosphere endpoints consumed by DeferredLighting (validated: finite,
// 0 <= near, far > near).
constexpr float kFogNear = 2.0f;
constexpr float kFogFar = 40.0f;

// Frozen weather words (numeric 0xAARRGGBB).
constexpr uint32_t kSkyColorWord = 0x405A78C8u;
constexpr uint32_t kDomeColorWord = 0x996EB496u;
constexpr uint32_t kWindWord = 0x20100807u;
constexpr float kWeatherTime = 2.5f;

struct WeatherImageFixture
{
    std::string name;
    std::vector<uint8_t> bytes;
    vk_game::DeferredWeatherImage desc{};
};

WeatherImageFixture makeSolidCube(const char* name, uint8_t r, uint8_t g, uint8_t b)
{
    WeatherImageFixture image;
    image.name = name;
    image.bytes.assign(static_cast<size_t>(kCubeEdge) * kCubeEdge * 6u * 4u, 0);
    for (size_t i = 0; i < image.bytes.size(); i += 4)
    {
        image.bytes[i] = r;
        image.bytes[i + 1] = g;
        image.bytes[i + 2] = b;
        image.bytes[i + 3] = 255;
    }
    image.desc.name = image.name.c_str();
    image.desc.nameBytes = static_cast<uint32_t>(image.name.size());
    image.desc.format = static_cast<uint32_t>(level_weather::Format::RGBA8);
    image.desc.edge = kCubeEdge;
    image.desc.cube = true;
    image.desc.hash = level_weather::hashBytes(image.bytes.data(), image.bytes.size());
    image.desc.bytes = image.bytes.data();
    image.desc.byteCount = static_cast<uint32_t>(image.bytes.size());
    return image;
}

WeatherImageFixture makeSolid2D(const char* name, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    WeatherImageFixture image;
    image.name = name;
    image.bytes.assign(static_cast<size_t>(kCloudEdge) * kCloudEdge * 4u, 0);
    for (size_t i = 0; i < image.bytes.size(); i += 4)
    {
        image.bytes[i] = r;
        image.bytes[i + 1] = g;
        image.bytes[i + 2] = b;
        image.bytes[i + 3] = a;
    }
    image.desc.name = image.name.c_str();
    image.desc.nameBytes = static_cast<uint32_t>(image.name.size());
    image.desc.format = static_cast<uint32_t>(level_weather::Format::RGBA8);
    image.desc.edge = kCloudEdge;
    image.desc.cube = false;
    image.desc.hash = level_weather::hashBytes(image.bytes.data(), image.bytes.size());
    image.desc.bytes = image.bytes.data();
    image.desc.byteCount = static_cast<uint32_t>(image.bytes.size());
    return image;
}

// One complete deferred packet fixture; reseat() re-points every borrowed
// packet pointer into this object's own arrays and rebuild() re-hashes the
// image bytes first, exactly like the test_deferred_light.cpp fixture the
// syntax is borrowed from.
struct PacketFixture
{
    level_lighting::Stream lighting{};
    level_lighting::Direct direct{};
    level_view::Atmosphere atmosphere{};
    std::vector<level_lighting::Light> lights;
    std::vector<WeatherImageFixture> images;
    std::vector<vk_game::DeferredWeatherImage> imageDescs;
    std::vector<level_weather::Vertex> skyVerts;
    std::vector<uint16_t> skyIdx;
    std::vector<level_weather::Vertex> domeVerts;
    std::vector<uint16_t> domeIdx;
    vk_game::DeferredPacket packet{};

    void reseat()
    {
        imageDescs.clear();
        imageDescs.reserve(images.size());
        for (const WeatherImageFixture& image : images)
        {
            vk_game::DeferredWeatherImage desc = image.desc;
            desc.name = image.name.c_str();
            desc.bytes = image.bytes.data();
            desc.byteCount = static_cast<uint32_t>(image.bytes.size());
            imageDescs.push_back(desc);
        }
        packet.weatherImages = imageDescs.data();
        packet.weatherImageCount = static_cast<uint32_t>(imageDescs.size());
        packet.generation = lighting.generation;
        packet.lights = lights.empty() ? nullptr : lights.data();
        packet.lightCount = static_cast<uint32_t>(lights.size());
        std::memcpy(packet.view, lighting.view, sizeof(packet.view));
        std::memcpy(packet.projection, lighting.projection, sizeof(packet.projection));
        std::memcpy(packet.ambient, lighting.ambient, sizeof(packet.ambient));
        std::memcpy(packet.environment, lighting.environment, sizeof(packet.environment));
        std::memcpy(packet.sunColor, lighting.sunColor, sizeof(packet.sunColor));
        std::memcpy(packet.sunDirection, lighting.sunDirection, sizeof(packet.sunDirection));
        std::memcpy(packet.fog, lighting.fog, sizeof(packet.fog));
        packet.rain = lighting.rain;
        packet.wetness = lighting.wetness;
        packet.fogDensity = lighting.fogDensity;
        packet.sunActive = lighting.sunActive;
        static_assert(sizeof(vk_game::DeferredPacket) == 656u,
            "DeferredPacket must match ABI 12 (656 bytes with staticHemi tail)");
        packet.staticMaterial = nullptr;
        packet.staticMaterialCount = 0u;
        packet.staticGloss = nullptr;
        packet.staticGlossCount = 0u;
        packet.staticHemi = nullptr;
        packet.staticHemiCount = 0u;
        packet.directActive = direct.active;
        std::memcpy(packet.directResponse, direct.response, sizeof(packet.directResponse));
        std::memcpy(packet.directSun, direct.sun, sizeof(packet.directSun));
        packet.weatherActive = true;
        packet.weatherClouds = !domeVerts.empty();
        packet.weatherGeneration = lighting.generation;
        packet.weatherTime = kWeatherTime;
        packet.weatherWind = domeVerts.empty() ? 0u : kWindWord;
        packet.weatherSky.vertices = skyVerts.data();
        packet.weatherSky.vertexCount = static_cast<uint32_t>(skyVerts.size());
        packet.weatherSky.indices = skyIdx.data();
        packet.weatherSky.indexCount = static_cast<uint32_t>(skyIdx.size());
        packet.weatherDome.vertices = domeVerts.empty() ? nullptr : domeVerts.data();
        packet.weatherDome.vertexCount = static_cast<uint32_t>(domeVerts.size());
        packet.weatherDome.indices = domeIdx.empty() ? nullptr : domeIdx.data();
        packet.weatherDome.indexCount = static_cast<uint32_t>(domeIdx.size());
        packet.rigid = nullptr;
        packet.rigidCount = 0u;
        packet.skin = nullptr;
        packet.skinCount = 0u;
        packet.hands = nullptr;
        packet.handCount = 0u;
        packet.modelImages = nullptr;
        packet.modelImageCount = 0u;
    }

    void rebuild()
    {
        for (WeatherImageFixture& image : images)
            image.desc.hash = level_weather::hashBytes(image.bytes.data(), image.bytes.size());
        reseat();
    }
};

void fillIdentityWvp(float out[16])
{
    for (uint32_t i = 0; i < 16u; ++i)
        out[i] = 0.0f;
    out[0] = 1.0f;
    out[5] = 1.0f;
    out[10] = 1.0f;
    out[15] = 1.0f;
}

// Dome WVP (row-major, row-vector mul) maps pos.x,z to screen x,y with
// constant clip z, borrowed from test_deferred_light.cpp.
void fillDomeWvp(float out[16])
{
    for (uint32_t i = 0; i < 16u; ++i)
        out[i] = 0.0f;
    out[0] = 1.0f;
    out[9] = 1.0f;
    out[14] = 0.5f;
    out[15] = 1.0f;
}

void fillFrozenProjection(float out[16])
{
    for (uint32_t i = 0; i < 16u; ++i)
        out[i] = 0.0f;
    out[0] = 1.0f;
    out[5] = 1.0f;
    out[10] = kFar / (kFar - kNear);
    out[11] = 1.0f;
    out[14] = -kNear * kFar / (kFar - kNear);
    out[15] = 0.0f;
}

void fillFrozenLighting(PacketFixture& fixture)
{
    level_lighting::Stream& stream = fixture.lighting;
    stream.active = true;
    stream.generation = 1u;
    for (uint32_t i = 0; i < 16u; ++i)
    {
        stream.view[i] = 0.0f;
        stream.projection[i] = 0.0f;
    }
    stream.view[0] = 1.0f;
    stream.view[5] = 1.0f;
    stream.view[10] = 1.0f;
    stream.view[15] = 1.0f;
    fillFrozenProjection(stream.projection);
    const float ambient[4] = {0.02f, 0.03f, 0.05f, 1.0f};
    const float environment[4] = {0.8f, 0.78f, 0.76f, 0.25f};
    const float sunColor[4] = {2.0f, 1.2f, 0.35f, 0.5f};
    const float sunDirection[4] = {0.0f, 0.0f, 1.0f, 0.0f};
    const float fog[4] = {0.02f, 0.03f, 0.06f, 1.0f};
    std::memcpy(stream.ambient, ambient, sizeof(ambient));
    std::memcpy(stream.environment, environment, sizeof(environment));
    std::memcpy(stream.sunColor, sunColor, sizeof(sunColor));
    std::memcpy(stream.sunDirection, sunDirection, sizeof(sunDirection));
    std::memcpy(stream.fog, fog, sizeof(fog));
    stream.rain = 0.0f;
    stream.wetness = 0.0f;
    stream.fogDensity = 0.9f;
    stream.sunActive = 1u;
    stream.lights = fixture.lights;
    fixture.direct.active = true;
    const float response[4] = {0.8f, 0.6f, 0.0f, 0.0f};
    const float sun[4] = {1.0f, 0.8f, 0.5f, 0.0f};
    std::memcpy(fixture.direct.response, response, sizeof(response));
    std::memcpy(fixture.direct.sun, sun, sizeof(sun));
    fixture.atmosphere = level_view::Atmosphere{};
    fixture.atmosphere.fogNear = kFogNear;
    fixture.atmosphere.fogFar = kFogFar;
}

level_lighting::Light makePointLight()
{
    level_lighting::Light light{};
    light.position[0] = 1.0f;
    light.position[1] = 2.0f;
    light.position[2] = -3.0f;
    const float range = 4.0f;
    light.range = range;
    const float scaled = 0.95f * range;
    light.invRange2 = 1.0f / (scaled * scaled);
    light.direction[0] = 0.0f;
    light.direction[1] = 0.0f;
    light.direction[2] = 0.0f;
    light.cosHalf = 0.0f;
    light.color[0] = 3.0f;
    light.color[1] = 2.4f;
    light.color[2] = 1.8f;
    light.specular = 0.25f;
    light.kind = level_lighting::Kind::Point;
    light.shadow = 0u;
    light.lod = 1.0f;
    return light;
}

level_lighting::Light makeSpotLight()
{
    level_lighting::Light light{};
    light.position[0] = 0.0f;
    light.position[1] = 5.0f;
    light.position[2] = 2.0f;
    const float range = 8.0f;
    light.range = range;
    const float scaled = 0.95f * range;
    light.invRange2 = 1.0f / (scaled * scaled);
    light.direction[0] = 0.0f;
    light.direction[1] = 0.0f;
    light.direction[2] = 1.0f;
    light.cosHalf = 0.5f;
    light.color[0] = 1.0f;
    light.color[1] = 1.0f;
    light.color[2] = 1.0f;
    light.specular = 0.5f;
    light.kind = level_lighting::Kind::Spot;
    light.shadow = 0u;
    light.lod = 0.5f;
    return light;
}

// One accepted-packet fixture: analytic 12/60 sky, optional 3/3 dome,
// compact image array (aliasing collapses the environment references onto
// the sky entries), frozen WVPs and colors.
PacketFixture makeFixture(bool clouds, bool aliasEnvironment, bool withLights)
{
    PacketFixture fixture;
    if (withLights)
    {
        fixture.lights.push_back(makePointLight());
        if (clouds)
            fixture.lights.push_back(makeSpotLight());
    }
    fillFrozenLighting(fixture);

    fixture.skyVerts.resize(12);
    const float dir[3] = {0.5f, 0.75f, 1.0f};
    const float positions[3][3] = {{-1.0f, -1.0f, 0.0f}, {3.0f, -1.0f, 0.0f}, {-1.0f, 3.0f, 0.0f}};
    for (uint32_t i = 0; i < 12u; ++i)
    {
        level_weather::Vertex& vertex = fixture.skyVerts[i];
        if (i < 3u)
        {
            vertex.position[0] = positions[i][0];
            vertex.position[1] = positions[i][1];
            vertex.position[2] = positions[i][2];
        }
        vertex.direction[0] = dir[0];
        vertex.direction[1] = dir[1];
        vertex.direction[2] = dir[2];
    }
    fixture.skyIdx.assign(60u, 0u);
    fixture.skyIdx[0] = 0;
    fixture.skyIdx[1] = 1;
    fixture.skyIdx[2] = 2;

    if (clouds)
    {
        const float domePositions[3][3] = {
            {-1.0f, 1.0f, -1.0f}, {3.0f, 1.0f, -1.0f}, {-1.0f, 1.0f, 3.0f}};
        fixture.domeVerts.resize(3);
        for (uint32_t i = 0; i < 3u; ++i)
        {
            level_weather::Vertex& vertex = fixture.domeVerts[i];
            vertex.position[0] = domePositions[i][0];
            vertex.position[1] = domePositions[i][1];
            vertex.position[2] = domePositions[i][2];
            vertex.direction[0] = 0.0f;
            vertex.direction[1] = 0.0f;
            vertex.direction[2] = 0.0f;
        }
        fixture.domeIdx = {0, 1, 2};
    }

    // Compact image arrays: sky cubes 0/1, environment cubes aliasing 0/1
    // or their own 2/3, dome maps appended when clouds are on.
    WeatherImageFixture sky0 = makeSolidCube("weather/sky0", 96, 140, 220);
    WeatherImageFixture sky1 = makeSolidCube("weather/sky1", 70, 120, 200);
    fixture.images.push_back(std::move(sky0));
    fixture.images.push_back(std::move(sky1));
    fixture.packet.weatherSky.images[0] = 0u;
    fixture.packet.weatherSky.images[1] = 1u;
    uint32_t next = 2u;
    if (!aliasEnvironment)
    {
        fixture.images.push_back(makeSolidCube("weather/env0", 24, 28, 40));
        fixture.images.push_back(makeSolidCube("weather/env1", 30, 34, 44));
        fixture.packet.weatherEnvironment[0] = next;
        fixture.packet.weatherEnvironment[1] = next + 1u;
        next += 2u;
    }
    else
    {
        fixture.packet.weatherEnvironment[0] = 0u;
        fixture.packet.weatherEnvironment[1] = 1u;
    }
    if (clouds)
    {
        fixture.images.push_back(makeSolid2D("weather/cloud0", 200, 200, 210, 128));
        fixture.images.push_back(makeSolid2D("weather/cloud1", 180, 180, 190, 100));
        fixture.packet.weatherDome.images[0] = next;
        fixture.packet.weatherDome.images[1] = next + 1u;
    }
    else
    {
        fixture.packet.weatherDome.images[0] = vk_game::deferredImageUnused;
        fixture.packet.weatherDome.images[1] = vk_game::deferredImageUnused;
    }

    fillIdentityWvp(fixture.packet.weatherSky.wvp);
    fillIdentityWvp(fixture.packet.weatherDome.wvp);
    fixture.packet.weatherSky.color = kSkyColorWord;
    fixture.packet.weatherDome.color = clouds ? kDomeColorWord : 0u;
    if (clouds)
        fillDomeWvp(fixture.packet.weatherDome.wvp);
    fixture.rebuild();
    return fixture;
}

void require(bool ok, const std::string& message)
{
    if (!ok)
        throw std::runtime_error(message);
}

template <typename Fn>
void mustThrow(Fn&& fn, const char* message)
{
    try
    {
        fn();
    }
    catch (const std::runtime_error& ex)
    {
        if (std::strcmp(ex.what(), message) != 0)
            throw std::runtime_error(std::string("guard threw unexpected message: expected \"") +
                message + "\", got \"" + ex.what() + "\"");
        return;
    }
    throw std::runtime_error(std::string("guard did not throw: ") + message);
}

// Both validators accept one fixture (weather and the lighting pair).
void acceptFixture(const PacketFixture& fixture, const char* what)
{
    gamevk::DeferredWeather::validate(fixture.packet);
    gamevk::DeferredLighting::validate(fixture.packet, fixture.atmosphere);
    std::cout << "accept " << what << "\n";
}

void rejectWeather(const PacketFixture& fixture, const char* message, const char* what)
{
    mustThrow([&fixture]() { gamevk::DeferredWeather::validate(fixture.packet); }, message);
    std::cout << "reject weather " << what << "\n";
}

void rejectLighting(const PacketFixture& fixture, const char* message, const char* what)
{
    mustThrow([&fixture]()
        { gamevk::DeferredLighting::validate(fixture.packet, fixture.atmosphere); }, message);
    std::cout << "reject lighting " << what << "\n";
}

// -----------------------------------------------------------------------
// Accepted packets.
// -----------------------------------------------------------------------

void acceptCases()
{
    acceptFixture(makeFixture(false, false, false), "clouds off");
    acceptFixture(makeFixture(true, false, false), "clouds on");
    acceptFixture(makeFixture(false, true, false), "shared environment cubes, clouds off");
    acceptFixture(makeFixture(true, true, true), "shared cubes with point+spot lights");

    // Active zero lights: legal, lights pointer stays null and is never
    // dereferenced by the validator.
    PacketFixture zeroLights = makeFixture(true, false, false);
    require(zeroLights.packet.lightCount == 0u && zeroLights.packet.lights == nullptr,
        "zero-light fixture must carry a null light pointer");
    acceptFixture(zeroLights, "active zero lights");

    // Weather metadata mutations stay accepted.
    PacketFixture metadata = makeFixture(true, false, true);
    metadata.packet.weatherSky.color = 0x11223344u;
    metadata.packet.weatherDome.color = 0x55667788u;
    metadata.packet.weatherTime = 7.25f;
    metadata.packet.weatherWind = 0xDEADBEEFu;
    acceptFixture(metadata, "weather metadata mutations");

    // Two lights in frozen group order (point group 1, then spot group 2).
    PacketFixture ordered = makeFixture(false, false, false);
    ordered.lights.push_back(makePointLight());
    ordered.lights.push_back(makeSpotLight());
    ordered.reseat();
    acceptFixture(ordered, "ordered point-then-spot light rows");

    std::cout << "PREFLIGHT accept cases passed\n";
}

// -----------------------------------------------------------------------
// Image array shape: count range before indexing, coverage, sentinels.
// -----------------------------------------------------------------------

void imageArrayCases()
{
    // Null array with a nonzero count fails on the existing presence guard.
    PacketFixture nullCount = makeFixture(false, false, false);
    nullCount.packet.weatherImages = nullptr;
    nullCount.packet.weatherImageCount = 1u;
    rejectWeather(nullCount,
        "Vulkan DeferredWeather packet carries an image count without the image array",
        "null array with count");

    // Null array with count zero now fails the compact range guard before
    // any image indexing would run.
    PacketFixture emptyArray = makeFixture(false, false, false);
    emptyArray.packet.weatherImages = nullptr;
    emptyArray.packet.weatherImageCount = 0u;
    rejectWeather(emptyArray, "Vulkan DeferredWeather weather image count is out of range",
        "count zero");

    // Excessive count with a hostile index and tiny backing: the range
    // guard fires before any indexing, so no hostile read can happen.
    PacketFixture excessive = makeFixture(false, false, false);
    excessive.packet.weatherSky.images[0] = 0x7fffffffu;
    excessive.packet.weatherImageCount = 5u;
    rejectWeather(excessive, "Vulkan DeferredWeather weather image count is out of range",
        "count five without clouds");

    PacketFixture excessiveClouds = makeFixture(true, false, false);
    excessiveClouds.packet.weatherImageCount = 7u;
    rejectWeather(excessiveClouds, "Vulkan DeferredWeather weather image count is out of range",
        "count seven with clouds");

    // Legal count but hostile index over the tiny backing: the per-index
    // range guard fails closed without dereferencing.
    PacketFixture hostile = makeFixture(true, false, false);
    hostile.packet.weatherSky.images[0] = 100u;
    rejectWeather(hostile,
        "Vulkan DeferredWeather weather layer references an out-of-range image index",
        "hostile index");

    // The unused sentinel is never a valid reference.
    PacketFixture sentinel = makeFixture(false, false, false);
    sentinel.packet.weatherSky.images[0] = vk_game::deferredImageUnused;
    rejectWeather(sentinel,
        "Vulkan DeferredWeather weather layer references the unused image sentinel",
        "sentinel reference");

    // Every compact array entry must be referenced by some layer: aliasing
    // the environment onto the sky entries leaves the two dedicated
    // environment entries unreferenced.
    PacketFixture unreferenced = makeFixture(false, false, false);
    unreferenced.packet.weatherEnvironment[0] = 0u;
    unreferenced.packet.weatherEnvironment[1] = 1u;
    rejectWeather(unreferenced,
        "Vulkan DeferredWeather packet carries unreferenced weather images",
        "unreferenced entries");

    // Alias with clouds: collapsing the second sky slot onto the first
    // leaves its dedicated entry unreferenced (cube flags stay correct,
    // so coverage is what fails).
    PacketFixture skyCollapse = makeFixture(true, false, false);
    skyCollapse.packet.weatherSky.images[1] = 0u;
    rejectWeather(skyCollapse,
        "Vulkan DeferredWeather packet carries unreferenced weather images",
        "sky slot colliding with the alias");

    // Disabled clouds require unused sentinels in both dome slots.
    PacketFixture domeImageOff = makeFixture(false, false, false);
    domeImageOff.packet.weatherDome.images[0] = 2u;
    rejectWeather(domeImageOff,
        "Vulkan DeferredWeather dome images must be unused without clouds",
        "dome image without clouds");

    // Cube flag must match the layer role: a 2D cloud map in a sky slot.
    PacketFixture cubeFlag = makeFixture(true, false, false);
    cubeFlag.packet.weatherSky.images[0] = 4u;
    rejectWeather(cubeFlag,
        "Vulkan DeferredWeather weather image cube flag does not match its layer role",
        "2D image in a sky slot");

    std::cout << "PREFLIGHT image array cases passed\n";
}

// -----------------------------------------------------------------------
// Malformed image bytes and hash drift (including stale hits).
// -----------------------------------------------------------------------

void imageBytesCases()
{
    // Null image name: the packet borrows the descriptor array, so the
    // mutation lands on the packed descriptors themselves.
    PacketFixture nullName = makeFixture(false, false, false);
    nullName.imageDescs[0].name = nullptr;
    rejectWeather(nullName, "Vulkan DeferredWeather weather image carries null pointers",
        "null image name");

    PacketFixture emptyName = makeFixture(false, false, false);
    emptyName.images[0].name.clear();
    emptyName.images[0].desc.nameBytes = 0u;
    emptyName.reseat();
    rejectWeather(emptyName, "Vulkan DeferredWeather weather image name length is out of range",
        "empty image name");

    PacketFixture nulName = makeFixture(false, false, false);
    nulName.images[0].name.assign("weather/sky\0Z", 13); // embedded NUL at index 11
    nulName.images[0].desc.nameBytes = static_cast<uint32_t>(nulName.images[0].name.size());
    nulName.reseat();
    rejectWeather(nulName, "Vulkan DeferredWeather weather image name contains an embedded NUL",
        "embedded NUL name");

    PacketFixture zeroHash = makeFixture(false, false, false);
    zeroHash.images[0].desc.hash = 0u;
    zeroHash.reseat();
    rejectWeather(zeroHash, "Vulkan DeferredWeather weather image hash is zero",
        "zero hash");

    PacketFixture illegalEdge = makeFixture(true, false, false);
    illegalEdge.imageDescs[4].format = static_cast<uint32_t>(level_weather::Format::BC1);
    illegalEdge.imageDescs[4].edge = 66u;
    rejectWeather(illegalEdge, "Vulkan DeferredWeather weather image shape is illegal",
        "BC1 edge not a block multiple");

    PacketFixture unknownFormat = makeFixture(false, false, false);
    unknownFormat.imageDescs[0].format = 99u;
    rejectWeather(unknownFormat, "Vulkan DeferredWeather weather image shape is illegal",
        "unknown format word");

    PacketFixture zeroEdge = makeFixture(false, false, false);
    zeroEdge.imageDescs[0].edge = 0u;
    rejectWeather(zeroEdge, "Vulkan DeferredWeather weather image shape is illegal",
        "zero edge");

    PacketFixture spanMismatch = makeFixture(false, false, false);
    spanMismatch.imageDescs[0].byteCount =
        static_cast<uint32_t>(spanMismatch.images[0].bytes.size()) - 1u;
    rejectWeather(spanMismatch,
        "Vulkan DeferredWeather weather image byte span does not match its frozen shape",
        "byte span mismatch");

    PacketFixture tooBig = makeFixture(false, false, false);
    tooBig.imageDescs[0].edge = level_weather::detail::kMaxEdge;
    tooBig.imageDescs[0].byteCount = static_cast<uint32_t>(
        static_cast<uint64_t>(level_weather::detail::kMaxEdge) *
        level_weather::detail::kMaxEdge * 4u * 6u);
    rejectWeather(tooBig, "Vulkan DeferredWeather weather image exceeds the frozen byte bound",
        "cube beyond the frozen byte bound");

    // Content hash drift on a plain accepted packet.
    PacketFixture drift = makeFixture(true, false, false);
    drift.images[0].bytes[0] ^= 0xff;
    drift.reseat();
    rejectWeather(drift,
        "Vulkan DeferredWeather weather image bytes do not hash to the packet hash",
        "stale bytes");

    // Stale shared entry: one drifted cube poisons both sky and
    // environment aliases (verified once per unique index, still fails).
    PacketFixture sharedDrift = makeFixture(true, true, false);
    sharedDrift.images[0].bytes[1] ^= 0xff;
    sharedDrift.reseat();
    rejectWeather(sharedDrift,
        "Vulkan DeferredWeather weather image bytes do not hash to the packet hash",
        "stale shared entry");

    // Stale same-name entry: identical name, format, edge and claimed hash
    // as the sky cube but different bytes, exactly the cache-hit shape the
    // record rehash must catch.
    PacketFixture staleTwin = makeFixture(false, true, false);
    WeatherImageFixture twin = makeSolidCube("weather/sky0", 96, 140, 220);
    twin.bytes[2] ^= 0xff;
    staleTwin.images.push_back(std::move(twin));
    staleTwin.packet.weatherSky.images[0] = 2u;
    staleTwin.reseat();
    rejectWeather(staleTwin,
        "Vulkan DeferredWeather weather image bytes do not hash to the packet hash",
        "stale same-name entry");

    std::cout << "PREFLIGHT image byte cases passed\n";
}

// -----------------------------------------------------------------------
// Geometry, arrays, non-finite words, flags and generations.
// -----------------------------------------------------------------------

void geometryCases()
{
    PacketFixture skyCount = makeFixture(false, false, false);
    skyCount.packet.weatherSky.vertexCount = 11u;
    rejectWeather(skyCount, "Vulkan DeferredWeather sky vertex stream must carry exactly 12 vertices",
        "eleven sky vertices");

    PacketFixture skyIdxCount = makeFixture(false, false, false);
    skyIdxCount.packet.weatherSky.indexCount = 59u;
    rejectWeather(skyIdxCount, "Vulkan DeferredWeather sky index stream must carry exactly 60 indices",
        "fifty-nine sky indices");

    PacketFixture nullSky = makeFixture(false, false, false);
    nullSky.skyVerts.clear();
    nullSky.skyVerts.shrink_to_fit();
    nullSky.reseat();
    rejectWeather(nullSky, "Vulkan DeferredWeather sky vertex stream must carry exactly 12 vertices",
        "null sky vertices");

    PacketFixture nullSkyIdx = makeFixture(false, false, false);
    nullSkyIdx.skyIdx.clear();
    nullSkyIdx.skyIdx.shrink_to_fit();
    nullSkyIdx.reseat();
    rejectWeather(nullSkyIdx, "Vulkan DeferredWeather sky index stream must carry exactly 60 indices",
        "null sky indices");

    PacketFixture skyIndexOob = makeFixture(false, false, false);
    skyIndexOob.skyIdx[3] = 12u;
    skyIndexOob.reseat();
    rejectWeather(skyIndexOob, "Vulkan DeferredWeather sky index is out of bounds",
        "sky index out of bounds");

    PacketFixture skyPos = makeFixture(false, false, false);
    skyPos.skyVerts[0].position[0] = std::nanf("");
    skyPos.reseat();
    rejectWeather(skyPos, "Vulkan DeferredWeather sky vertex position is not finite",
        "non-finite sky position");

    PacketFixture skyDirZero = makeFixture(false, false, false);
    skyDirZero.skyVerts[4].direction[0] = 0.0f;
    skyDirZero.skyVerts[4].direction[1] = 0.0f;
    skyDirZero.skyVerts[4].direction[2] = 0.0f;
    skyDirZero.reseat();
    rejectWeather(skyDirZero, "Vulkan DeferredWeather sky vertex direction is zero-length",
        "zero-length sky direction");

    PacketFixture skyMatrix = makeFixture(false, false, false);
    skyMatrix.packet.weatherSky.wvp[7] = std::nanf("");
    rejectWeather(skyMatrix, "Vulkan DeferredWeather sky matrix carries a non-finite word",
        "non-finite sky matrix");

    PacketFixture domeMatrix = makeFixture(true, false, false);
    domeMatrix.packet.weatherDome.wvp[3] = std::nanf("");
    rejectWeather(domeMatrix, "Vulkan DeferredWeather dome matrix carries a non-finite word",
        "non-finite dome matrix");

    PacketFixture domeVertsFew = makeFixture(true, false, false);
    domeVertsFew.packet.weatherDome.vertexCount = 2u;
    rejectWeather(domeVertsFew, "Vulkan DeferredWeather dome vertex count is out of range",
        "two dome vertices");

    PacketFixture domeIdxBad = makeFixture(true, false, false);
    domeIdxBad.packet.weatherDome.indexCount = 4u;
    rejectWeather(domeIdxBad, "Vulkan DeferredWeather dome index count is out of range",
        "dome index count not a multiple of three");

    PacketFixture domeIndexOob = makeFixture(true, false, false);
    domeIndexOob.domeIdx[0] = 3u;
    domeIndexOob.reseat();
    rejectWeather(domeIndexOob, "Vulkan DeferredWeather dome index is out of bounds",
        "dome index out of bounds");

    PacketFixture domeBelow = makeFixture(true, false, false);
    domeBelow.domeVerts[0].position[1] = -1.0f;
    domeBelow.reseat();
    rejectWeather(domeBelow, "Vulkan DeferredWeather dome vertex must sit above the horizon",
        "dome vertex below the horizon");

    PacketFixture domeDir = makeFixture(true, false, false);
    domeDir.domeVerts[1].direction[1] = 0.25f;
    domeDir.reseat();
    rejectWeather(domeDir, "Vulkan DeferredWeather dome vertex direction must be zero",
        "nonzero dome direction");

    PacketFixture domePos = makeFixture(true, false, false);
    domePos.domeVerts[2].position[2] = std::nanf("");
    domePos.reseat();
    rejectWeather(domePos, "Vulkan DeferredWeather dome vertex position is not finite",
        "non-finite dome position");

    PacketFixture windOff = makeFixture(false, false, false);
    windOff.packet.weatherWind = kWindWord;
    rejectWeather(windOff, "Vulkan DeferredWeather wind word must be zero without clouds",
        "wind without clouds");

    PacketFixture domeOnOff = makeFixture(false, false, false);
    domeOnOff.packet.weatherDome.vertexCount = 3u;
    domeOnOff.packet.weatherDome.vertices = domeOnOff.skyVerts.data();
    rejectWeather(domeOnOff, "Vulkan DeferredWeather dome must be empty without clouds",
        "dome geometry without clouds");

    PacketFixture timeNegative = makeFixture(false, false, false);
    timeNegative.packet.weatherTime = -0.5f;
    rejectWeather(timeNegative, "Vulkan DeferredWeather weather time is not finite nonnegative",
        "negative weather time");

    PacketFixture timeNan = makeFixture(false, false, false);
    timeNan.packet.weatherTime = std::nanf("");
    rejectWeather(timeNan, "Vulkan DeferredWeather weather time is not finite nonnegative",
        "non-finite weather time");

    PacketFixture inactive = makeFixture(false, false, false);
    inactive.packet.weatherActive = false;
    rejectWeather(inactive, "Vulkan DeferredWeather packet weather is inactive",
        "inactive weather");

    PacketFixture genZero = makeFixture(false, false, false);
    genZero.packet.weatherGeneration = 0u;
    rejectWeather(genZero, "Vulkan DeferredWeather weather generation is zero",
        "zero weather generation");

    PacketFixture genDisagree = makeFixture(true, false, false);
    genDisagree.reseat();
    genDisagree.packet.generation = 5u;
    rejectWeather(genDisagree,
        "Vulkan DeferredWeather packet generation disagrees with the weather generation",
        "generation disagreement");

    std::cout << "PREFLIGHT geometry cases passed\n";
}

// -----------------------------------------------------------------------
// Lighting guards: fog, generation, light rows, direct terms, stream.
// -----------------------------------------------------------------------

void lightingCases()
{
    PacketFixture fogNearNan = makeFixture(false, false, false);
    fogNearNan.atmosphere.fogNear = std::nanf("");
    rejectLighting(fogNearNan, "Vulkan DeferredLighting invalid fogNear",
        "non-finite fogNear");

    PacketFixture fogNearNegative = makeFixture(false, false, false);
    fogNearNegative.atmosphere.fogNear = -1.0f;
    rejectLighting(fogNearNegative, "Vulkan DeferredLighting invalid fogNear",
        "negative fogNear");

    PacketFixture fogFarNan = makeFixture(false, false, false);
    fogFarNan.atmosphere.fogFar = std::nanf("");
    rejectLighting(fogFarNan, "Vulkan DeferredLighting invalid fogFar",
        "non-finite fogFar");

    PacketFixture fogOrder = makeFixture(false, false, false);
    fogOrder.atmosphere.fogFar = kFogNear;
    rejectLighting(fogOrder, "Vulkan DeferredLighting invalid fogFar",
        "fogFar not beyond fogNear");

    PacketFixture genZero = makeFixture(false, false, false);
    genZero.packet.generation = 0u;
    rejectLighting(genZero, "Vulkan DeferredLighting zero packet generation",
        "zero packet generation");

    PacketFixture tooManyLights = makeFixture(false, false, false);
    tooManyLights.packet.lightCount = level_lighting::detail::kMaxLights + 1u;
    rejectLighting(tooManyLights,
        "Vulkan DeferredLighting light count exceeds the 1024-row storage buffer",
        "light rows past the table");

    PacketFixture missingRows = makeFixture(false, false, false);
    missingRows.packet.lightCount = 2u;
    missingRows.packet.lights = nullptr;
    rejectLighting(missingRows, "Vulkan DeferredLighting missing light rows",
        "counted rows without a pointer");

    PacketFixture directOff = makeFixture(false, false, false);
    directOff.packet.directActive = false;
    rejectLighting(directOff, "Vulkan DeferredLighting direct terms inactive",
        "inactive direct terms");

    PacketFixture directNan = makeFixture(false, false, false);
    directNan.packet.directResponse[0] = std::nanf("");
    rejectLighting(directNan, "Vulkan DeferredLighting invalid direct terms",
        "non-finite direct response");

    PacketFixture directSunW = makeFixture(false, false, false);
    directSunW.packet.directSun[3] = 1.0f;
    rejectLighting(directSunW, "Vulkan DeferredLighting invalid direct terms",
        "direct sun word with a nonzero w");

    PacketFixture viewAffine = makeFixture(false, false, false);
    viewAffine.packet.view[3] = 1.0f;
    rejectLighting(viewAffine, "Vulkan DeferredLighting invalid lighting stream",
        "view not affine");

    PacketFixture streamNan = makeFixture(false, false, false);
    streamNan.packet.fog[2] = std::nanf("");
    rejectLighting(streamNan, "Vulkan DeferredLighting invalid lighting stream",
        "non-finite stream fog word");

    PacketFixture sunFlag = makeFixture(false, false, false);
    sunFlag.packet.sunActive = 2u;
    rejectLighting(sunFlag, "Vulkan DeferredLighting invalid lighting stream",
        "illegal sunActive word");

    PacketFixture sunDir = makeFixture(false, false, false);
    sunDir.packet.sunDirection[0] = 2.0f;
    rejectLighting(sunDir, "Vulkan DeferredLighting invalid lighting stream",
        "sun direction not unit");

    PacketFixture badRow = makeFixture(false, false, false);
    badRow.lights.push_back(makePointLight());
    badRow.lights.front().invRange2 = 1.0f;
    badRow.reseat();
    rejectLighting(badRow, "Vulkan DeferredLighting invalid lighting stream",
        "light row breaking the invRange2 formula");

    PacketFixture outOfOrder = makeFixture(false, false, false);
    outOfOrder.lights.push_back(makeSpotLight());
    outOfOrder.lights.push_back(makePointLight());
    outOfOrder.reseat();
    rejectLighting(outOfOrder, "Vulkan DeferredLighting invalid lighting stream",
        "light groups out of order");

    std::cout << "PREFLIGHT lighting cases passed\n";
}

} // namespace

int main()
{
    try
    {
        acceptCases();
        imageArrayCases();
        imageBytesCases();
        geometryCases();
        lightingCases();
    }
    catch (const std::exception& ex)
    {
        std::cerr << "FAIL: " << ex.what() << "\n";
        return 1;
    }
    std::cout << "PREFLIGHT PASS: every CPU-only pre-acquire guard holds\n";
    return 0;
}
