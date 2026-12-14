#pragma once
// N7 M1 isolated engine weather collector (Vulkan side). One new header in
// the mirrored worker tree; no call sites, no argument parsing, no edits to
// vk_world.h, shared contracts, startup, GPU or validators - the coordinator
// arranges integration separately.
//
// Source pin: the weather packet builder and the log grammar are mirrored
// from the DX12 N7 M1 implementation at dx12-research commit fcef15e26
// (ogsr_engine/Layers/xrRender/dxEnvironmentRender.cpp BuildWeatherStream and
// ogsr_engine/Layers/xrRenderPC_R4/level_live_bridge.h weather/BRDF rows).
// Shared contracts Include/level_weather.h, Include/level_lighting.h and
// level_weather_images.h (VFS-loaded DDS resolver) are reused unchanged.
// Original credits preserved: DX12 worker D and the DX12 level_live_bridge
// weather/BRDF rows by Muse Spark (Meta, T3 Code).
// Vulkan mirror by mistral-large-4-0 (Mistral Vibe, T3 Code).
//
// Vulkan rule honored here: the LoadingEnvironment / LoadingDescriptor /
// LoadingMixer stubs of vk_loading_renderer.h are never downcast and no D3D
// object is ever created; sky, environment (small cubes) and cloud names come
// from the live CEnvironment descriptor pair via the friend-based
// dxEnvironmentRender::BuildWeatherStream.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "../../Include/level_lighting.h"
#include "../../Include/level_live.h"
#include "../../Include/level_weather.h"
#include "../../xr_3da/IGame_Persistent.h"
#include "../xrRender/dxEnvironmentRender.h"
#include "level_weather_images.h"

namespace vk_weather_bridge {

// Fills weather from the live engine state and validates both packets.
// Called only for valid main deferred views. On any failure weather is reset
// to a disabled stream, the shared image cache is dropped and error carries a
// short token (never a path); on success weather.generation is generation and
// both level_weather::validate(weather, sampled) and
// level_lighting::validateDirect(direct) have passed.
inline bool prepare(uint32_t generation, bool sampled, level_weather::Stream& weather,
    level_lighting::Direct& direct, std::string& error)
{
    weather = level_weather::Stream{};
    error.clear();

    if (generation == 0u)
    {
        error = "weather_generation_zero";
        return false;
    }
    if (!level_lighting::validateDirect(direct))
    {
        error = "direct_validate_failed";
        return false;
    }
    if (!g_pGamePersistent)
    {
        error = "weather_null_game_persistent";
        return false;
    }

    std::string buildError;
    if (!dxEnvironmentRender::BuildWeatherStream(g_pGamePersistent->Environment(), weather, buildError))
    {
        weather = level_weather::Stream{};
        level_weather_images::clear();
        error = buildError.empty() ? "build_failed" : buildError;
        return false;
    }
    weather.generation = generation;
    if (!level_weather::validate(weather, sampled))
    {
        weather = level_weather::Stream{};
        level_weather_images::clear();
        error = "weather_stream_validate_failed";
        return false;
    }
    return true;
}

// LEVELWEATHER <dev> <main> <generation> <clouds0or1> <timeHex> <windHex>
// <skyColorHex> <cloudColorHex> <skyHash0> <skyHash1> <cloudHash0> <cloudHash1>
// <domeVertexCount> <domeIndexCount>. Single spaces; unsigned decimal except
// lowercase hex8 words and hex16 hashes; absent cloud fields zero. No texture
// names or pointers are logged. Grammar and order mirrored from the DX12
// level_live_bridge.h row (Muse Spark, Meta, T3 Code), main views only.
inline std::string formatWeatherLine(uint32_t dev, const level_weather::Stream& stream) {
    static_assert(sizeof(float) == sizeof(uint32_t), "weather float words require 32-bit float");
    char hex[17];
    std::string line = "LEVELWEATHER ";
    level_live::appendU32(line, dev);
    line += " main ";
    level_live::appendU32(line, stream.generation);
    line.push_back(' ');
    level_live::appendU32(line, stream.clouds ? 1u : 0u);
    uint32_t timeBits = 0;
    std::memcpy(&timeBits, &stream.time, sizeof(timeBits));
    std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(timeBits));
    line.push_back(' ');
    line += hex;
    std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(stream.wind));
    line.push_back(' ');
    line += hex;
    std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(stream.sky.color));
    line.push_back(' ');
    line += hex;
    std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(stream.dome.color));
    line.push_back(' ');
    line += hex;
    for (int i = 0; i < 2; ++i) {
        line.push_back(' ');
        if (stream.sky.images[i]) {
            std::snprintf(hex, sizeof(hex), "%016llx",
                static_cast<unsigned long long>(stream.sky.images[i]->hash));
            line += hex;
        } else {
            line += "0000000000000000";
        }
    }
    for (int i = 0; i < 2; ++i) {
        line.push_back(' ');
        if (stream.clouds && stream.dome.images[i]) {
            std::snprintf(hex, sizeof(hex), "%016llx",
                static_cast<unsigned long long>(stream.dome.images[i]->hash));
            line += hex;
        } else {
            line += "0000000000000000";
        }
    }
    line.push_back(' ');
    level_live::appendU32(line, static_cast<uint32_t>(stream.dome.vertices.size()));
    line.push_back(' ');
    level_live::appendU32(line, static_cast<uint32_t>(stream.dome.indices.size()));
    return line;
}

