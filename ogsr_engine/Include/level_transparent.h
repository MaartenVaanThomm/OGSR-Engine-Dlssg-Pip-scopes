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
// Collimator 1, Glass 0..1), a type 5 (ST) window that covers the whole mesh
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

// The numeric values are the transparent family words, so they must never
// change.
enum class Family : std::uint32_t { Planes = 1, Environment = 2, Diffuse = 3, Collimator = 4, Lightmap = 5, Glass = 6, Scope = 7, DistortColour = 8, DistortMask = 9, DistortMaskAlpha = 10,
    // M3 HUD sorted pairs (lead item 50). PdaScreen is reserved for the 3D PDA.
    Condition = 11, ExoHealth = 12, LfoDot = 13, ExoScreen = 14, PdaScreen = 15 };

// The families whose pixel stage needs only s_base and the stream words.
inline constexpr bool hudSight(Family family) noexcept
{
    return family >= Family::Condition && family <= Family::ExoScreen;
}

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
    // model_distort rim fade multiplier: 1.3 for model_distort4ghost.vs, 0 = one.
    float fadeScale = 0.f;
    float thermalHeat = 0.f, thermalTransparency = 0.f;
    bool inverseFade = false; // model_distort_inv_0, colour only
};

struct Stream {
    bool active = false;
    std::uint32_t generation = 0;
    float affects = 0;
    // R4 constants of the sight pairs: m_actor_params, m_affects, m_hud_params,
    // ssfx_hud_drops_1. Zero when not read.
    float actorParams[4]{};
    float affectParams[4]{};
    float hudParams[4]{};
    float hudDrops[4]{};
    // R4 m_affects for the PDA screen: x = glitch strength, z = screen alpha (the screen vision), w unused.
    float pdaAffects[4]{};
    std::vector<Draw> sorted{};
    std::vector<Draw> distort{};
    // M3 S9: R4 dynamic priority-1 non-particle meshes (mapMatrixPasses[1]),
    // DistortColour only. Ordinals are positions in the particle additive walk.
    std::vector<Draw> priority{};
    // M3 S8: R4 strict-sorted HUD geometry (mapHUDSorted), drawn after the
    // world sorted list with the HUD matrices and depth range [0, kHudMaxDepth].
    // Ordinals and distance2 are ordered within this list on its own.
    std::vector<Draw> hud{};
    float hudViewProjection[16]{};
    float hudView[16]{};
};

inline constexpr float kHudMaxDepth = 0.02f;

// Issue order inside one view (M3, Claude Sonnet 5.6). Priority-1 slices (S9)
// and the sorted phase interleave with particle sprites; only glass (the
// distortion mask) has to wait for the final sorted flush.
// Pairs M3 added to classify(); hybrid keeps refusing them (lead 44A).
inline constexpr bool addedInM3(Family family, std::uint32_t influences) noexcept
{
    return family == Family::DistortColour || family == Family::DistortMask ||
        family == Family::DistortMaskAlpha || (family == Family::Glass && influences >= 2u) ||
        hudSight(family) || family == Family::PdaScreen || (family == Family::Planes && influences >= 2u) ||
        (family == Family::Collimator && influences != 1u) ||
        (family == Family::Environment && influences >= 2u) || (family == Family::Diffuse && influences >= 1u) ||
        (family == Family::DistortColour && influences >= 2u);
}

