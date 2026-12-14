#pragma once
// N4.4 portable atmosphere sampling and canonical live-log rows.
// Author: Amazon Ergo 1.0 (model ID: us.amazon.ergo-1.0; provider:
// amazon-bedrock), 14 December 2026.
// AI-Model: Amazon Ergo 1.0 (Bedrock US; us.amazon.ergo-1.0; amazon-bedrock).
//
// The producer fills Source once from the actual environment descriptor;
// sample() copies those values into a zero-padded level_view::Atmosphere and
// the existing level_atmosphere::validate is the only acceptance gate. The
// LEVELSKY field order and float-bit formatting follow DX12 N4 M4
// level_live_bridge.h at 459263f0c (atmosphere additions by Qwen4 35B-A3B
// UD-Q6_K_XL, Modal, T3 Code). The formatter and diagnostic filter are shared
// by R4 and Vulkan so their LEVELSKY, CORDONVP, CORDONGAP and CORDONGAPS rows
// cannot drift.

#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "level_atmosphere.h"
#include "level_surface.h"

namespace vk_atmosphere
{
struct Source
{
    float sky[3]{};
    float fogNear = 0.0f;
    float fog[3]{};
    float fogFar = 0.0f;
    float sun[3]{};
    float direction[3]{};
    float ambient[3]{};
};

struct Diagnostic
{
    uint32_t ordinal = 0;
    uint32_t visual = 0;
    uint32_t material = 0;
};

inline void appendU32(std::string& line, uint32_t value)
{
    char text[10];
    const auto result = std::to_chars(text, text + sizeof(text), value, 10);
    line.append(text, result.ptr);
}

inline void appendHex8(std::string& line, float value)
{
    uint32_t bits = 0;
    static_assert(sizeof(bits) == sizeof(value), "float32 required");
    std::memcpy(&bits, &value, sizeof(bits));
    char text[9];
    std::snprintf(text, sizeof(text), "%08x", static_cast<unsigned>(bits));
    line += text;
}

// One value snapshot. The struct's explicit pads and the local zero
// initialization keep all three pad words exactly +0.0f. No input is defaulted,
// clamped, rescaled or retained.
inline level_view::Atmosphere sample(const Source& source)
{
    level_view::Atmosphere a{};
    for (uint32_t i = 0; i < 3; ++i)
    {
        a.sky[i] = source.sky[i];
        a.fog[i] = source.fog[i];
        a.sun[i] = source.sun[i];
        a.direction[i] = source.direction[i];
        a.ambient[i] = source.ambient[i];
    }
    a.fogNear = source.fogNear;
    a.fogFar = source.fogFar;
    return a;
}

inline bool capture(const Source& source, level_view::Atmosphere& out, std::string& error)
{
    level_view::Atmosphere value = sample(source);
    if (!level_atmosphere::validate(value, error))
    {
        out = level_view::Atmosphere{};
        return false;
    }
    out = value;
    return true;
}

// LEVELSKY <dev> main <17 lowercase hex8 float bit patterns>. The order is
// sky.xyz fogNear fog.xyz fogFar sun.xyz direction.xyz ambient.xyz; pads are
// intentionally absent. deviceFrame must be the same Device.dwFrame as the
// accompanying CORDONLIVE row.
inline std::string skyLine(uint32_t deviceFrame, const level_view::Atmosphere& atmosphere)
{
    const float* words[17] = {
        &atmosphere.sky[0], &atmosphere.sky[1], &atmosphere.sky[2],
        &atmosphere.fogNear,
        &atmosphere.fog[0], &atmosphere.fog[1], &atmosphere.fog[2],
        &atmosphere.fogFar,
        &atmosphere.sun[0], &atmosphere.sun[1], &atmosphere.sun[2],
        &atmosphere.direction[0], &atmosphere.direction[1], &atmosphere.direction[2],
        &atmosphere.ambient[0], &atmosphere.ambient[1], &atmosphere.ambient[2],
    };
    std::string line = "LEVELSKY ";
    appendU32(line, deviceFrame);
    line += " main";
    for (const float* word : words)
    {
        line.push_back(' ');
        appendHex8(line, *word);
    }
    return line;
}

// CORDONVP <dev> main <16 lowercase hex8 float bit patterns>, taken directly
// from row-major s.vp memory (&s.vp._11), exactly as submitted to the ABI.
inline std::string vpLine(uint32_t deviceFrame, const float* viewProjection)
{
    if (!viewProjection)
        return {};
    std::string line = "CORDONVP ";
    appendU32(line, deviceFrame);
    line += " main";
    for (uint32_t i = 0; i < 16; ++i)
    {
        line.push_back(' ');
        appendHex8(line, viewProjection[i]);
    }
    return line;
}

inline bool finiteViewProjection(const float* viewProjection, std::string& error)
{
    error.clear();
    if (!viewProjection)
    {
        error = "missing_view_projection";
        return false;
    }
    for (uint32_t i = 0; i < 16; ++i)
    {
        if (!std::isfinite(viewProjection[i]))
        {
            error = "non_finite_view_projection";
            return false;
        }
    }
    return true;
}

inline std::string gapLine(uint32_t deviceFrame, const Diagnostic& row)
{
    std::string line = "CORDONGAP ";
    appendU32(line, deviceFrame);
    line += " main ";
    appendU32(line, row.ordinal);
    line.push_back(' ');
    appendU32(line, row.visual);
    line.push_back(' ');
    appendU32(line, row.material);
    return line;
}

inline std::string gapsLine(uint32_t deviceFrame, uint32_t count)
{
    std::string line = "CORDONGAPS ";
    appendU32(line, deviceFrame);
    line += " main ";
    appendU32(line, count);
    return line;
}

// Selects exactly the diagnostic draw records in the already dense mixed
// static/tree view. level_surface is the sealed binding table handed to the
// renderer; level_catalog cross-checks each draw's visual/shader identity.
// Draws that fail either bounds check reject the whole sample before logging
// or submission. Merged tree instances do not add rows.
inline bool collectDiagnostics(const level_view::Draw* draws, size_t count,
    const level_surface::Catalog& surface, const level_catalog::Catalog& level,
    std::vector<Diagnostic>& rows, std::string& error)
{
    rows.clear();
    error.clear();
    if (count > 0xFFFFFFFFull)
    {
        error = "draw_count_overflow";
        return false;
    }
    if (count && !draws)
    {
        error = "missing_draws";
        return false;
    }
    if (!surface.ready || !level.ready)
    {
        error = "surface_catalog_not_ready";
        return false;
    }
    if (!surface.foliage)
    {
        error = "foliage_catalog_not_ready";
        return false;
    }
    if (surface.materials.size() != level.shaders.size())
    {
        error = "surface_shader_count_mismatch";
        return false;
    }
    for (size_t i = 0; i < count; ++i)
    {
        const level_view::Draw& draw = draws[i];
        if (draw.ordinal != i)
        {
            error = "draw_ordinal_not_dense";
            return false;
        }
        if (draw.material == 0 || draw.material >= surface.materials.size())
        {
            error = "material_out_of_bounds";
            return false;
        }
        const level_catalog::VisualEntry* visual = level.findVisual(draw.visual);
        if (!visual || visual->shaderId != draw.material)
        {
            error = "visual_shader_mismatch";
            return false;
        }
        const level_surface::Binding& binding = surface.materials[draw.material];
        const uint32_t kind = static_cast<uint32_t>(binding.kind);
        if (kind > static_cast<uint32_t>(level_surface::Kind::Cutout))
        {
            error = "material_kind_out_of_bounds";
            return false;
        }
        if (binding.kind == level_surface::Kind::Diagnostic)
            rows.push_back({draw.ordinal, draw.visual, draw.material});
    }
    return true;
}
} // namespace vk_atmosphere