#pragma once
// N4 M4 portable atmosphere validation. Self-contained (C++ standard library +
// level_view.h only); no D3D/DXGI/Vulkan/engine types appear here. Included
// separately by the producer, both render adapters and the observer, so every
// side runs the identical fail-closed check over the same bytes.
//
// validate() checks one level_view::Atmosphere: every float finite (pads
// included), sky/fog/sun/ambient components nonnegative, fogNear >= 0,
// fogFar > fogNear and direction nonzero. Inputs are never clamped, rescaled
// or defaulted; any violation fails closed with a short token, and the
// producer submits no view on error. The producer fills the struct from the
// live environment descriptor and logs one LEVELSKY row per accepted view, so
// the first game run confirms the actual environment ranges before any further
// assumption is made.
// validate(atmosphere) is the frozen one-argument form; validate(atmosphere,
// error) is the same strict check reporting a short failure token (empty on
// success).
// Author: Qwen4 35B-A3B UD-Q6_K_XL (Modal, T3 Code)

#include <cmath>
#include <cstdint>
#include <string>

#include "level_view.h"

namespace level_atmosphere {

namespace detail {
// Shared strict body; error receives a short failure token when non-null and
// stays untouched on success.
inline bool validateImpl(const level_view::Atmosphere& a, std::string* error) {
    const auto fail = [error](const char* token) {
        if (error)
            *error = token;
        return false;
    };
    // Finite first: every float field, pads included, so NaN/Inf anywhere
    // fails before the range checks compare the values as ordered numbers.
    if (!std::isfinite(a.sky[0]) || !std::isfinite(a.sky[1]) || !std::isfinite(a.sky[2]) ||
        !std::isfinite(a.fogNear) ||
        !std::isfinite(a.fog[0]) || !std::isfinite(a.fog[1]) || !std::isfinite(a.fog[2]) ||
        !std::isfinite(a.fogFar) ||
        !std::isfinite(a.sun[0]) || !std::isfinite(a.sun[1]) || !std::isfinite(a.sun[2]) ||
        !std::isfinite(a.padSun) ||
        !std::isfinite(a.direction[0]) || !std::isfinite(a.direction[1]) || !std::isfinite(a.direction[2]) ||
        !std::isfinite(a.padDirection) ||
        !std::isfinite(a.ambient[0]) || !std::isfinite(a.ambient[1]) || !std::isfinite(a.ambient[2]) ||
        !std::isfinite(a.padAmbient))
        return fail("non_finite_atmosphere");
    for (uint32_t i = 0; i < 3u; ++i) {
        if (a.sky[i] < 0.0f)
            return fail("negative_sky_rgb");
    }
    for (uint32_t i = 0; i < 3u; ++i) {
        if (a.fog[i] < 0.0f)
            return fail("negative_fog_rgb");
    }
    for (uint32_t i = 0; i < 3u; ++i) {
        if (a.sun[i] < 0.0f)
            return fail("negative_sun_rgb");
    }
    for (uint32_t i = 0; i < 3u; ++i) {
        if (a.ambient[i] < 0.0f)
            return fail("negative_ambient_rgb");
    }
    if (a.fogNear < 0.0f)
        return fail("negative_fog_near");
    if (!(a.fogFar > a.fogNear))
        return fail("fog_far_not_greater_fog_near");
    // Nonzero: at least one component differs from zero (all -0.0f counts as
    // zero, matching the observer's IEEE comparison).
    if (a.direction[0] == 0.0f && a.direction[1] == 0.0f && a.direction[2] == 0.0f)
        return fail("zero_direction");
    return true;
}
} // namespace detail

inline bool validate(const level_view::Atmosphere& atmosphere) {
    return detail::validateImpl(atmosphere, nullptr);
}

// Same strict check, reporting a short failure token; clears the string on
// success.
inline bool validate(const level_view::Atmosphere& atmosphere, std::string& error) {
    error.clear();
    return detail::validateImpl(atmosphere, &error);
}

} // namespace level_atmosphere