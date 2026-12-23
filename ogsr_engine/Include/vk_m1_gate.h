#pragma once
// Holds the Vulkan N7 M1 draw set while the shared level_*.h headers carry the
// later DX12 variants (imported from d1c6ee9f0). The M1 shaders and hosts do
// not implement them yet, so they stay unclassified as before. Remove a name
// when the batch that draws it lands.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <string_view>

#include "level_gloss.h"
#include "level_model_surface.h"

namespace vk_m1 {

inline bool classifyGloss(std::string_view ps, level_gloss::Mode& out) {
    for (std::string_view later : {
             "deffer_base_aref_flat_d", "deffer_base_aref_bump_d-hq", "deffer_base_aref_steep-hq",
             "deffer_base_aref_steep_d-hq", "deffer_base_aref_steep_db-hq", "deffer_base_lmh_aref_flat",
             "deffer_base_lmh_aref_flat_d", "deffer_base_lmh_aref_bump", "deffer_base_lmh_aref_bump-hq",
             "deffer_base_lmh_aref_bump_d-hq", "deffer_base_lmh_aref_bump_db-hq",
             "deffer_base_lmh_aref_steep-hq", "deffer_base_lmh_aref_steep_d-hq",
             "deffer_base_lmh_aref_steep_db-hq", "deffer_base_lmh_steep_d-hq"}) {
        if (ps == later) return false;
    }
    return level_gloss::classify(ps, out);
}

inline bool classifyModel(std::string_view ps, bool hands, bool hs, bool ds, level_model_surface::Mode& out) {
    level_model_surface::Mode mode{};
    if (!level_model_surface::classify(ps, hands, hs, ds, mode) || mode > level_model_surface::Mode::HudPN)
        return false;
    out = mode;
    return true;
}

} // namespace vk_m1
