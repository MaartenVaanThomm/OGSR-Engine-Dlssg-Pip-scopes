#pragma once
// N7 local-light receiver stream (B). Standalone standard C++20 header
// (C++ standard library + level_catalog.h / level_lighting.h /
// level_model_surface.h / level_shadow.h only): no D3D/DXGI/Vulkan/engine
// types appear here and level_view.h is NOT included by this header.
// level_view.h includes this header instead and appends one
// level_local::Stream local{} at the very end of level_view::View after
// meadow, so the producer, both render adapters and the observer validate
// the same words. Additive only: every earlier mode keeps its exact
// previous bytes.
//
// One Volume is one shadowed local light of one playback view. ordinal is
// the light's index in level_lighting::Stream::lights inside the contiguous
// shadow==1 prefix, edge is the physical shadow tile edge in texels,
// graph is the shared level_shadow::Cascade draw graph whose transform is
// the world->light clip X.S.combine (projection built by
// optimize_smap_size), shadow maps camera view to the standalone tile
// normalized [0,1] (1 px inset, .5 texel offset, no atlas placement) and
// lmap maps camera view to the projected texture keeping the R4 .5/3072
// atlas shift. All three are row-major row-vector float4x4. A real
// physical D3D12 depth array may scale the normalized tile UV by
// edge/arrayEdge; that scaling lives in the backend, never here. No R4
// input is injected: every word comes from the validated streams.
//
// Texel adjust (standalone-tile form of r4_rendertarget_accum_spot.cpp):
// d=(edge-2)/edge for shadow else 1; dx=dy=1/edge for shadow else 0;
// texel=.5/edge for shadow else .5/3072; rows (.5*d,0,0,0),
// (0,-.5*d,0,0), (0,0,DEPTH_SCALE,0),
// (.5*d+dx+texel,.5*d+dy+texel,DEPTH_BIAS,1), with
// DEPTH_SCALE=asfloat(0x3f800054) ~1.00001 (ps_r2_ls_depth_scale) and
// DEPTH_BIAS=asfloat(0xb851b717) ~-0.00005 (ps_r2_ls_depth_bias).
//
// validate() is the strict fail-closed check. Inactive streams are valid
// exactly with generation zero, no cookie, no cookie2, a zero mask and no
// volumes, regardless of
// the lighting stream. Active streams require a nonzero generation matched
// by an active lighting stream, a ready native catalog, an exact 1:1 ordered
// shadow prefix (volumes.size() equals the leading shadow==1 count,
// volume[i].ordinal == i, every prefix kind Spot/OmniFace, no other shadow
// flags anywhere), at most kMaxVolumes volumes, an empty prefix staying
// legal, 1024<=edge<=1536 per volume, validateDraws() per graph with at
// most 65536 statics+treeBatches+dynamic draws summed over all volumes,
// one shared cookie (validateImage, any name) when the prefix holds a
// shadowed Spot and none when it holds only OmniFace; a second distinct
// spot cookie (cookie2, validateImage, any name, identity- and
// hash-distinct from cookie) appears only with a second distinct Spot,
// with cookie2Mask bit i set iff volume i uses cookie2 (never on
// OmniFace, the first Spot or out of range; zero iff cookie2 is null).
// Every
// graph/shadow/lmap word is finite; graph.transform keeps the perspective
// clip shape (fourth-column XYZ unit, first three XYZ axis columns of
// positive length and mutually perpendicular, never affine); its fourth
// column matches the view-space light direction rotated to world and the
// view-space light position projects through it to x,y,w = 0. Both
// receivers satisfy the independent forward relation
// lighting.view * receiver = graph.transform * texelAdjust in
// double-precision standard row-vector products within
// .0002 + .00001 * (sum of |terms|) per element, which is what rejects a
// swapped receiver, a wrong inset or a malformed matrix. The column-shape
// gate applies to graph.transform only: shadow/lmap inherit the
// perspective shape through the forward relation, which fully determines
// them, so no second shape gate is observable there. inspect selects the
// full draw-graph and image rehash (true) or the O(1) metadata path
// (false). No allocation, no exceptions.
// Author: Muse Spark 1.3 (Meta, T3 Code)

