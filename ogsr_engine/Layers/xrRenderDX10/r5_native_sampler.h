// The mip bias of R4's main sampler states (dx10SamplerStateCache.cpp), for the
// native static samplers (lead item 222). It is the captured level setting; a
// pass bakes it into its root signature. The first record() after a level unload
// or quickload rebuilds those passes if the setting changed (lead item 224).
// Hybrid keeps its previous value.
// Author: Claude Sonnet 5.6 (Claude Code).
#pragma once

#include <windows.h>

#include "../../Include/level_texture.h"
#include "../xrRenderPC_R4/level_interactive.h"

namespace r5_sampler
{
inline float mainMipBias(float hybrid = 0.f) noexcept
{
    return level_interactive::nativeOnly() ? level_texture::instance().sampler.mipBias : hybrid;
}

// Lead item 224: these headers cannot call Msg(), so a pass build is noted here
// and level_live_bridge.h logs it.
struct Built
{
    unsigned count;
    float bias;
};
inline Built gradeBuilt{}, postPpBuilt{};
inline void note(Built& built) noexcept
{
    ++built.count;
    built.bias = mainMipBias();
}
} // namespace r5_sampler
