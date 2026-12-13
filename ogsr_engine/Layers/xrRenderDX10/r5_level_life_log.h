#pragma once
// N5 M2: shared LEVELLIFE telemetry formatting for the native live path.
// Single owner of the line shape so xrRenderPC_R4 (r4_loader.cpp) and
// xrRenderDX10 (dx10HW.cpp) emit byte-identical markers. Every call is
// gated on r5::liveStaticMode() here; no new switch, no other mode logs.
// Included from main-thread translation units after stdafx.h (Msg visible).

#include "r5_level_upload.h"
#include "level_live_mode.h"

namespace r5
{
// phase is one of "load", "unload", "resize", "shutdown". Values are a live
// LevelLife snapshot at the call site, logged as canonical unsigned decimals.
inline void logLevelLife(const char* phase)
{
    if (!liveStaticMode())
        return;
    const LevelLife life = levelLife();
    Msg("LEVELLIFE %s gen=%llu buffers=%llu geoBytes=%llu textures=%llu texBytes=%llu "
        "heaps=%llu targets=%llu fence=%llu completed=%llu arenaBytes=%llu arenaDesc=%llu stale=%llu",
        phase, life.gen, life.buffers, life.geoBytes, life.textures, life.texBytes,
        life.heaps, life.targets, life.fence, life.completed, life.arenaBytes,
        life.arenaDesc, life.stale);
}

} // namespace r5
