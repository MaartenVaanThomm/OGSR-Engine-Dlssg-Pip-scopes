#pragma once
#include <array>
// N7 M1 deferred-only animated surface bindings v1 (B). Portable,
// standalone standard C++20 header (standard library + level_model_assets.h
// only): classification of the exact deferred animated PS variant names,
// per-slot texture stage counts and fail-closed validation of one Binding
// against the full vertex replica. No D3D/DXGI/DirectXTex/engine types
// appear here; no wet profile is implemented in this slice. Hashes and
// geometry/image rules match level_model_assets.h.
// One Binding also carries the deferred alpha-test threshold alphaRef: the
// live ps_r_alphatest_threshold console global on Aref and ArefFoliage, exactly 0
// (the alpha test disabled) on every other mode.
// One Binding also carries the deferred PN tessellation words, exclusively
// on the three PN modes (BumpPN/DetailPN/HudPN): tessLod is the actual
// calcLOD word of the accepted draw (calcLOD(item.ssa) world,
// calcLOD(item.first) hands) and tessProjection is the row-major copy of
// the live projection the draw renders with (Device.mProject world,
// Device.mProject_hud hands, never a combined VP), both captured during
// harvest; validateBinding enforces the same finite perspective contract
// as level_lighting.h. Exactly 0 and all-zero on every other mode. The
// hardware tessellation factor is tessFactor(tessLod), the R_Backend_LOD
// formula the live R4 hull/domain pass already selects.
// Author: Muse Spark (Meta, T3 Code)
// Interactive foliage and draw isolation by GPT-6.3 Astra (Codex).
// Alpha-cut binding by GLM 5.3 Flash (Z.ai, T3 Code)
// PN tessellation words by GLM 5.3 Flash (Z.ai, T3 Code)

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

#include "level_model_assets.h"

namespace level_model_surface {

// Deferred animated surface modes. The numeric values are the LEVELGBMODEL
// mode words, so they must never change.
enum class Mode : std::uint32_t {
    Flat = 1,
    Aref = 2,
    Bump = 3,
    Classic = 4,
    DetailClassic = 5,
    BumpPN = 6,
    DetailPN = 7,
    Hud = 8,
    HudPN = 9,
    FlatDetail = 10, // OGSR world, base and detail colour
    ArefFoliage = 11, // OGSR world, alpha-tested base and foliage bump
    ColorClassic = 12, // OGSR parallax + colour detail (GPT-6.3 Astra, Codex)
    HudFlat = 13, // deffer_base_hud_flat: base colour, mesh normal, dry gloss 0
    HudAref = 14, // deffer_base_hud_aref_bump-hq: Hud plus the alpha test
    // models_compscreen (Gauss rifle screens): Flat with albedo + 0.1 and the
    // emission noise. scale carries timers.z, parallax affects^2 * 30.
    ScreenFlat = 15,
    HudParticleHard = 16,
    HudParticleAlpha = 17,
    WorldLensDepth = 18, // 3dss.s element_0 on a dropped scope
};

// World lenses are rigid. The HUD base/Z-write pair has its own projection
// and stencil lifecycle and never enters this gate.
constexpr bool worldLensDepth(std::string_view vs, std::string_view gs, std::string_view ps,
    bool tessellated) noexcept {
    return !tessellated && vs == "3dss_base_0" && gs == "3dss_base" && ps == "3dss_base";
}

constexpr bool hudParticle(Mode mode) noexcept {
    return mode == Mode::HudParticleHard || mode == Mode::HudParticleAlpha;
}

// One animated surface binding for one accepted deferred draw. material is
// the L_material word, scale the real stage-0 m_detail_scale where the mode
// scales UVs (ColorClassic/DetailClassic/DetailPN) and parallax the real ps_r2_df_parallax_h
// where the mode reads height (Classic/ColorClassic/DetailClassic); both are exactly 0
// where the mode does not use them. positive/negative carry the six
// hemisphere weights (all finite and >= 0). geometry is the full original
// replica in load order; images holds the resolved surface images in slot
// order (stageCount() below), null where the mode needs no stage. Shared
// images across slots stay allowed. alphaRef is the deferred alpha-test
// threshold: on Aref and ArefFoliage the live ps_r_alphatest_threshold value the draw
// was harvested with (finite inside [0, 1]); every other mode requires
// exactly 0, the alpha test disabled. Never derived from a texture and
// never a hardcoded profile value.
struct Binding {
    Mode mode{};
    float material = 0.f;
    float scale = 0.f;
    float parallax = 0.f;
    float positive[3]{};
    float negative[3]{};
    std::shared_ptr<const Geometry> geometry;
    std::shared_ptr<const Image> images[6]{};
    float alphaRef = 0.f;
    float foliageGloss = 0.f;
    float wetness = 0.f;
    // PN tessellation words, exactly the values above and exactly 0 / all
    // zero on every non-PN mode: tessLod is finite inside [0.09, 1] (the
    // calcLOD range) on BumpPN/DetailPN/HudPN, tessProjection is their
    // row-major perspective projection validated like level_lighting.h.
    float tessLod = 0.f;
    float tessProjection[16]{};
    // Number of hand leaves already accepted in the same mapHUD walk.
    std::uint32_t handsBefore = 0;
    float hudFogPlane[4]{};
    float hotness = 0.f, transparency = 0.f;
    bool hideMarked = false;
    float lensHoleScale = 0.f; // zero disables both expansion and circle clipping

