#pragma once
// N7 M1 portable lighting input stream (B). Self-contained standard C++20
// header (C++ standard library only): no D3D/DXGI/Vulkan/engine types appear
// here and level_view.h is NOT included by this header. level_view.h includes
// this header instead and appends one level_lighting::Stream lighting{} at the
// end of level_view::View after handsProjection, so the producer, both render
// adapters and the observer validate and hash the same words. Additive only:
// every earlier unarmed mode, byte layout, draw ordering and validator is
// unchanged. No HDR display work; no D3D11 rendered input on native.
//
// Light is one 64-byte row: position[3] @0, invRange2 @12, direction[3] @16,
// cosHalf @28, color[3] @32, specular @44, kind @48, shadow @52, range @56,
// lod @60; alignment as floats (4). Stream is one view's lighting input for
// one level generation: the active flag, the generation, bit copies of
// Device.mView and Device.mProject (row-vector matrices), the EXACT float4
// arguments of the original R4 phase_combine (ambclr, envclr, sunclr, sundir,
// fogclr -> ambient, environment, sunColor, sunDirection, fog), rain
// (CurrentEnv rain_density), wetness (Environment().wetness_factor),
// fogDensity (CurrentEnv fog_density), sunActive (the actual bSUN) and the
// live light candidates. environment.w is the blend weight and sunDirection is
// in view space. The scene pre-exposure is 1 for M1; shading is Rec.709/D65
// scene-linear after input interpretation.
//
// Producer rules (frozen lighting input contract v1): one candidate per
// sorted light_Package entry BEFORE GPU occlusion, in v_shadowed then v_point
// then v_spot order, stable descending range inside each group. Shadowed iff
// v_shadowed; shadowed point lights keep all six OmniFace entries and original
// SPOT lights retain Spot. Identity is the implicit vector ordinal, never a
// pointer. Position is view-space via Device.mView.transform_tiny; direction
// via transform_dir normalized for Spot/OmniFace, cosHalf = cosf(cone * 0.5f),
// both zero for Point. invRange2 = 1.f / ((.95f * range) * (.95f * range)) in
// float32. lod = 1 for Point and get_LOD() for the others. color = the actual
// R4 Ldynamic_color.rgb (original L->color.rgb times lod) and specular = that
// light's u_diffuse2s; no colour transfers happen in transport and nothing is
// ever clamped. The original range is included.
//
// validate() is the strict fail-closed check; validate(s) is the frozen
// one-argument form and validate(s, error) is the same check reporting a short
// failure token (empty on success). Disabled streams are valid exactly with
// generation == 0 and no lights. Active streams require generation > 0, at
// most 1024 lights, every scalar finite, a nondegenerate view matrix (affine
// [3,7,11,15] = 0,0,0,1, unit approximately orthogonal axes), a perspective
// projection ([11] approximately 1, [15] zero, x/y scales > 0, [14] < 0) and,
// when the sun is active, a unit sun direction; unit length and orthogonality
// use tolerance 1e-4. sunActive and per-light shadow are 0 or 1. Per light:
// nonnegative RGB, specular >= 0, range and invRange2 > 0 with invRange2
// matching the producer formula within relative 1e-5, lod in [0,1], legal kind
// and shadow, Point unshadowed with lod = 1 and zero direction and cosHalf,
// OmniFace shadowed, Spot either, and non-point direction unit with cosHalf
// within [-1,1]. The sequence must stay grouped shadowed, point, spot with a
// stable nonincreasing range inside each group. Colours are never clamped.
// Producer and backend reject invalid streams before dispatch; digest() runs
// only on validated input.
//
// receipt(): the active receipt is 58 + 16 * count raw little-endian u32
// words: generation, count, view[16], projection[16], ambient[4],
// environment[4], sunColor[4], sunDirection[4], fog[4], rain, wetness,
// fogDensity, sunActive, then per light in issue order the Light fields in
// exact declaration order (16 words). Floats are bitcast; there is no implicit
// padding or struct serialization. The disabled receipt is empty. digest():
// FNV-1a 64 over all those LE bytes from the standard offset basis
// 0xcbf29ce484222325 (so the disabled digest is exactly that basis). No
// static mutable state anywhere.
//
// This stream represents live candidates, not claimed visibility, shadowing,
// submitted counts or final parity; separate comparisons observe the actual
// original R4 lights.
// Author: Qwen3.8-Max (OpenAI, T3 Code)

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace level_lighting {

enum class Kind : uint32_t { Point = 1, Spot = 2, OmniFace = 3 };

// One 64-byte light row; field order is frozen (it is the receipt order).
struct Light { float position[3]{}; float invRange2=0; float direction[3]{}; float cosHalf=0; float color[3]{}; float specular=0; Kind kind{}; uint32_t shadow=0; float range=0; float lod=0; };
static_assert(sizeof(Light) == 64, "level_lighting::Light must be 64 bytes");
static_assert(alignof(Light) == 4, "level_lighting::Light must align as floats");
static_assert(offsetof(Light, position) == 0, "Light::position must sit at offset 0");
static_assert(offsetof(Light, invRange2) == 12, "Light::invRange2 must sit at offset 12");
static_assert(offsetof(Light, direction) == 16, "Light::direction must sit at offset 16");
static_assert(offsetof(Light, cosHalf) == 28, "Light::cosHalf must sit at offset 28");
static_assert(offsetof(Light, color) == 32, "Light::color must sit at offset 32");
static_assert(offsetof(Light, specular) == 44, "Light::specular must sit at offset 44");
static_assert(offsetof(Light, kind) == 48, "Light::kind must sit at offset 48");
static_assert(offsetof(Light, shadow) == 52, "Light::shadow must sit at offset 52");
static_assert(offsetof(Light, range) == 56, "Light::range must sit at offset 56");
static_assert(offsetof(Light, lod) == 60, "Light::lod must sit at offset 60");

struct Stream { bool active=false; uint32_t generation=0; float view[16]{}; float projection[16]{}; float ambient[4]{}; float environment[4]{}; float sunColor[4]{}; float sunDirection[4]{}; float fog[4]{}; float rain=0; float wetness=0; float fogDensity=0; uint32_t sunActive=0; std::vector<Light> lights; };

namespace detail {

// FNV-1a 64 over explicit little-endian words; host-endianness independent.
inline constexpr uint64_t kFnvOffsetBasis = 14695981039346656037ULL; // 0xcbf29ce484222325
inline constexpr uint64_t kFnvPrime = 1099511628211ULL;
inline constexpr size_t kMaxLights = 1024;

inline void fnvByte(uint64_t& state, uint8_t b) {
    state ^= static_cast<uint64_t>(b);
    state *= kFnvPrime;
}

inline void fnvU32(uint64_t& state, uint32_t v) {
    fnvByte(state, static_cast<uint8_t>(v & 0xFFu));
    fnvByte(state, static_cast<uint8_t>((v >> 8) & 0xFFu));
    fnvByte(state, static_cast<uint8_t>((v >> 16) & 0xFFu));
    fnvByte(state, static_cast<uint8_t>((v >> 24) & 0xFFu));
}

inline uint32_t floatBits(float v) {
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    return bits;
}

// Unit length and orthogonality tolerance of the frozen contract v1.
inline constexpr double kUnitTolerance = 1e-4;
// Relative tolerance of the invRange2 producer-formula match.
inline constexpr double kInvRange2RelTolerance = 1e-5;

inline bool unitLength3(const float v[3]) {
    const double x = v[0], y = v[1], z = v[2];
    const double len = std::sqrt(x * x + y * y + z * z);
    return std::fabs(len - 1.0) <= kUnitTolerance;
}

// Rows 0..2 xyz of a row-vector matrix: each unit length and pairwise
// orthogonal within the tolerance.
inline bool orthonormalAxes(const float m[16]) {
    for (uint32_t i = 0; i < 3u; ++i) {
        if (!unitLength3(&m[4u * i]))
            return false;
    }
    for (uint32_t i = 0; i < 3u; ++i) {
        for (uint32_t j = i + 1; j < 3u; ++j) {
            const double dot =
                static_cast<double>(m[4u * i + 0u]) * static_cast<double>(m[4u * j + 0u]) +
                static_cast<double>(m[4u * i + 1u]) * static_cast<double>(m[4u * j + 1u]) +
                static_cast<double>(m[4u * i + 2u]) * static_cast<double>(m[4u * j + 2u]);
            if (std::fabs(dot) > kUnitTolerance)
                return false;
        }
    }
    return true;
}

inline bool finite4(const float v[4]) {
    for (uint32_t i = 0; i < 4u; ++i) {
        if (!std::isfinite(v[i]))
            return false;
    }
    return true;
}

inline bool finiteLight(const Light& l) {
    for (uint32_t i = 0; i < 3u; ++i) {
        if (!std::isfinite(l.position[i]) || !std::isfinite(l.direction[i]) || !std::isfinite(l.color[i]))
            return false;
    }
    return std::isfinite(l.invRange2) && std::isfinite(l.cosHalf) &&
           std::isfinite(l.specular) && std::isfinite(l.range) && std::isfinite(l.lod);
}

// Frozen candidate order: v_shadowed (group 0), then v_point (group 1),
// then v_spot (group 2). Per-light legality runs before this is consulted.
inline uint32_t groupOf(const Light& l) {
    if (l.shadow == 1u)
        return 0u;
    return l.kind == Kind::Point ? 1u : 2u;
}

// Shared strict body; error receives a short failure token when non-null and
// stays untouched on success. Fails closed on every violation; inputs are
// never clamped, rescaled or repaired.
inline bool validateImpl(const Stream& s, std::string* error) {
    const auto fail = [error](const char* token) {
        if (error)
            *error = token;
        return false;
    };
    if (!s.active) {
        if (s.generation != 0u)
            return fail("disabled_generation_nonzero");
        if (!s.lights.empty())
            return fail("disabled_lights_present");
        return true;
    }
    if (s.generation == 0u)
        return fail("active_generation_zero");
    if (s.lights.size() > kMaxLights)
        return fail("light_count_exceeds_limit");
    // Every scalar finite first, so the ordered range checks below never
    // compare NaN as a number.
    for (uint32_t i = 0; i < 16u; ++i) {
        if (!std::isfinite(s.view[i]) || !std::isfinite(s.projection[i]))
            return fail("non_finite_matrix");
    }
    if (!finite4(s.ambient) || !finite4(s.environment) || !finite4(s.sunColor) ||
        !finite4(s.sunDirection) || !finite4(s.fog))
        return fail("non_finite_env_scalar");
    if (!std::isfinite(s.rain) || !std::isfinite(s.wetness) || !std::isfinite(s.fogDensity))
        return fail("non_finite_weather_scalar");
    for (const Light& l : s.lights) {
        if (!finiteLight(l))
            return fail("non_finite_light_scalar");
    }
    // View: exact affine tail, approximately orthonormal xyz rows.
    if (!(s.view[3] == 0.0f && s.view[7] == 0.0f && s.view[11] == 0.0f && s.view[15] == 1.0f))
        return fail("view_not_affine");
    if (!orthonormalAxes(s.view))
        return fail("view_axes_not_orthonormal");
    // Projection: row-vector perspective.
    if (!(std::fabs(static_cast<double>(s.projection[11]) - 1.0) <= kUnitTolerance))
        return fail("projection_not_perspective");
    if (!(s.projection[15] == 0.0f))
        return fail("projection_not_perspective");
    if (!(s.projection[0] > 0.0f) || !(s.projection[5] > 0.0f))
        return fail("projection_not_perspective");
    if (!(s.projection[14] < 0.0f))
        return fail("projection_not_perspective");
    // Sun: 0/1 flag; an active sun needs a unit view-space direction.
    if (s.sunActive > 1u)
        return fail("illegal_sun_active");
    if (s.sunActive == 1u && !unitLength3(s.sunDirection))
        return fail("sun_direction_not_unit");
    // Lights: per-light rules, then the frozen group order with a stable
    // nonincreasing range inside each group.
    bool first = true;
    uint32_t previousGroup = 0;
    float previousRange = 0.0f;
    for (const Light& l : s.lights) {
        if (l.kind != Kind::Point && l.kind != Kind::Spot && l.kind != Kind::OmniFace)
            return fail("illegal_light_kind");
        if (l.shadow > 1u)
            return fail("illegal_light_shadow");
        if (!(l.color[0] >= 0.0f) || !(l.color[1] >= 0.0f) || !(l.color[2] >= 0.0f))
            return fail("negative_light_rgb");
        if (!(l.specular >= 0.0f))
            return fail("negative_light_specular");
        if (!(l.range > 0.0f))
            return fail("non_positive_light_range");
        if (!(l.invRange2 > 0.0f))
            return fail("non_positive_inv_range2");
        // Producer formula in float32: 1.f / ((.95f * range) * (.95f * range)).
        const float scaled = 0.95f * l.range;
        const float expected = 1.0f / (scaled * scaled);
        if (!std::isfinite(expected) ||
            std::fabs(static_cast<double>(l.invRange2) - static_cast<double>(expected)) >
                kInvRange2RelTolerance * static_cast<double>(expected))
            return fail("inv_range2_formula_mismatch");
        if (!(l.lod >= 0.0f && l.lod <= 1.0f))
            return fail("light_lod_out_of_range");
        if (l.kind == Kind::Point) {
            if (l.shadow != 0u)
                return fail("point_light_shadowed");
            if (!(l.lod == 1.0f))
                return fail("point_lod_not_one");
            if (!(l.direction[0] == 0.0f && l.direction[1] == 0.0f && l.direction[2] == 0.0f))
                return fail("point_direction_nonzero");
            if (!(l.cosHalf == 0.0f))
                return fail("point_cos_half_nonzero");
        } else {
            if (l.kind == Kind::OmniFace && l.shadow != 1u)
                return fail("omni_face_unshadowed");
            if (!unitLength3(l.direction))
                return fail("light_direction_not_unit");
            if (!(l.cosHalf >= -1.0f && l.cosHalf <= 1.0f))
                return fail("cos_half_out_of_range");
        }
        const uint32_t group = groupOf(l);
        if (!first) {
            if (group < previousGroup)
                return fail("light_groups_out_of_order");
            if (group == previousGroup && l.range > previousRange)
                return fail("light_range_increases_in_group");
        }
        previousGroup = group;
        previousRange = l.range;
        first = false;
    }
    return true;
}

} // namespace detail

inline bool validate(const Stream& s) {
    return detail::validateImpl(s, nullptr);
}

// Same strict check, reporting a short failure token; clears the string on
// success.
inline bool validate(const Stream& s, std::string& error) {
    error.clear();
    return detail::validateImpl(s, &error);
}

// Frozen word layout: 58 + 16 * count raw LE u32 words for an active stream,
// empty for a disabled one. Floats bitcast, no padding, no struct dumps.
inline std::vector<uint32_t> receipt(const Stream& s) {
    std::vector<uint32_t> words;
    if (!s.active)
        return words;
    words.reserve(58u + 16u * s.lights.size());
    words.push_back(s.generation);
    words.push_back(static_cast<uint32_t>(s.lights.size()));
    for (uint32_t i = 0; i < 16u; ++i) words.push_back(detail::floatBits(s.view[i]));
    for (uint32_t i = 0; i < 16u; ++i) words.push_back(detail::floatBits(s.projection[i]));
    for (uint32_t i = 0; i < 4u; ++i) words.push_back(detail::floatBits(s.ambient[i]));
    for (uint32_t i = 0; i < 4u; ++i) words.push_back(detail::floatBits(s.environment[i]));
    for (uint32_t i = 0; i < 4u; ++i) words.push_back(detail::floatBits(s.sunColor[i]));
    for (uint32_t i = 0; i < 4u; ++i) words.push_back(detail::floatBits(s.sunDirection[i]));
    for (uint32_t i = 0; i < 4u; ++i) words.push_back(detail::floatBits(s.fog[i]));
    words.push_back(detail::floatBits(s.rain));
    words.push_back(detail::floatBits(s.wetness));
    words.push_back(detail::floatBits(s.fogDensity));
    words.push_back(s.sunActive);
    for (const Light& l : s.lights) {
        for (uint32_t i = 0; i < 3u; ++i) words.push_back(detail::floatBits(l.position[i]));
        words.push_back(detail::floatBits(l.invRange2));
        for (uint32_t i = 0; i < 3u; ++i) words.push_back(detail::floatBits(l.direction[i]));
        words.push_back(detail::floatBits(l.cosHalf));
        for (uint32_t i = 0; i < 3u; ++i) words.push_back(detail::floatBits(l.color[i]));
        words.push_back(detail::floatBits(l.specular));
        words.push_back(static_cast<uint32_t>(l.kind));
        words.push_back(l.shadow);
        words.push_back(detail::floatBits(l.range));
        words.push_back(detail::floatBits(l.lod));
    }
    return words;
}

// FNV-1a 64 over the entire receipt LE bytes; the disabled digest is the
// offset basis. Only validated input may be digested (usage rule).
inline uint64_t digest(const Stream& s) {
    uint64_t state = detail::kFnvOffsetBasis;
    for (uint32_t word : receipt(s))
        detail::fnvU32(state, word);
    return state;
}

// N7 M1 deferred direct light BRDF (D). One view's deferred direct terms:
// response is the live dynamic specular response (x,y) and flora SSS scales
// (z,w); sun is the UNSCALED environment sun color (xyz, w = 0), never the
// adapted light color. Additive only: the Stream/receipt contract above is
// untouched. Direct rows by Muse Spark (Meta, T3 Code).
struct Direct { bool active=false; float response[4]{}; float sun[4]{}; };

// Strict fail-closed check. Inactive is valid exactly when all eight words
// are numerically zero. Active requires every word finite, response x,y,w
// in [0,1], response z in [0,10], sun xyz finite and nonnegative, sun w = 0.
inline bool validateDirect(const Direct& d) {
    if (!d.active) {
        for (uint32_t i = 0; i < 4u; ++i) {
            if (d.response[i] != 0.0f || d.sun[i] != 0.0f)
                return false;
        }
        return true;
    }
    for (uint32_t i = 0; i < 4u; ++i) {
        if (!std::isfinite(d.response[i]) || !std::isfinite(d.sun[i]))
            return false;
    }
    if (!(d.response[0] >= 0.0f && d.response[0] <= 1.0f))
        return false;
    if (!(d.response[1] >= 0.0f && d.response[1] <= 1.0f))
        return false;
    if (!(d.response[2] >= 0.0f && d.response[2] <= 10.0f))
        return false;
    if (!(d.response[3] >= 0.0f && d.response[3] <= 1.0f))
        return false;
    if (!(d.sun[0] >= 0.0f && d.sun[1] >= 0.0f && d.sun[2] >= 0.0f))
        return false;
    if (!(d.sun[3] == 0.0f))
        return false;
    return true;
}

} // namespace level_lighting
