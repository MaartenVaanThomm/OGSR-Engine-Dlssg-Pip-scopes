#pragma once
// N7 M4 transparent stream contracts (level_transparent). Standalone standard
// C++20 header (C++ standard library + level_catalog.h + level_texture.h +
// level_model_surface.h + level_shadow_model.h + level_reflection.h +
// level_wallmark.h only): no D3D/DXGI/Vulkan/engine types appear here.
// level_view.h is not included by this header and must stay unchanged.
//
// One Draw names one transparent draw in submission order. ordinal is the
// actual global position inside its own list (sorted or distort): ordinals
// are strictly increasing below kMaxDraws within each list, with gaps where
// the sibling route owns positions. family names the exact VS/PS pairing
// classify() accepts. distance2 is the squared view-space distance the
// producer measured (nonincreasing along sorted, exactly 0 on distort) and
// lod is the caller word in [0,1]. Model families (Planes, Environment,
// Diffuse, Collimator, Glass) carry the complete level_shadow_model::Draw
// geometry packet plus the base surface image, the full-VB normal rows and,
// only on Environment, the reflection cube. Lightmap carries no model
// payload, normals, base or cube: its level_wallmark::Draw is rederived from
// the catalogs and its hemiImage/lightImage name texture slots.
//
// Sorted draws with state bit 9 (kHudState) are HUD draws: checked against
// hudProjection, never Lightmap, all after the world draws, with their own
// nonincreasing distance2 order.
//
// classify() matches the exact VS and PS names per family, case sensitively,
// with no prefix fallback, and requires the mesh influence count to equal
// the VS suffix digit. Only a successful classification writes out. Scope
// (family 7) classifies for N8 recognition but no list accepts it yet.
//
// validateNormals() checks one normal table against an expected full-VB row
// count: nonzero count within level_model_surface::maxVertices, exact row
// match, nonzero hash; inspect=true additionally requires finite xyz and an
// exact FNV-1a match of level_model_surface::hashBytes over the contiguous
// 12-byte rows.
//
// validate() fail-closes a whole stream. An inactive stream is valid exactly
// when generation is 0, affects is 0 and both lists are empty; the transform
// and both catalogs are not read. An active stream needs a nonzero
// generation, a finite affects value, a non-null finite row-major 16-float
// viewProjection even when both lists are empty, and at most kMaxDraws draws
// per list. Sorted draws use families 1..5 with finite nonnegative
// nonincreasing distance2; distort draws use family 6 only with distance2
// exactly 0. Every draw needs lod finite in [0,1]. A model draw mirrors
// level_emissive::validate: its model ordinal and lod equal the outer words,
// no cutout alpha image with alphaRef exactly 0, a present mesh whose
// influence count the family allows (Planes 0..1, Environment 0..1, Diffuse 0,
// Collimator 0..1, Glass 0..1), a type 5 (ST) window that covers the whole mesh
// or a type 4 (PM) window, validateDraw(model, viewProjection, inspect), and
// a base image that passes level_model_surface::validateImage with the same
// inspect flag; the cube passes level_reflection::validate with the same
// flag exactly on Environment and must be absent elsewhere. hemi/sun must be
// finite exactly on Environment and Diffuse and exactly 0 elsewhere; the
// unused level draw must equal the default via
// level_wallmark::detail::sameDraw and both extra image ids must stay unset.
// A Lightmap draw instead rederives its level draw exactly through
// level_wallmark::select with the outer ordinal, the stored visual and
// image, the outer distance2 and the outer lod as the render word, requires
// the mandatory six-element stride-32 layout with Short2 uv0 at 24 and
// Short2 uv1 at 28 (position/normal/tangent/binormal exactly as wallmark),
// and requires both extra image ids to name textures. inspect=false keeps
// the per-draw path O(1) for the metadata validateDraw itself already
// limits. Sharing meshes, images, cubes and normal tables across draws is
// legal. No allocation, no I/O, no exceptions.
//
// Author: Muse Spark (Meta, T3 Code)

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string_view>
#include <vector>

#include "level_catalog.h"
#include "level_model_surface.h"
#include "level_reflection.h"
#include "level_shadow_model.h"
#include "level_texture.h"
#include "level_wallmark.h"

