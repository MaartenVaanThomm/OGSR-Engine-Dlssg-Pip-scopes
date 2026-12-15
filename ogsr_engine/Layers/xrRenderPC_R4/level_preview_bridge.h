#pragma once
// Interactive draw policy by GPT-6.3 Astra (Codex).
#include "../../Include/level_preview.h"
#include "level_interactive.h"

namespace level_preview
{
// Immediate render thread only. The caller still advances the source
// traversal and never appends geometry or bindings for the omitted draw.
inline bool omit(Issue issue, const char* family, const char* reason,
    const char* vs = nullptr, const char* ps = nullptr)
{
    if (!canOmit(level_interactive::enabled(), issue))
        return false;
    static Reports reports;
    if (!vs) vs = "-";
    if (!ps) ps = "-";
    if (const auto count = reports.sample(family, reason, vs, ps))
        Msg("N7OMIT %u %s %s %.80s %.80s bucket=%u", Device.dwFrame, family, reason, vs, ps, count);
    return true;
}

// The strict failure callback owns the original replay diagnostic. This
// decision must be the last operation before returning from the item.
inline void unsupported(Issue issue, const char* family, const char* reason,
    void (*fail)(const char*), const char* vs = nullptr, const char* ps = nullptr)
{
    if (!omit(issue, family, reason, vs, ps))
        fail(reason);
}
}