inline constexpr bool phaseMayIssue(bool glass, bool sortedFlushed) noexcept { return !glass || sortedFlushed; }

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
        {"model_def_lplanes_2", "base_lplanes", 2, Family::Planes},
        {"model_def_lplanes_3", "base_lplanes", 3, Family::Planes},
        // Remaining skinning suffixes of the families above (same pass, more bones).
        {"model_def_lplanes_4", "base_lplanes", 4, Family::Planes},
        {"model_env_lq_2", "model_env_lq", 2, Family::Environment},
        {"model_env_lq_3", "model_env_lq", 3, Family::Environment},
        {"model_env_lq_4", "model_env_lq", 4, Family::Environment},
        {"model_def_lq_1", "model_def_lq", 1, Family::Diffuse},
        {"model_def_lq_2", "model_def_lq", 2, Family::Diffuse},
        {"model_def_lq_3", "model_def_lq", 3, Family::Diffuse},
        {"model_def_lq_4", "model_def_lq", 4, Family::Diffuse},
        {"model_def_lplanes_3", "models_collimsight", 3, Family::Collimator},
        {"model_def_lplanes_4", "models_collimsight", 4, Family::Collimator},
        {"model_def_lplanes_1", "models_condition", 1, Family::Condition},
        {"model_def_lplanes_2", "models_condition", 2, Family::Condition},
        {"model_def_lplanes_3", "models_condition", 3, Family::Condition},
        {"model_def_lplanes_4", "models_condition", 4, Family::Condition},
        {"model_def_lplanes_1", "models_exohealth", 1, Family::ExoHealth},
        {"model_def_lplanes_2", "models_exohealth", 2, Family::ExoHealth},
        {"model_def_lplanes_3", "models_exohealth", 3, Family::ExoHealth},
        {"model_def_lplanes_4", "models_exohealth", 4, Family::ExoHealth},
        {"model_def_lplanes_1", "models_lfo_light_dot_weapons", 1, Family::LfoDot},
        {"model_def_lplanes_2", "models_lfo_light_dot_weapons", 2, Family::LfoDot},
        {"model_def_lplanes_3", "models_lfo_light_dot_weapons", 3, Family::LfoDot},
        {"model_def_lplanes_4", "models_lfo_light_dot_weapons", 4, Family::LfoDot},
        {"model_def_lplanes_0", "models_exoscreen", 0, Family::ExoScreen},
        {"model_def_lplanes_2", "models_exoscreen", 2, Family::ExoScreen},
        {"model_def_lplanes_3", "models_exoscreen", 3, Family::ExoScreen},
        {"model_def_lplanes_4", "models_exoscreen", 4, Family::ExoScreen},
        {"model_distort_3", "particle_hard", 3, Family::DistortColour},
        {"model_distort_4", "particle_hard", 4, Family::DistortColour},
        {"model_distort4ghost_2", "particle_hard", 2, Family::DistortColour},
        {"model_distort4ghost_4", "particle_hard", 4, Family::DistortColour},
        {"model_env_lq_0", "model_env_lq", 0, Family::Environment},
        {"model_env_lq_1", "model_env_lq", 1, Family::Environment},
        {"model_def_lq_0", "model_def_lq", 0, Family::Diffuse},
        {"model_def_lplanes_0", "models_collimsight", 0, Family::Collimator},
        {"model_def_lplanes_1", "models_collimsight", 1, Family::Collimator},
        {"model_def_lplanes_2", "models_collimsight", 2, Family::Collimator},
        {"model_def_lplanes_0", "models_condition", 0, Family::Condition},
        {"model_def_lplanes_0", "models_exohealth", 0, Family::ExoHealth},
        {"model_def_lplanes_0", "models_lfo_light_dot_weapons", 0, Family::LfoDot},
        {"model_def_lplanes_1", "models_exoscreen", 1, Family::ExoScreen},
        // Closed 3D PDA screen: only its rain drops draw (the bridge refuses a lit one).
        {"models_pda_screen_0", "models_pda_screen", 0, Family::PdaScreen},
        // The 3D PDA held open is skinned.
        {"models_pda_screen_1", "models_pda_screen", 1, Family::PdaScreen},
        {"models_pda_screen_2", "models_pda_screen", 2, Family::PdaScreen},
        {"lmapE", "lmapE", 0, Family::Lightmap},
        {"model_distort4glass_0", "particle_distort", 0, Family::Glass},
        {"model_distort4glass_1", "particle_distort", 1, Family::Glass},
        {"model_distort4glass_2", "particle_distort", 2, Family::Glass},
        {"model_distort4glass_3", "particle_distort", 3, Family::Glass},
        {"model_distort4glass_4", "particle_distort", 4, Family::Glass},
        {"3dss_reticle_0", "3dss_reticle", 0, Family::Scope},
        {"model_distort_0", "particle_hard", 0, Family::DistortColour},
        {"model_distort_inv_0", "particle_hard", 0, Family::DistortColour},
        {"model_distort_1", "particle_hard", 1, Family::DistortColour},
        {"model_distort_2", "particle_hard", 2, Family::DistortColour},
        {"model_distort4ghost_1", "particle_hard", 1, Family::DistortColour},
        {"model_distort4ghost_3", "particle_hard", 3, Family::DistortColour},
        {"model_distort_0", "particle_distort", 0, Family::DistortMask},
        {"model_distort_1", "particle_distort", 1, Family::DistortMask},
        {"model_distort_2", "particle_distort", 2, Family::DistortMask},
        {"model_distort_3", "particle_distort", 3, Family::DistortMask},
        {"model_distort_4", "particle_distort", 4, Family::DistortMask},
        {"model_distort4ghost_0", "particle_distort", 0, Family::DistortMask},
        {"model_distort4ghost_1", "particle_distort", 1, Family::DistortMask},
        {"model_distort4ghost_2", "particle_distort", 2, Family::DistortMask},
        {"model_distort4ghost_3", "particle_distort", 3, Family::DistortMask},
        {"model_distort4ghost_4", "particle_distort", 4, Family::DistortMask},
    };
    for (const auto& entry : kPairs) {
        if (vs == entry.vs && ps == entry.ps && influences == entry.influences) {
            out = entry.family;
            return true;
        }
    }
    return false;
}

