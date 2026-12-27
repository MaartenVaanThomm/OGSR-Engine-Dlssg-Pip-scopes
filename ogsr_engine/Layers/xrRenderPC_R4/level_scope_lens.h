// Scope lens entries the Vulkan collector left out of the current main view.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker B
#pragma once

#include "../../Include/pip_dlssg_math.h"
#include <string>

namespace level_scope_lens
{
inline unsigned hud = 0, distort = 0;
inline const char* passPs(const SPass* pass) { return pass && pass->ps._get() ? pass->ps->cName.c_str() : nullptr; }
inline void __fastcall hudEntry(u32, const R_dsgraph::mapSorted_T::value_type& item)
{
    const SPass* pass = item.second.se && !item.second.se->passes.empty() ? item.second.se->passes[0]._get() : nullptr;
    hud += pipdlssg::scopeLens(passPs(pass)) == pipdlssg::ScopeLens::hud;
}
}

// The HUD parts drawn in the current main view, "<st|pm>:<base texture>,...". R4 and the Vulkan
// collector name a part with the same function, so the V6 scorer can compare the two lists.
namespace level_hud_parts
{
inline std::string collected; // Vulkan collector: the parts it took
inline const char* baseTexture(const SPass* pass)
{
    if (!pass || !pass->constants._get() || !pass->T._get())
        return "?";
    const ref_constant base = pass->constants->get("s_base");
    if (base._get())
        for (const auto& [stage, texture] : *pass->T._get())
            if (stage == base->samp.index && texture._get())
                return texture->cName.c_str();
    return "?";
}
inline void add(std::string& parts, const R_dsgraph::mapSorted_T::value_type& item)
{
    const dxRender_Visual* visual = item.second.pVisual;
    const bool progressive = visual && (visual->Type == MT_SKELETON_GEOMDEF_PM || visual->Type == MT_PROGRESSIVE);
    const SPass* pass = item.second.se && !item.second.se->passes.empty() ? item.second.se->passes[0]._get() : nullptr;
    if (!pipdlssg::hudPartListed(pipdlssg::scopeLens(level_scope_lens::passPs(pass)), false))
        return;
    if (!parts.empty())
        parts += ',';
    parts += progressive ? "pm:" : "st:";
    parts += baseTexture(pass);
}
}
