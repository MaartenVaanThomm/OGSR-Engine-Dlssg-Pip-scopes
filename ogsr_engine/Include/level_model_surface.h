#pragma once
// N7 M1 deferred-only animated surface bindings v1 (B). Portable,
// standalone standard C++20 header (standard library + level_model_assets.h
// only): classification of the exact deferred animated PS variant names,
// per-slot texture stage counts and fail-closed validation of one Binding
// against the full vertex replica. No D3D/DXGI/DirectXTex/engine types
// appear here; no wet profile and no PN tessellation are implemented in
// this slice. Hashes and geometry/image rules match level_model_assets.h.
// One Binding also carries the deferred alpha-test threshold alphaRef: the
// live ps_r_alphatest_threshold console global on Mode::Aref, exactly 0
// (the alpha test disabled) on every other mode.
// Author: Muse Spark (Meta, T3 Code)
// Alpha-cut binding by GLM 5.3 Flash (Z.ai, T3 Code)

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
};

// One animated surface binding for one accepted deferred draw. material is
// the L_material word, scale the real stage-0 m_detail_scale where the mode
// scales UVs (DetailClassic/DetailPN) and parallax the real ps_r2_df_parallax_h
// where the mode reads height (Classic/DetailClassic); both are exactly 0
// where the mode does not use them. positive/negative carry the six
// hemisphere weights (all finite and >= 0). geometry is the full original
// replica in load order; images holds the resolved surface images in slot
// order (stageCount() below), null where the mode needs no stage. Shared
// images across slots stay allowed. alphaRef is the deferred alpha-test
// threshold: on Mode::Aref the live ps_r_alphatest_threshold value the draw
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
};

// Per-view animated streams, appended as View::modelSurface: rigid body
// draws, skinned draws and first-person hands draws. Default empty and
// independent of all older validators.
struct Stream {
    std::vector<Binding> rigid;
    std::vector<Binding> skin;
    std::vector<Binding> hands;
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
        {"deffer_base_aref_flat", Mode::Aref, false, false},
        {"deffer_base_bump", Mode::Bump, false, false},
        {"deffer_base_bump-hq", Mode::Classic, false, false},
        {"deffer_base_bump_db-hq", Mode::DetailClassic, false, false},
        {"deffer_base_bump(TESS_PN,)", Mode::BumpPN, false, true},
        {"deffer_base_bump(TESS_PN,USE_TDETAIL,USE_TDETAIL_BUMP,)", Mode::DetailPN, false, true},
        {"deffer_base_hud_bump-hq", Mode::Hud, true, false},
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
// DetailClassic 6, DetailPN 5, Hud/HudPN 2 (actual t2 is rain and is
// intentionally omitted on dry HUD). Unknown modes use 0.
inline std::uint32_t stageCount(Mode mode) {
    switch (mode) {
    case Mode::Flat:
    case Mode::Aref:
        return 1;
    case Mode::Bump:
    case Mode::BumpPN:
    case Mode::Hud:
    case Mode::HudPN:
        return 2;
    case Mode::Classic:
        return 3;
    case Mode::DetailPN:
        return 5;
    case Mode::DetailClassic:
        return 6;
    default:
        return 0;
    }
}

// Fail-closed validation of one animated binding: a known mode whose hands
// pairing matches, material finite inside [0, 4/3], all six hemisphere
// weights finite and >= 0, scale finite and > 0 on DetailClassic/DetailPN
// (exactly 0 elsewhere), parallax finite inside [0, 0.5] on
// Classic/DetailClassic (exactly 0 elsewhere), alphaRef finite inside
// [0, 1] on Aref and exactly 0 on every other mode (the alpha test is
// disabled there), geometry present with the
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
    if (binding.mode == Mode::DetailClassic || binding.mode == Mode::DetailPN) {
        if (!std::isfinite(binding.scale) || binding.scale <= 0.f)
            return false;
    } else if (binding.scale != 0.f) {
        return false;
    }
    if (binding.mode == Mode::Classic || binding.mode == Mode::DetailClassic) {
        if (!std::isfinite(binding.parallax) || binding.parallax < 0.f || binding.parallax > 0.5f)
            return false;
    } else if (binding.parallax != 0.f) {
        return false;
    }
    if (binding.mode == Mode::Aref) {
        if (!std::isfinite(binding.alphaRef) || binding.alphaRef < 0.f || binding.alphaRef > 1.f)
            return false;
    } else if (binding.alphaRef != 0.f) {
        return false;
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