namespace level_transparent {

// Draw::state from the pass's own blend and depth state, never from family or
// shader pair. The values are D3D11_BLEND's. 0: a combination N7 refuses.
inline constexpr std::uint32_t passState(bool blend, bool add, std::uint32_t source, std::uint32_t destination,
    bool depthWrite) noexcept {
    constexpr std::uint32_t one = 2, sourceAlpha = 5, inverseSourceAlpha = 6;
    if (!blend || !add)
        return 0;
    const std::uint32_t mode = source == sourceAlpha && destination == inverseSourceAlpha ? 1u
        : source == one && destination == one ? 2u : source == sourceAlpha && destination == one ? 3u : 0u;
    return mode ? mode | (depthWrite ? 0x100u : 0u) : 0u;
}

// The numeric values are the transparent family words, so they must never
// change.
enum class Family : std::uint32_t { Planes = 1, Environment = 2, Diffuse = 3, Collimator = 4, Lightmap = 5, Glass = 6, Scope = 7 };

// One 12-byte normal row: three packed floats, no padding.
struct Normal {
    float xyz[3]{};
};
static_assert(sizeof(Normal) == 12, "level_transparent::Normal must be 12 bytes");
static_assert(offsetof(Normal, xyz) == 0, "xyz must sit at byte 0");

// One full-VB normal table plus its FNV-1a hash over the contiguous rows.
struct Normals {
    std::vector<Normal> rows{};
    std::uint64_t hash = 0;
};

// Exact row-count and hash check of one normal table. rows is the expected
// full-VB count (> 0, at most level_model_surface::maxVertices). inspect=true
// additionally requires every xyz finite and an exact
// level_model_surface::hashBytes match over rows.size()*12 contiguous bytes.
inline bool validateNormals(const Normals& normals, std::size_t rows, bool inspect) noexcept {
    if (rows == 0u || rows > level_model_surface::maxVertices)
        return false;
    if (normals.rows.size() != rows)
        return false;
    if (normals.hash == 0u)
        return false;
    if (!inspect)
        return true;
    for (const Normal& n : normals.rows) {
        for (float v : n.xyz) {
            if (!std::isfinite(v))
                return false;
        }
    }
    return level_model_surface::hashBytes(normals.rows.data(), rows * sizeof(Normal)) == normals.hash;
}

struct Draw {
    std::uint32_t ordinal = 0;
    Family family{};
    float distance2 = 0;
    float lod = 0;
    level_shadow_model::Draw model{};
    std::shared_ptr<const Normals> normals{};
    std::shared_ptr<const level_model_surface::Image> base{};
    std::shared_ptr<const level_reflection::Cube> cube{};
    float hemi = 0;
    float sun = 0;
    level_wallmark::Draw level{};
    std::uint32_t hemiImage = UINT32_MAX;
    std::uint32_t lightImage = UINT32_MAX;
    // Bits 0-7 blend (1 SRCALPHA/INVSRCALPHA, 2 ONE/ONE, 3 SRCALPHA/ONE), bit 8 depth write.
    // 0: unset. forward_collimator is 1, models_collimsight 3.
    std::uint32_t state = 0;
};

// Draw::state bit 9: drawn under the HUD transform (mapHUDSorted). Sorted
// list only, after every world entry.
inline constexpr std::uint32_t kHudState = 0x200u;

struct Stream {
    bool active = false;
    std::uint32_t generation = 0;
    float affects = 0;
    std::vector<Draw> sorted{};
    std::vector<Draw> distort{};
};

inline constexpr std::uint32_t kMaxDraws = 4096u;

// Exact-name classification of one VS/PS pairing for a mesh with the given
// influence count, which must equal the VS suffix digit. Writes out only on
// success.
inline bool classify(std::string_view vs, std::string_view ps, std::uint32_t influences, Family& out) noexcept {
    static constexpr struct {
        const char* vs;
        const char* ps;
        std::uint32_t influences;
        Family family;
    } kPairs[] = {
        {"model_def_lplanes_0", "base_lplanes", 0, Family::Planes},
        {"model_def_lplanes_1", "base_lplanes", 1, Family::Planes},
        {"model_env_lq_0", "model_env_lq", 0, Family::Environment},
        {"model_env_lq_1", "model_env_lq", 1, Family::Environment},
        {"model_def_lq_0", "model_def_lq", 0, Family::Diffuse},
        {"model_def_lplanes_0", "models_collimsight", 0, Family::Collimator},
        {"model_def_lplanes_1", "models_collimsight", 1, Family::Collimator},
        {"lmapE", "lmapE", 0, Family::Lightmap},
        {"model_distort4glass_0", "particle_distort", 0, Family::Glass},
        {"model_distort4glass_1", "particle_distort", 1, Family::Glass},
        {"3dss_reticle_0", "3dss_reticle", 0, Family::Scope},
    };
    for (const auto& entry : kPairs) {
        if (vs == entry.vs && ps == entry.ps && influences == entry.influences) {
            out = entry.family;
            return true;
        }
    }
    return false;
}

namespace detail {

inline bool isDefaultModel(const level_shadow_model::Draw& g) noexcept {
    if (g.ordinal != 0u || g.type != 0u || g.object != 0u || g.child != 0u || g.model != 0u)
        return false;
    if (g.lod != 0.f || g.first != 0u || g.count != 0u || g.vertices != 0u)
        return false;
    for (float v : g.objectWorld) {
        if (v != 0.f)
            return false;
    }
    for (float v : g.world) {
        if (v != 0.f)
            return false;
    }
    for (float v : g.wvp) {
        if (v != 0.f)
            return false;
    }
    return !g.mesh && g.palette.empty() && !g.alpha && g.alphaRef == 0.f;
}

inline bool allowedInfluences(Family family, std::uint32_t influences) noexcept {
    switch (family) {
    case Family::Planes:
        return influences == 0u || influences == 1u;
    case Family::Diffuse:
        return influences == 0u;
    case Family::Collimator:
    case Family::Environment:
    case Family::Glass:
        return influences == 0u || influences == 1u;
    default:
        return false;
    }
}

// One model draw: the level_emissive::validate geometry rules (ST full range
// or PM window, validateDraw, influence rule, mandatory base image) plus the
// transparent words (normals, cube iff Environment, hemi/sun, unused level
// draw and extra image ids).
inline bool validateModelDraw(const Draw& d, const float viewProjection[16], bool inspect) noexcept {
    try {
        const level_shadow_model::Draw& g = d.model;
        if (g.ordinal != d.ordinal || g.lod != d.lod)
            return false;
        if (g.alpha || g.alphaRef != 0.f)
            return false;
        if (!g.mesh)
            return false;
        if (!allowedInfluences(d.family, g.mesh->influences))
            return false;
        if (g.type == 5u) {
            // ST draws cover the whole mesh: no partial window is legal.
            if (g.first != 0u ||
                static_cast<std::uint64_t>(g.count) != static_cast<std::uint64_t>(g.mesh->ib.size()) ||
                static_cast<std::uint64_t>(g.vertices) != static_cast<std::uint64_t>(g.mesh->vb.size()))
                return false;
        } else if (g.type != 4u) {
            return false;
        }
        if (!level_shadow_model::validateDraw(g, viewProjection, inspect))
            return false;
        if (!d.base || !level_model_surface::validateImage(*d.base, inspect))
            return false;
        if (!d.normals || !validateNormals(*d.normals, g.mesh->vb.size(), inspect))
            return false;
        if (d.family == Family::Environment) {
            if (!d.cube || !level_reflection::validate(*d.cube, inspect))
                return false;
        } else if (d.cube) {
            return false;
        }
        if (d.family == Family::Environment || d.family == Family::Diffuse) {
            if (!std::isfinite(d.hemi) || !std::isfinite(d.sun))
                return false;
        } else if (d.hemi != 0.f || d.sun != 0.f) {
            return false;
        }
        if (!level_wallmark::detail::sameDraw(d.level, level_wallmark::Draw{}))
            return false;
        return d.hemiImage == UINT32_MAX && d.lightImage == UINT32_MAX;
    } catch (...) {
        return false;
    }
}

// One lightmap draw: no model payload of any kind, and the stored wallmark
// draw rederived exactly from the catalogs with the dual-UV lightmap
// layout plus two valid extra image slots.
inline bool validateLightmapDraw(const Draw& d, const level_catalog::Catalog& cat,
                                 const level_texture::Catalog& textures) noexcept {
    try {
        if (d.normals || d.base || d.cube)
            return false;
        if (!isDefaultModel(d.model))
            return false;
        if (d.hemi != 0.f || d.sun != 0.f)
            return false;
        level_wallmark::Draw rederived{};
        if (!level_wallmark::select(cat, textures, d.ordinal, d.level.visual, d.level.image, d.distance2, d.lod,
                                    rederived))
            return false;
        if (!level_wallmark::detail::sameDraw(rederived, d.level))
            return false;
        // The lightmap layout is the wallmark stride-32 static geometry plus
        // a second Short2 UV: exactly six elements, uv0 at 24 and uv1 at 28.
        const level_catalog::VertexBufferMeta* vb = cat.getVertexBuffer(false, d.level.vb);
        if (!vb)
            return false;
        const level_geometry::VertexLayout& layout = vb->layout;
        if (layout.elementCount != 6u)
            return false;
        std::uint16_t found = 0;
        if (level_wallmark::detail::countSemantic(layout, level_geometry::Short2, level_geometry::TexCoord, 0,
                                                 found) != 1u ||
            found != level_wallmark::kUvOffsetA)
            return false;
        if (level_wallmark::detail::countSemantic(layout, level_geometry::Short2, level_geometry::TexCoord, 1,
                                                 found) != 1u ||
            found != level_wallmark::kUvOffsetB)
            return false;
        return d.hemiImage < textures.names.size() && d.lightImage < textures.names.size();
    } catch (...) {
        return false;
    }
}

} // namespace detail

inline bool validate(const Stream& s, const float* vp, const level_catalog::Catalog& cat,
                     const level_texture::Catalog& textures, bool inspect,
                     const float* hudProjection = nullptr) noexcept {
    try {
        if (!s.active)
            return s.generation == 0u && s.affects == 0.f && s.sorted.empty() && s.distort.empty();
        if (s.generation == 0u || !std::isfinite(s.affects))
            return false;
        if (vp == nullptr)
            return false;
        for (std::uint32_t i = 0; i < 16u; ++i) {
            if (!std::isfinite(vp[i]))
                return false;
        }
        if (s.sorted.size() > kMaxDraws || s.distort.size() > kMaxDraws)
            return false;
        float previousDistance2 = 0.f;
        bool inHud = false;
        for (std::size_t i = 0; i < s.sorted.size(); ++i) {
            const Draw& d = s.sorted[i];
            if (d.ordinal >= kMaxDraws)
                return false;
            if (i > 0u && d.ordinal <= s.sorted[i - 1u].ordinal)
                return false;
            const std::uint32_t family = static_cast<std::uint32_t>(d.family);
            if (family < static_cast<std::uint32_t>(Family::Planes) ||
                family > static_cast<std::uint32_t>(Family::Lightmap))
                return false;
            if (!std::isfinite(d.lod) || d.lod < 0.f || d.lod > 1.f)
                return false;
            if (!std::isfinite(d.distance2) || d.distance2 < 0.f)
                return false;
            const bool hud = (d.state & kHudState) != 0u;
            if (inHud && !hud)
                return false;
            // The HUD list is sorted on its own: the order restarts at its first entry.
            if (i > 0u && hud == inHud && d.distance2 > previousDistance2)
                return false;
            previousDistance2 = d.distance2;
            inHud = hud;
            if (hud && (hudProjection == nullptr || d.family == Family::Lightmap))
                return false;
            if (d.family == Family::Lightmap) {
                if (!detail::validateLightmapDraw(d, cat, textures))
                    return false;
            } else if (!detail::validateModelDraw(d, hud ? hudProjection : vp, inspect)) {
                return false;
            }
        }
        for (std::size_t i = 0; i < s.distort.size(); ++i) {
            const Draw& d = s.distort[i];
            if (d.ordinal >= kMaxDraws)
                return false;
            if (i > 0u && d.ordinal <= s.distort[i - 1u].ordinal)
                return false;
            if (d.family != Family::Glass || (d.state & kHudState) != 0u)
                return false;
            if (!std::isfinite(d.lod) || d.lod < 0.f || d.lod > 1.f)
                return false;
            if (d.distance2 != 0.f)
                return false;
            if (!detail::validateModelDraw(d, vp, inspect))
                return false;
        }
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace level_transparent
