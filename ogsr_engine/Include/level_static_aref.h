#pragma once

#include <algorithm>
#include <cmath>

#include "level_surface.h"

namespace level_static_aref {

inline constexpr bool enabled(bool pip, bool native, bool deferred, bool graded,
    bool legacy, wchar_t overrideValue, bool live = true, bool synthetic = false) noexcept
{
    return !pip && native && deferred && graded && !legacy &&
        (live && !synthetic ? overrideValue != L'0' : overrideValue == L'1');
}

inline bool validThreshold(float threshold) noexcept
{
    return std::isfinite(threshold) && threshold >= 0.f && threshold <= 1.f;
}

inline bool candidate(std::string_view family, level_surface::Kind kind) noexcept
{
    return kind == level_surface::Kind::Diagnostic &&
        std::ranges::equal(family, std::string_view{"def_shaders\\def_aref"},
            [](char actual, char expected) {
                if (actual >= 'A' && actual <= 'Z')
                    actual = static_cast<char>(actual - 'A' + 'a');
                return actual == expected;
            });
}

// Match the existing exact static PS inventory and return its stable name.
inline std::string_view confirmedPass(std::string_view ps) noexcept
{
    if (!ps.starts_with("deffer_base_aref_") && !ps.starts_with("deffer_base_lmh_aref_"))
        return {};
    const auto* variant = level_gloss::findVariant(ps);
    return variant ? variant->name : std::string_view{};
}

// Empty slots keep the original surface binding (including tree cutouts).
// The backend rejects a malformed packet before changing any draw constants.
inline bool select(const level_view::View& view, const level_view::Draw& draw,
    bool deferredPipeline, bool tree, std::string_view family, level_surface::Kind kind,
    bool& cutout) noexcept
{
    cutout = false;
    if (!view.staticAref)
        return true;
    const auto& packet = *view.staticAref;
    if (!deferredPipeline || !view.deferred || view.pip ||
        !validThreshold(packet.threshold) || packet.pixelShaders.size() != view.draws.size() ||
        draw.ordinal >= packet.pixelShaders.size())
        return false;

    const auto ps = packet.pixelShaders[draw.ordinal];
    if (ps.empty())
        return true;
    if (tree || !candidate(family, kind) || confirmedPass(ps).empty())
        return false;
    cutout = true;
    return true;
}

} // namespace level_static_aref