    // R4 apply_lmaterial runs after apply_object. Cold s_base clears both
    // L_hotness components even when the owner is the living actor.
    void setParticleHeat(bool hotBase, float ownerHeat, float ownerTransparency) noexcept {
        hotness = hotBase ? ownerHeat : 0.f;
        transparency = hotBase ? ownerTransparency : 0.f;
    }
};

// Starts and counts use the deferred ID order (8, C, E, F).
struct HeatTable
{
    std::array<std::uint32_t, 8> ranges{};
    std::vector<std::array<float, 2>> values;

    void append(unsigned lane, const std::vector<Binding>& bindings)
    {
        ranges[lane] = static_cast<std::uint32_t>(values.size());
        ranges[lane + 4] = static_cast<std::uint32_t>(bindings.size());
        for (const auto& b : bindings)
            values.push_back(b.hotness > 0.f ? std::array<float, 2>{b.hotness, b.transparency} :
                std::array<float, 2>{});
    }
};

// Per-view animated streams, appended as View::modelSurface: rigid body
// draws, skinned draws and first-person hands draws. Default empty and
// independent of all older validators.
struct Stream {
    std::vector<Binding> rigid;
    std::vector<Binding> skin;
    std::vector<Binding> hands;
    float worldLensVP[16]{}; // unjittered, as in 3dss_base.vs
};

// The mode of one deferred animated PS variant name with the exact shader
// flags the variant was compiled with: hands marks the first-person hands
// pairing, hs/ds the compiled hull/domain tessellation stages. The exact
// supported set is matched as the entire name including suffix,
// case sensitively, with no prefix fallback and no family inference:
// deffer_base_flat is Flat, deffer_base_aref_flat is Aref,
// deffer_base_bump is Bump, deffer_base_bump-hq is Classic,
// deffer_base_bump_db-hq is DetailClassic, deffer_base_bump(TESS_PN,) is
// BumpPN, deffer_base_bump(TESS_PN,USE_TDETAIL,USE_TDETAIL_BUMP,) is
// DetailPN, deffer_base_hud_bump-hq is Hud and
// deffer_base_hud_bump(TESS_PN,) is HudPN. Only Hud/HudPN require
// hands=true (every other mode requires false) and only the PN modes
// require both hs and ds (every other mode requires both false).
// Every other name or flag combination is unknown: false, out untouched.
inline bool classify(std::string_view ps, bool hands, bool hs, bool ds, Mode& out) {
    static constexpr struct {
        const char* ps;
        Mode mode;
        bool hands;
        bool tess;
    } kModes[] = {
        {"deffer_base_flat", Mode::Flat, false, false},
        {"models_detector_3_base", Mode::Flat, false, false},
        {"models_compscreen", Mode::ScreenFlat, false, false},
        {"deffer_base_flat_d", Mode::FlatDetail, false, false},
        {"deffer_base_aref_bump-hq", Mode::ArefFoliage, false, false},
        {"deffer_base_aref_flat", Mode::Aref, false, false},
        {"deffer_base_bump", Mode::Bump, false, false},
        {"deffer_base_bump-hq", Mode::Classic, false, false},
        {"deffer_base_bump_d-hq", Mode::ColorClassic, false, false},
        {"deffer_base_bump_db-hq", Mode::DetailClassic, false, false},
        {"deffer_base_bump(TESS_PN,)", Mode::BumpPN, false, true},
        {"deffer_base_bump(TESS_PN,USE_TDETAIL,USE_TDETAIL_BUMP,)", Mode::DetailPN, false, true},
        {"deffer_base_hud_bump-hq", Mode::Hud, true, false},
        // First-person equipment only (hands=false: the equipment harvest).
        // R4 deffer_base_hud_aref_flat.ps is the Aref body (def_gloss).
        {"deffer_base_hud_flat", Mode::HudFlat, false, false},
        {"deffer_base_hud_aref_flat", Mode::Aref, false, false},
        {"deffer_base_hud_aref_bump-hq", Mode::HudAref, false, false},
        {"deffer_base_hud_bump(TESS_PN,)", Mode::HudPN, true, true},
    };
    for (const auto& entry : kModes) {
        if (ps == entry.ps && hands == entry.hands && hs == entry.tess && ds == entry.tess) {
            out = entry.mode;
            return true;
        }
    }
    return false;
}

// The number of used contiguous PS texture slots (actual indices, no
// remap) one mode samples: Flat/Aref 1, Bump/BumpPN 2, Classic 3,
// ColorClassic 4, DetailClassic 6, DetailPN 5, Hud/HudPN 2 (actual t2 is rain and is
// intentionally omitted on dry HUD). Unknown modes use 0.
inline std::uint32_t stageCount(Mode mode) {
    switch (mode) {
    case Mode::Flat:
    case Mode::Aref:
    case Mode::HudFlat:
    case Mode::ScreenFlat:
    case Mode::HudParticleHard:
    case Mode::HudParticleAlpha:
    case Mode::WorldLensDepth:
        return 1;
    case Mode::ArefFoliage:
    case Mode::FlatDetail:
    case Mode::Bump:
    case Mode::BumpPN:
    case Mode::Hud:
    case Mode::HudPN:
    case Mode::HudAref:
        return 2;
    case Mode::Classic:
        return 3;
    case Mode::ColorClassic:
        return 4;
    case Mode::DetailPN:
        return 5;
    case Mode::DetailClassic:
        return 6;
    default:
        return 0;
    }
}

// The three PN modes are the only ones whose PS variants were compiled with
// the hull/domain stages the live R4 tessellation pass selects; only these
// carry the tessellation words. Every other mode is not PN.
inline bool isPN(Mode mode) {
    return mode == Mode::BumpPN || mode == Mode::DetailPN || mode == Mode::HudPN;
}

// The hardware tessellation factor of one lod word: ceil(lod^5 * 8) clamped
// into [1, 7], exactly the R_lod::set_lod formula in R_Backend_LOD.cpp that
// the live R4 hull/domain pass already consumes. Nonfinite words pass
// through unchanged (clampr semantics); validateBinding rejects them before
// this is ever consulted.
inline float tessFactor(float lod) {
    const float factor = std::ceil(lod * lod * lod * lod * lod * 8.f);
    if (factor < 1.f)
        return 1.f;
    if (factor > 7.f)
        return 7.f;
    return factor;
}

// Fail-closed validation of one animated binding: a known mode whose hands
// pairing matches, material finite inside [0, 4/3], all six hemisphere
// weights finite and >= 0, scale finite and > 0 on ColorClassic/DetailClassic/DetailPN
// (exactly 0 elsewhere), parallax finite inside [0, 0.5] on
// Classic/ColorClassic/DetailClassic (exactly 0 elsewhere), alphaRef finite inside
// [0, 1] on Aref and ArefFoliage and exactly 0 on every other mode (the alpha test is
// disabled there), PN modes requiring a finite tessLod inside [0.09, 1] and
// a finite perspective tessProjection per level_lighting.h while every
// other mode requires both exactly zero, geometry present with the
// full replicaRows vertex count in [1, maxVertices] and a nonzero hash, and
// exactly the first stageCount() image slots holding present images that
// each pass validateImage(*ptr, rehash) with the rest null (sharing
// allowed). validateGeometry(*geometry, true) runs only for rehash=true:
// the finite-vertex check already ran at production and first upload, so a
// per-draw call with false stays O(1). No hidden allocation, no I/O.
inline bool validateBinding(const Binding& binding, bool hands, std::size_t replicaRows, bool rehash) {
    const std::uint32_t stages = stageCount(binding.mode);
    if (stages == 0)
        return false;
    if (!std::isfinite(binding.lensHoleScale) || binding.lensHoleScale < 0.f ||
        ((binding.hideMarked || binding.lensHoleScale != 0.f) && binding.mode != Mode::WorldLensDepth))
        return false;
    const bool wantsHands = binding.mode == Mode::Hud || binding.mode == Mode::HudPN;
    if (hands != wantsHands)
        return false;
    if (!std::isfinite(binding.material) || binding.material < 0.f || binding.material > 4.f / 3.f)
        return false;
    for (float v : binding.positive) {
        if (!std::isfinite(v) || v < 0.f)
            return false;
    }
    for (float v : binding.negative) {
        if (!std::isfinite(v) || v < 0.f)
            return false;
    }
    if (binding.mode == Mode::DetailClassic || binding.mode == Mode::ColorClassic || binding.mode == Mode::DetailPN || binding.mode == Mode::FlatDetail) {
        if (!std::isfinite(binding.scale) || binding.scale <= 0.f)
            return false;
    } else if (binding.mode == Mode::ScreenFlat) {
        if (!std::isfinite(binding.scale) || binding.scale < 0.f ||
            !std::isfinite(binding.parallax) || binding.parallax < 0.f)
            return false;
    } else if (binding.scale != 0.f) {
        return false;
    }
    if (binding.mode == Mode::Classic || binding.mode == Mode::DetailClassic || binding.mode == Mode::ColorClassic) {
        if (!std::isfinite(binding.parallax) || binding.parallax < 0.f || binding.parallax > 0.5f)
            return false;
    } else if (binding.mode != Mode::ScreenFlat && binding.parallax != 0.f) {
        return false;
    }
    const bool foliage = binding.mode == Mode::ArefFoliage;
    if (foliage) {
        if (binding.material != 0.15f || !std::isfinite(binding.foliageGloss) ||
            binding.foliageGloss < 0.f || binding.foliageGloss > 1.f ||
            !std::isfinite(binding.wetness) || binding.wetness < 0.f || binding.wetness > 1.f)
            return false;
    } else if (binding.foliageGloss != 0.f || binding.wetness != 0.f) {
        return false;
    }
    if (binding.mode == Mode::Aref || binding.mode == Mode::HudAref || foliage) {
        if (!std::isfinite(binding.alphaRef) || binding.alphaRef < 0.f || binding.alphaRef > 1.f)
            return false;
    } else if (binding.alphaRef != 0.f) {
        return false;
    }
    if (isPN(binding.mode)) {
        // calcLOD returns sqrt of a value clamped into [0.01, 1], so a real
        // harvest word sits inside [0.09, 1]; anything else fails closed.
        if (!std::isfinite(binding.tessLod) || binding.tessLod < 0.09f || binding.tessLod > 1.f)
            return false;
        for (float v : binding.tessProjection) {
            if (!std::isfinite(v))
                return false;
        }
        // The same row-vector perspective contract level_lighting.h checks:
        // positive x/y scales, [11] approximately 1 (tolerance 1e-4, its
        // kUnitTolerance), [14] strictly negative and an exact zero [15].
        if (!(binding.tessProjection[0] > 0.f) || !(binding.tessProjection[5] > 0.f))
            return false;
        if (!(std::fabs(static_cast<double>(binding.tessProjection[11]) - 1.0) <= 1e-4))
            return false;
        if (!(binding.tessProjection[14] < 0.f))
            return false;
        if (!(binding.tessProjection[15] == 0.f))
            return false;
    } else if (binding.tessLod != 0.f) {
        return false;
    } else {
        for (float v : binding.tessProjection) {
            if (v != 0.f)
                return false;
        }
    }
    if (!binding.geometry)
        return false;
    if (replicaRows < 1u || replicaRows > maxVertices)
        return false;
    if (binding.geometry->vertices.size() != replicaRows)
        return false;
    if (binding.geometry->hash == 0u)
        return false;
    for (std::uint32_t i = 0; i < 6u; ++i) {
        if (i < stages) {
            if (!binding.images[i] || !validateImage(*binding.images[i], rehash))
                return false;
        } else if (binding.images[i] != nullptr) {
            return false;
        }
    }
    if (rehash && !validateGeometry(*binding.geometry, true))
        return false;
    return true;
}

} // namespace level_model_surface