// 3dss.s element_4 carries distort(true), so R4 lists every 3DSS lens (skinned
// EOTech, PSO, SUSAT) in mapDistort with the reticle pass. Native does not draw
// the reticle into the distortion target, as for the rigid Scope pair.
inline bool isScopeReticleDistort(std::string_view vs, std::string_view ps, std::uint32_t influences) noexcept
{
    if (influences > 4u || vs.size() != 14u || vs.substr(0u, 13u) != "3dss_reticle_" ||
        vs[13] != static_cast<char>('0' + influences))
        return false;
    return ps == "3dss_reticle" || ps == "3dss_reticle_pso" || ps == "3dss_reticle_susat";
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
    case Family::Diffuse:
    case Family::Environment:
    case Family::Planes:
    case Family::Collimator:
    case Family::DistortColour:
    case Family::Condition:
    case Family::ExoHealth:
    case Family::LfoDot:
    case Family::ExoScreen:
        return influences <= 4u;
    case Family::Glass:
    case Family::DistortMask:
    case Family::DistortMaskAlpha:
        return influences <= 4u;
    case Family::PdaScreen:
        return influences <= 2u;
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
        if (d.inverseFade && (d.family != Family::DistortColour || g.mesh->influences != 0u || d.fadeScale != 0.f))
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
                     const level_texture::Catalog& textures, bool inspect) noexcept {
    try {
        if (!s.active)
            return s.generation == 0u && s.affects == 0.f && s.sorted.empty() && s.distort.empty() && s.hud.empty() && s.priority.empty();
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
        for (std::size_t i = 0; i < s.sorted.size(); ++i) {
            const Draw& d = s.sorted[i];
            if (d.ordinal >= kMaxDraws)
                return false;
            if (i > 0u && d.ordinal <= s.sorted[i - 1u].ordinal)
                return false;
            const std::uint32_t family = static_cast<std::uint32_t>(d.family);
            if (d.family != Family::DistortColour && d.family != Family::PdaScreen && !hudSight(d.family) && (family < static_cast<std::uint32_t>(Family::Planes) ||
                family > static_cast<std::uint32_t>(Family::Lightmap)))
                return false;
            if (!std::isfinite(d.lod) || d.lod < 0.f || d.lod > 1.f)
                return false;
            if (!std::isfinite(d.distance2) || d.distance2 < 0.f)
                return false;
            if (i > 0u && d.distance2 > previousDistance2)
                return false;
            previousDistance2 = d.distance2;
            if (d.family == Family::Lightmap) {
                if (!detail::validateLightmapDraw(d, cat, textures))
                    return false;
            } else if (!detail::validateModelDraw(d, vp, inspect)) {
                return false;
            }
        }
        if (s.priority.size() > kMaxDraws)
            return false;
        for (std::size_t i = 0; i < s.priority.size(); ++i) {
            const Draw& d = s.priority[i];
            if (d.ordinal >= 65536u || (i > 0u && d.ordinal <= s.priority[i - 1u].ordinal))
                return false;
            if (d.family != Family::DistortColour || d.distance2 != 0.f)
                return false;
            if (!std::isfinite(d.lod) || d.lod < 0.f || d.lod > 1.f)
                return false;
            if (!detail::validateModelDraw(d, vp, inspect))
                return false;
        }
        if (s.hud.size() > kMaxDraws)
            return false;
        if (!s.hud.empty()) {
            for (std::uint32_t i = 0; i < 16u; ++i) {
                if (!std::isfinite(s.hudViewProjection[i]) || !std::isfinite(s.hudView[i]))
                    return false;
            }
        }
        for (std::size_t i = 0; i < s.hud.size(); ++i) {
            const Draw& d = s.hud[i];
            if (d.ordinal >= kMaxDraws)
                return false;
            if (i > 0u && (d.ordinal <= s.hud[i - 1u].ordinal || d.distance2 > s.hud[i - 1u].distance2))
                return false;
            const std::uint32_t hudFamily = static_cast<std::uint32_t>(d.family);
            if (d.family != Family::DistortColour && d.family != Family::PdaScreen && !hudSight(d.family) && (hudFamily < static_cast<std::uint32_t>(Family::Planes) ||
                hudFamily > static_cast<std::uint32_t>(Family::Collimator)))
                return false;
            if (!std::isfinite(d.lod) || d.lod < 0.f || d.lod > 1.f)
                return false;
            if (!std::isfinite(d.distance2) || d.distance2 < 0.f)
                return false;
            if (!detail::validateModelDraw(d, s.hudViewProjection, inspect))
                return false;
        }
        for (std::size_t i = 0; i < s.distort.size(); ++i) {
            const Draw& d = s.distort[i];
            if (d.ordinal >= kMaxDraws)
                return false;
            if (i > 0u && d.ordinal <= s.distort[i - 1u].ordinal)
                return false;
            if (d.family != Family::Glass && d.family != Family::DistortMask && d.family != Family::DistortMaskAlpha)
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

// Every draw list validate() reads. The interactive fallback must be given all
// of them: a bad draw in a list left out fails the retry and ends native drawing.
template <typename Call>
inline decltype(auto) withDrawLists(Stream& s, Call&& call) {
    return call(s.sorted, s.distort, s.priority, s.hud);
}

} // namespace level_transparent