// LEVELWEATHERWVP <dev> <main> <sky|clouds> <16 hex8 float words>: the
// row-vector WVP of one weather layer, sky then clouds when active.
inline void logWeatherWvp(uint32_t dev, const char* layer, const float wvp[16]) {
    static_assert(sizeof(float) == sizeof(uint32_t), "weather WVP words require 32-bit float");
    char hex[9];
    std::string line = "LEVELWEATHERWVP ";
    level_live::appendU32(line, dev);
    line += " main ";
    line += layer;
    for (int i = 0; i < 16; ++i) {
        uint32_t bits = 0;
        std::memcpy(&bits, &wvp[i], sizeof(bits));
        std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(bits));
        line.push_back(' ');
        line += hex;
    }
    Msg("%s", line.c_str());
}

// LEVELENV <dev> <main> <env0hash16> <env1hash16>: the FNV-1a64 hashes of the
// two ambient environment cubes, 16 lowercase hex words exactly as in
// LEVELWEATHER. One row right after the last LEVELWEATHERWVP row.
inline std::string formatEnvLine(uint32_t dev, const level_weather::Stream& stream) {
    char hex[17];
    std::string line = "LEVELENV ";
    level_live::appendU32(line, dev);
    line += " main";
    for (int i = 0; i < 2; ++i) {
        line.push_back(' ');
        if (stream.environment[i]) {
            std::snprintf(hex, sizeof(hex), "%016llx",
                static_cast<unsigned long long>(stream.environment[i]->hash));
            line += hex;
        } else {
            line += "0000000000000000";
        }
    }
    return line;
}

// LEVELBRDF <dev> <main> <8 lowercase hex8 words: response[4] then sun[4]>.
// Each word is the float's IEEE bit pattern printed as %08x. One row right
// after the view's LEVELENV row. Grammar mirrored from the DX12
// level_live_bridge.h row (Muse Spark, Meta, T3 Code), main views only.
inline std::string formatBrdfLine(uint32_t dev, const level_lighting::Direct& direct) {
    static_assert(sizeof(float) == sizeof(uint32_t), "direct float words require 32-bit float");
    const float* words[8] = {
        &direct.response[0], &direct.response[1], &direct.response[2], &direct.response[3],
        &direct.sun[0], &direct.sun[1], &direct.sun[2], &direct.sun[3],
    };
    std::string line = "LEVELBRDF ";
    level_live::appendU32(line, dev);
    line += " main";
    char hex[9];
    for (const float* word : words) {
        uint32_t bits = 0;
        std::memcpy(&bits, word, sizeof(bits));
        std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(bits));
        line.push_back(' ');
        line += hex;
    }
    return line;
}

// Sampled main views only. Exact DX12 order: one LEVELWEATHER row, then one
// LEVELWEATHERWVP row per active layer (sky, then clouds when present), then
// one LEVELENV row, then one LEVELBRDF row. No other markers.
inline void logSample(uint32_t dev, const level_weather::Stream& weather, const level_lighting::Direct& direct) {
    Msg("%s", formatWeatherLine(dev, weather).c_str());
    logWeatherWvp(dev, "sky", weather.sky.wvp);
    if (weather.clouds)
        logWeatherWvp(dev, "clouds", weather.dome.wvp);
    Msg("%s", formatEnvLine(dev, weather).c_str());
    Msg("%s", formatBrdfLine(dev, direct).c_str());
}

// Drops the shared weather image cache; called on level load/unload/failure.
inline void clear() {
    level_weather_images::clear();
}

} // namespace vk_weather_bridge