#include <bit>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include "level_catalog.h"
#include "level_lighting.h"
#include "level_model_surface.h"
#include "level_shadow.h"

namespace level_local {

inline constexpr uint32_t kMaxVolumes = 64;
inline constexpr uint32_t kMinEdge = 1024;
inline constexpr uint32_t kMaxEdge = 1536;
inline constexpr uint32_t kAtlasSize = 3072;
inline constexpr uint64_t kMaxTotalDraws = 65536;

struct Volume {
    uint32_t ordinal = 0;
    uint32_t edge = 0;
    level_shadow::Cascade graph{};
    float shadow[16]{};
    float lmap[16]{};
};

struct Stream {
    bool active = false;
    uint32_t generation = 0;
    std::vector<Volume> volumes{};
    std::shared_ptr<const level_model_surface::Image> cookie{};
    // Second distinct projected spot image of the same view. Null when the
    // prefix holds zero or one distinct spot cookie; cookie2Mask bit i
    // (0..63) is set iff shadow volume i uses cookie2, indexed by the
    // original ordinal.
    std::shared_ptr<const level_model_surface::Image> cookie2{};
    uint64_t cookie2Mask = 0;
};

namespace detail {

inline constexpr float kDepthScale = std::bit_cast<float>(0x3f800054u);
inline constexpr float kDepthBias = std::bit_cast<float>(0xb851b717u);
inline constexpr double kUnitTolerance = 1e-4;
inline constexpr double kCosTolerance = 1e-3;
inline constexpr double kDirTolerance = 1e-3;
inline constexpr double kAbsFloor = 0.0002;
inline constexpr double kRelTerm = 0.00001;

inline double columnLength(const float m[16], int col) noexcept {
    const double x = static_cast<double>(m[col]);
    const double y = static_cast<double>(m[col + 4]);
    const double z = static_cast<double>(m[col + 8]);
    return std::sqrt(x * x + y * y + z * z);
}

inline double columnDot(const float m[16], int a, int b) noexcept {
    return static_cast<double>(m[a]) * static_cast<double>(m[b]) +
           static_cast<double>(m[a + 4]) * static_cast<double>(m[b + 4]) +
           static_cast<double>(m[a + 8]) * static_cast<double>(m[b + 8]);
}

// Perspective clip shape of a world->light clip matrix: finite words,
// unit fourth-column XYZ (the world light direction, which also rejects
// the affine/orthographic form whose fourth column is (0,0,0)), positive
// first-three column XYZ lengths and mutually perpendicular axis columns.
inline bool checkClipShape(const float m[16]) noexcept {
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(m[i]))
            return false;
    }
    const double l3 = columnLength(m, 3);
    if (!(l3 > 0.0) || std::fabs(l3 - 1.0) > kUnitTolerance)
        return false;
    double len[3] = {columnLength(m, 0), columnLength(m, 1), columnLength(m, 2)};
    for (int i = 0; i < 3; ++i) {
        if (!(len[i] > 1e-6) || !std::isfinite(len[i]))
            return false;
    }
    const int pairs[3][2] = {{0, 1}, {0, 2}, {1, 2}};
    for (const auto& p : pairs) {
        const double cos = std::fabs(columnDot(m, p[0], p[1])) / (len[p[0]] * len[p[1]]);
        if (!(cos <= kCosTolerance))
            return false;
    }
    return true;
}

// Standalone-tile texel adjust of the brief, row-major float.
inline void texelAdjust(uint32_t edge, bool shadow, float t[16]) noexcept {
    double d, dx, dy, tex;
    if (shadow) {
        d = static_cast<double>(edge - 2) / static_cast<double>(edge);
        dx = 1.0 / static_cast<double>(edge);
        dy = dx;
        tex = 0.5 / static_cast<double>(edge);
    } else {
        d = 1.0;
        dx = 0.0;
        dy = 0.0;
        tex = 0.5 / static_cast<double>(kAtlasSize);
    }
    t[0] = static_cast<float>(0.5 * d);
    t[1] = 0.0f;
    t[2] = 0.0f;
    t[3] = 0.0f;
    t[4] = 0.0f;
    t[5] = static_cast<float>(-0.5 * d);
    t[6] = 0.0f;
    t[7] = 0.0f;
    t[8] = 0.0f;
    t[9] = 0.0f;
    t[10] = kDepthScale;
    t[11] = 0.0f;
    t[12] = static_cast<float>(0.5 * d + dx + tex);
    t[13] = static_cast<float>(0.5 * d + dy + tex);
    t[14] = kDepthBias;
    t[15] = 1.0f;
}

