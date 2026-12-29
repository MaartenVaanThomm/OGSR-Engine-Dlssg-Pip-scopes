#pragma once
// Interactive draw policy by GPT-6.3 Astra (Codex).
#include "../../Include/level_preview.h"
#include "level_interactive.h"

namespace level_preview
{
// Sampled per level: a level load starts the counts again.
inline Reports& rows()
{
    static Reports reports;
    return reports;
}

// Immediate render thread only. The caller still advances the source
// traversal and leaves no geometry or bindings for the omitted draw.
inline bool omit(Issue issue, const char* family, const char* reason,
    const char* vs = nullptr, const char* ps = nullptr, const char* source = nullptr)
{
    if (!canOmit(level_interactive::enabled(), issue))
        return false;
    Reports& reports = rows();
    if (!reason) reason = "unknown";
    if (!vs) vs = "-";
    if (!ps) ps = "-";
    if (const auto count = reports.sample(family, reason, vs, ps, source ? source : ""))
        Msg("N7OMIT %u %s %s %.80s %.80s bucket=%u%s%.80s", Device.dwFrame, family,
            reason, vs, ps, count, source ? " source=" : "", source ? source : "");
    return true;
}

// Use only inside a single-item builder that appends on success. A failure
// must return immediately. Traversal and view errors use fail directly.
struct DrawFailure
{
    const char* family;
    void (*fail)(const char*);
    const SPass* pass = nullptr;
    const char* source = nullptr;

    void operator()(const char* reason) const
    {
        const auto* vs = pass ? pass->vs._get() : nullptr;
        const auto* ps = pass ? pass->ps._get() : nullptr;
        if (!omit(Issue::DrawInput, family, reason, vs ? vs->cName.c_str() : nullptr,
                ps ? ps->cName.c_str() : nullptr, source))
            fail(reason);
    }
};

// The strict failure callback owns the original replay diagnostic. This
// decision must be the last operation before returning from the item.
inline void unsupported(Issue issue, const char* family, const char* reason,
    void (*fail)(const char*), const char* vs = nullptr, const char* ps = nullptr)
{
    if (!omit(issue, family, reason, vs, ps))
        fail(reason);
}
}
