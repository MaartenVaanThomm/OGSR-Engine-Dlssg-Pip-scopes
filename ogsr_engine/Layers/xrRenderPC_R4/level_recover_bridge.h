#pragma once
#include "../../Include/r5_diag_gate.h"
// M4 1c recovery policy, native-only interactive play only. Author: Claude Sonnet 5.6 (claude-sonnet-5-6).
// Rows: "R5DROP <frame> draw|stream|view ...". Every one is a fault in a test unless named.
#include "../../Include/level_preview.h"
#include "../../Include/level_recover.h"
#include "level_interactive.h"

namespace level_recover
{
// Strict replay and hybrid keep their first refusal.
inline bool policy() noexcept { return level_interactive::enabled() && level_interactive::nativeOnly(); }

inline bool inject(Step step) noexcept
{
    static Injection injection = Injection::parse("-n8_inject=" + r5_diag_gate::after("-n8_inject="));
    return policy() && injection.take(step);
}

// Lights the current view leaves out: both the local and the lighting producer skip them.
inline std::vector<const void*>& droppedLights()
{
    static std::vector<const void*> lights;
    return lights;
}

// Omission rows count per level, so a new level's first one always prints.
inline level_preview::Reports& omissionRows()
{
    static level_preview::Reports reports;
    return reports;
}

inline level_preview::Reports& detailRows()
{
    static level_preview::Reports reports;
    return reports;
}

// Counted row per family and reason, printed at counts 1, 2, 4, 8, ...
inline void report(const char* kind, const char* family, const char* reason)
{
    if (const auto count = omissionRows().sample(family, reason, kind, "-"))
        Msg("R5DROP %u %s family=%s reason=%.80s count=%u", Device.dwFrame, kind, family, reason, count);
}

// The older per-item REJECT rows: every one when strict, sampled per reason when a refusal can
// repeat on every frame.
inline bool rowDue(const char* reason)
{
    return !policy() || detailRows().sample("row", reason ? reason : "unknown", "-", "-") != 0;
}

// True: leave this one draw or caster out and go on. Only for content refusals.
inline bool dropDraw(const char* family, const char* reason)
{
    if (!policy() || !reason)
        return false;
    report("draw", family, reason);
    return true;
}

inline const bool dropHookInstalled = (dropHook() = &dropDraw, true);
} // namespace level_recover