// Exact forward relation lighting.view * receiver = graph * adjust in
// double-precision standard row-vector products, per element within
// .0002 + .00001 * (sum of |terms| of both sides): tight on rotation
// rows, loose on translated rows, which is what keeps a swapped receiver
// or a wrong inset failing while large worlds pass.
inline bool checkForward(const float v[16], const float r[16], const float g[16],
                         const float t[16]) noexcept {
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            double left = 0.0, right = 0.0, scale = 0.0;
            for (int k = 0; k < 4; ++k) {
                const double p = static_cast<double>(v[i * 4 + k]) * static_cast<double>(r[k * 4 + j]);
                const double q = static_cast<double>(g[i * 4 + k]) * static_cast<double>(t[k * 4 + j]);
                left += p;
                right += q;
                scale += std::fabs(p) + std::fabs(q);
            }
            if (!(std::fabs(left - right) <= kAbsFloor + kRelTerm * scale))
                return false;
        }
    }
    return true;
}

// Graph/light-frame agreement: the graph fourth column is the view-space
// light direction rotated to world, and the view-space light position
// projects through the graph to x,y,w = 0 (row-vector convention).
inline bool checkLightFrame(const float g[16], const level_lighting::Light& light,
                            const float v[16]) noexcept {
    // Rigid inverse of the view: transpose rotation, translation -t*R'.
    double w[16];
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j)
            w[i * 4 + j] = static_cast<double>(v[j * 4 + i]);
        w[i * 4 + 3] = 0.0;
    }
    for (int j = 0; j < 3; ++j) {
        double s = 0.0;
        for (int k = 0; k < 3; ++k)
            s += static_cast<double>(v[12 + k]) * static_cast<double>(v[j * 4 + k]);
        w[12 + j] = -s;
    }
    w[15] = 1.0;
    // Direction to world (rotation only), renormalized.
    double dw[3] = {0.0, 0.0, 0.0};
    for (int j = 0; j < 3; ++j) {
        for (int k = 0; k < 3; ++k)
            dw[j] += static_cast<double>(light.direction[k]) * w[k * 4 + j];
    }
    const double dl = std::sqrt(dw[0] * dw[0] + dw[1] * dw[1] + dw[2] * dw[2]);
    if (!(dl > 1e-6))
        return false;
    const int col[3] = {3, 7, 11};
    for (int c = 0; c < 3; ++c) {
        if (!(std::fabs(static_cast<double>(g[col[c]]) - dw[c] / dl) <= kDirTolerance))
            return false;
    }
    // Position to world, then through the graph.
    double pw[4] = {0.0, 0.0, 0.0, 1.0};
    for (int j = 0; j < 3; ++j) {
        double s = 0.0;
        for (int k = 0; k < 3; ++k)
            s += static_cast<double>(light.position[k]) * w[k * 4 + j];
        pw[j] = s + w[12 + j];
    }
    const int want[3] = {0, 1, 3};
    for (int n = 0; n < 3; ++n) {
        const int j = want[n];
        double q = 0.0, scale = 0.0;
        for (int k = 0; k < 4; ++k) {
            const double p = pw[k] * static_cast<double>(g[k * 4 + j]);
            q += p;
            scale += std::fabs(p);
        }
        if (!(std::fabs(q) <= kAbsFloor + kRelTerm * scale))
            return false;
    }
    return true;
}

} // namespace detail

