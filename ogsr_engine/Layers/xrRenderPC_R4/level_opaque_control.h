#pragma once
#include "../../Include/r5_diag_gate.h"
// N6 M1 opaque control (-level_opaque_control, diagnostic only).
// Included from R4 translation units after stdafx.h.
//
// Opt-in ONLY under the exact token chain
//   -level_opaque_control -level_rigid -level_atmosphere -level_foliage
//   -level_surface -level_materials -level_live_control -level_catalog
// paired with actual R4 (!g_r5_native, g_current_renderer != 5) while
// ImmersionReplay::ReferenceActive() holds. No native/compat path ever takes
// this branch; without the new exact flag the old full control is unchanged.
//
// A requested but malformed pairing (the flag without the exact chain, a
// duplicate switch, or -level_live alongside it) fails loud with one LEVELIVE
// error line, never a silent fallback. A well-formed request on a non-R4
// renderer or without an active reference replay likewise fails loud once at
// Render() time; early OnFrame/Calculate calls stay harmless either way.
//
// Success logs exactly one ASCII marker per process, at the first real opaque
// view:
//   LEVELOPAQUE control=1

#include <cwchar>
#include <shellapi.h>

#include "../../xrGame/ImmersionReplay.h"

extern ENGINE_API bool g_r5_native;
extern ENGINE_API int g_current_renderer;

namespace level_opaque_control
{

struct State
{
    bool parsed = false;
    bool requested = false;
    bool argvOk = false;
    bool failed = false;
    bool markerLogged = false;
};

inline State& state()
{
    static State s;
    return s;
}

inline void fail(const char* token)
{
    State& s = state();
    if (s.failed)
        return;
    s.failed = true;
    s.argvOk = false;
    Msg("LEVELIVE error %s", token ? token : "unknown");
}

// Exact case-sensitive argv parse, once per process, on the calling thread.
inline void initOnce()
{
    State& s = state();
    if (s.parsed)
        return;
    s.parsed = true;

    int argc = 0;
    LPWSTR* argv = r5_diag_gate::argv(&argc);
    if (!argv)
        return; // Flag unreadable: not requested, stay silently inactive.

    bool opaque = false, rigid = false, atmosphere = false, foliage = false;
    bool surface = false, materials = false, liveControl = false, catalog = false;
    bool live = false; // -level_live is never part of this pairing.
    bool duplicate = false;
    // Full scan: never stop at the first duplicate, the opaque token itself
    // may come after it and the request must still fail loudly, not vanish.
    for (int i = 1; i < argc; ++i)
    {
        bool* slot = nullptr;
        if (std::wcscmp(argv[i], L"-level_opaque_control") == 0)
            slot = &opaque;
        else if (std::wcscmp(argv[i], L"-level_rigid") == 0)
            slot = &rigid;
        else if (std::wcscmp(argv[i], L"-level_atmosphere") == 0)
            slot = &atmosphere;
        else if (std::wcscmp(argv[i], L"-level_foliage") == 0)
            slot = &foliage;
        else if (std::wcscmp(argv[i], L"-level_surface") == 0)
            slot = &surface;
        else if (std::wcscmp(argv[i], L"-level_materials") == 0)
            slot = &materials;
        else if (std::wcscmp(argv[i], L"-level_live_control") == 0)
            slot = &liveControl;
        else if (std::wcscmp(argv[i], L"-level_live") == 0)
            slot = &live;
        else if (std::wcscmp(argv[i], L"-level_catalog") == 0)
            slot = &catalog;
        if (slot)
        {
            if (*slot)
                duplicate = true;
            *slot = true;
        }
    }
    LocalFree(argv);

    if (!opaque)
        return; // Not requested: silent, old full control untouched.
    s.requested = true;
    if (duplicate)
    {
        fail("duplicate_level_opaque_switch");
        return;
    }
    if (live)
    {
        fail("level_opaque_rejects_level_live");
        return;
    }
    if (!rigid || !atmosphere || !foliage || !surface || !materials || !liveControl || !catalog)
    {
        fail("level_opaque_requires_chain");
        return;
    }
    s.argvOk = true;
}

// Live gate: exact argv pairing plus actual R4 plus an active reference
// replay. The renderer/replay checks stay live so a late renderer selection
// or a refused replay is honoured. Never fails on mode/replay by itself, so
// early pre-initialization calls (OnFrame, Calculate) stay harmless while the
// renderer is not selected yet; scheduling (Calculate) and consuming (Render)
// agree on every frame because all three inputs are stable across a run.
inline bool active()
{
    initOnce();
    const State& s = state();
    if (!s.argvOk || s.failed)
        return false;
    if (g_r5_native || g_current_renderer == 5)
        return false;
    if (!ImmersionReplay::ReferenceActive())
        return false;
    return true;
}

// Render-time gate: an explicit, well-formed request on the wrong actual mode
// or without an active reference fails loudly once instead of silently falling
// back. Call only from Render(), where the renderer selection is final.
inline bool checkRender()
{
    initOnce();
    State& s = state();
    if (!s.requested || !s.argvOk || s.failed)
        return false;
    if (g_r5_native || g_current_renderer == 5)
    {
        fail("level_opaque_requires_r4");
        return false;
    }
    if (!ImmersionReplay::ReferenceActive())
    {
        fail("level_opaque_requires_reference");
        return false;
    }
    return true;
}

// Exactly one marker per process, at the first real opaque view.
inline void markFirstView()
{
    State& s = state();
    if (s.markerLogged)
        return;
    s.markerLogged = true;
    Msg("LEVELOPAQUE control=1");
}

} // namespace level_opaque_control
