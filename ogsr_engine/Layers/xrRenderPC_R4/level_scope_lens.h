// Scope lens entries the Vulkan collector left out of the current main view.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker B
#pragma once

#include "../../Include/pip_dlssg_math.h"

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