inline bool validate(const Stream& s, const level_lighting::Stream& lights,
                     const level_catalog::Catalog& cat, uint32_t imageCount, bool inspect) noexcept {
    if (!s.active) {
        return s.generation == 0u && s.volumes.empty() && s.cookie == nullptr &&
               s.cookie2 == nullptr && s.cookie2Mask == 0u;
    }
    if (s.generation == 0u)
        return false;
    if (!lights.active || lights.generation == 0u || lights.generation != s.generation)
        return false;
    for (float f : lights.view) {
        if (!std::isfinite(f))
            return false;
    }
    if (!cat.ready || !cat.nativeMode)
        return false;
    // Contiguous shadow==1 prefix: its length is the volume count, no
    // shadow flag may hide past an unshadowed light, and no flag but 0/1
    // is legal anywhere.
    size_t prefix = 0;
    while (prefix < lights.lights.size() && lights.lights[prefix].shadow == 1u)
        ++prefix;
    for (const auto& li : lights.lights) {
        if (li.shadow > 1u)
            return false;
    }
    for (size_t i = prefix; i < lights.lights.size(); ++i) {
        if (lights.lights[i].shadow == 1u)
            return false;
    }
    for (size_t i = 0; i < prefix; ++i) {
        const auto kind = lights.lights[i].kind;
        if (kind != level_lighting::Kind::Spot && kind != level_lighting::Kind::OmniFace)
            return false;
    }
    if (s.volumes.size() != prefix || prefix > kMaxVolumes)
        return false;
    // First shared cookie for a shadowed Spot, none for OmniFace only; an
    // optional second distinct cookie covers exactly one more Spot identity.
    bool anySpot = false;
    size_t firstSpot = prefix;
    for (size_t i = 0; i < prefix; ++i) {
        if (lights.lights[i].kind == level_lighting::Kind::Spot) {
            if (!anySpot)
                firstSpot = i;
            anySpot = true;
        }
    }
    if (anySpot) {
        if (s.cookie == nullptr || !level_model_surface::validateImage(*s.cookie, inspect))
            return false;
        if (s.cookie2 == nullptr) {
            if (s.cookie2Mask != 0u)
                return false;
        } else {
            if (!level_model_surface::validateImage(*s.cookie2, inspect))
                return false;
            if (s.cookie2 == s.cookie || s.cookie2->hash == s.cookie->hash)
                return false;
            if (s.cookie2Mask == 0u)
                return false;
        }
    } else {
        if (s.cookie != nullptr || s.cookie2 != nullptr || s.cookie2Mask != 0u)
            return false;
    }
    // Mask shape: zero iff no cookie2; no bit on OmniFace, the first Spot
    // or out of range. Shifts stay below 64 by testing bits with a right
    // shift, never (1ULL << i) at i == 64.
    if (s.cookie2 == nullptr) {
        if (s.cookie2Mask != 0u)
            return false;
    } else {
        for (size_t i = 0; i < 64; ++i) {
            const bool bit = ((s.cookie2Mask >> i) & 1ULL) != 0ULL;
            if (!bit)
                continue;
            if (i >= prefix)
                return false;
            if (lights.lights[i].kind != level_lighting::Kind::Spot)
                return false;
            if (i == firstSpot)
                return false;
        }
    }
    uint64_t total = 0;
    for (size_t i = 0; i < prefix; ++i) {
        const Volume& v = s.volumes[i];
        if (v.ordinal != static_cast<uint32_t>(i))
            return false;
        if (v.edge < kMinEdge || v.edge > kMaxEdge)
            return false;
        for (int k = 0; k < 16; ++k) {
            if (!std::isfinite(v.shadow[k]) || !std::isfinite(v.lmap[k]))
                return false;
        }
        if (!detail::checkClipShape(v.graph.transform))
            return false;
        if (!detail::checkLightFrame(v.graph.transform, lights.lights[i], lights.view))
            return false;
        float shadowAdjust[16]{};
        float lmapAdjust[16]{};
        detail::texelAdjust(v.edge, true, shadowAdjust);
        detail::texelAdjust(v.edge, false, lmapAdjust);
        if (!detail::checkForward(lights.view, v.shadow, v.graph.transform, shadowAdjust))
            return false;
        if (!detail::checkForward(lights.view, v.lmap, v.graph.transform, lmapAdjust))
            return false;
        if (!level_shadow::validateDraws(v.graph, cat, imageCount, inspect))
            return false;
        total += static_cast<uint64_t>(v.graph.statics.size()) + v.graph.treeBatches + v.graph.dynamic;
        if (total > kMaxTotalDraws)
            return false;
    }
    return true;
}

} // namespace level_local
