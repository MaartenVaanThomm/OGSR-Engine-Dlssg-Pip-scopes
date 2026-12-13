#pragma once
// N6 M3 portable first-person hands validation (B). Self-contained (C++
// standard library + level_view.h only): no D3D/DXGI/Vulkan/engine types
// appear here. level_view.h carries the two frozen appended View fields -
// level_skin::Stream hands{} and float handsProjection[16]{} - and this
// header validates them; consumers include it separately. Additive
// -level_hands exact opt-in on a valid -level_skin path: no change to any
// earlier mode, the SDR reference, gameplay or the existing static, rigid
// and skin formats or their bytes.
//
// validate(const level_view::View&) is the frozen seam and fails closed. An
// inactive hands stream is valid exactly when its generation is zero and it
// carries no draws, so every unarmed run and every earlier mode keeps its
// exact previous behavior; nothing else is inspected on that path - not the
// projection, not the skin stream. PiP is always inactive: an active stream
// on a PiP view fails.
//
// The active path requires, in this order:
//  - not pip, skin.active, and hands.generation equal to skin.generation
//    and nonzero (the hand stream shares the skin level generation),
//  - the handsProjection conditions of the offline pair validator, exactly
//    and on the active path only, even when the hands carry zero draws:
//    all 16 floats finite; indices [12] [13] [15] numerically zero (either
//    zero sign is accepted, -0.0f == 0.0f, matching the validator's
//    numeric-zero rule while all cross-run row comparisons stay bitwise);
//    index [14] strictly negative with abs in [0.00499, 0.00501] inclusive,
//    compared as the float32 value like the offline validator; the
//    perspective axis (m[3], m[7], m[11]) nonzero with unit length within
//    0.0001; and the projection not bitwise equal to the world
//    viewProjection (the HUD transform is never the world VP),
//  - the reused level_skin::validate of the hands stream: immutable mesh
//    hash and payload rules, selected windows, palettes of 1..128 bones,
//    finite affine matrices, no duplicate (object,lifetime,model,child)
//    tuple and the frozen 4096 draw limit. The .hands rows and the row
//    digests reuse level_skin::receipt/digest/keyDigest unchanged,
//  - object is an arm slot of the hands namespace, 1 (m_model) or 2
//    (m_model_2), nothing else. Both slots may appear in one view and may
//    share geometry across instances; every draw stays valid on its own,
//  - the loaded-pair lifetime of the nonempty draws: every draw of one slot
//    carries the same nonzero lifetime, and when both slots carry draws
//    both carry the same pair lifetime (one levelHandBind of the
//    m_model/m_model_2 pair at one player_hud::load). A new mesh, slot,
//    lifetime, child or palette size, or a non-adjacent frame, resets the
//    previous world and palette bitwise through the reused level_skin::
//    History key; hands keep their own History instance, resolved on main
//    only and never mixed with the skin world history, counters or observer.
//
// Zero draws on an active stream are valid (preplay or hidden frames) and
// still take the whole active path including the projection checks. Nothing
// here allocates history on the default path, and no runtime pointers or
// renderer types appear in any packet or portable structure.
// Author: MiMo-V2.6-Pro (Xiaomi, T3 Code)

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

#include "level_view.h"

namespace level_hands {

namespace detail {

// The offline validator's projection conditions exactly, active path only.
// The three zero words accept either sign of numeric zero; the depth word
// and the axis length compare numerically; the world-VP rejection is
// bitwise, like the cross-run row comparisons.
inline bool validProjection(const float p[16], const float worldVP[16], std::string& error) {
    for (uint32_t i = 0; i < 16u; ++i) {
        if (!std::isfinite(p[i])) {
            error = "hands_projection_non_finite";
            return false;
        }
    }
    if (p[12] != 0.0f || p[13] != 0.0f || p[15] != 0.0f) {
        error = "hands_projection_zero_words";
        return false;
    }
    if (!(p[14] < 0.0f)) {
        error = "hands_projection_depth_sign";
        return false;
    }
    const double depth = -static_cast<double>(p[14]);
    if (!(depth >= 0.00499 && depth <= 0.00501)) {
        error = "hands_projection_depth_range";
        return false;
    }
    const double ax = static_cast<double>(p[3]);
    const double ay = static_cast<double>(p[7]);
    const double az = static_cast<double>(p[11]);
    const double len = std::sqrt(ax * ax + ay * ay + az * az);
    if (!(len > 0.0)) {
        error = "hands_projection_axis_zero";
        return false;
    }
    if (!(std::fabs(len - 1.0) <= 0.0001)) {
        error = "hands_projection_axis_length";
        return false;
    }
    if (std::memcmp(p, worldVP, 16 * sizeof(float)) == 0) {
        error = "hands_projection_is_world_vp";
        return false;
    }
    return true;
}

} // namespace detail

inline bool validate(const level_view::View& view, std::string& error) {
    const level_skin::Stream& s = view.hands;
    if (!s.active) {
        if (s.generation != 0u) {
            error = "hands_inactive_generation";
            return false;
        }
        if (!s.draws.empty()) {
            error = "hands_inactive_draws";
            return false;
        }
        return true;
    }
    if (view.pip) {
        error = "hands_active_on_pip";
        return false;
    }
    if (!view.skin.active) {
        error = "hands_without_active_skin";
        return false;
    }
    if (s.generation == 0u) {
        error = "hands_zero_generation";
        return false;
    }
    if (s.generation != view.skin.generation) {
        error = "hands_generation_mismatch";
        return false;
    }
    if (!detail::validProjection(view.handsProjection, view.viewProjection, error))
        return false;
    // Reused M2 stream rules: immutable geometry, windows, palettes, matrices,
    // duplicate keys and the frozen draw limit, unchanged.
    if (!level_skin::validate(s)) {
        error = "hands_stream_invalid";
        return false;
    }
    // Arm slot namespace and the loaded-pair lifetime. lifetime > 0 is already
    // guaranteed by the level_skin rules above, so 0 marks an unbound slot.
    uint32_t slotLifetime[3] = {0u, 0u, 0u};
    for (const level_skin::Draw& d : s.draws) {
        if (d.object != 1u && d.object != 2u) {
            error = "hands_slot_invalid";
            return false;
        }
        uint32_t& bound = slotLifetime[d.object];
        if (bound == 0u)
            bound = d.lifetime;
        else if (bound != d.lifetime) {
            error = "hands_slot_lifetime_mismatch";
            return false;
        }
    }
    if (slotLifetime[1] != 0u && slotLifetime[2] != 0u && slotLifetime[1] != slotLifetime[2]) {
        error = "hands_pair_lifetime_mismatch";
        return false;
    }
    return true;
}

inline bool validate(const level_view::View& view) {
    std::string error;
    return validate(view, error);
}

} // namespace level_hands
