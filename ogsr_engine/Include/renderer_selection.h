#pragma once
// renderer_selection.h — startup renderer selection for the R5 native hybrid (N1).
//
// Self-contained (standard headers only): CEngineAPI::Initialize and the CPU
// unit tests share this parsing, so no engine, D3D/DXGI or Win32 types here.
// The native hybrid (renderer_r5_native, -r5_native) keeps g_current_renderer
// at 5 so the existing renderer console service keeps working; a dedicated
// g_r5_native flag selects the native device path. Conflicting or invalid
// selections are reported (invalid/missing_value/is_conflict) so the caller
// can fail closed; there is no silent fallback to another renderer.

#include <cstddef>

namespace renderer_selection {

// Canonical native renderer name used on the command line and in R5NATIVE log lines.
inline constexpr wchar_t kNativeName[] = L"renderer_r5_native";

struct Selection
{
    bool r4 = false;            // -r4 or -renderer renderer_r4
    bool r5 = false;            // -r5 or -renderer renderer_r5
    bool native = false;        // -r5_native or -renderer renderer_r5_native
    bool yard = false;          // any -r5_yard* switch (rail yard test/bench modes)
    bool timeline = false;      // -r5_timeline switch
    bool invalid = false;       // unknown -renderer value
    bool missing_value = false; // -renderer without a following value
};

inline wchar_t fold(wchar_t c) { return (c >= L'a' && c <= L'z') ? static_cast<wchar_t>(c - 32) : c; }

inline bool iequal(const wchar_t* a, const wchar_t* b)
{
    // ASCII-only fold: every recognised switch and value is plain ASCII.
    if (!a || !b)
        return false;
    for (; *a && *b; ++a, ++b)
        if (fold(*a) != fold(*b))
            return false;
    return *a == *b;
}

inline bool istarts(const wchar_t* a, const wchar_t* prefix)
{
    if (!a || !prefix)
        return false;
    for (; *prefix; ++a, ++prefix)
        if (!*a || fold(*a) != fold(*prefix))
            return false;
    return true;
}

// Parses count words starting at argv. The caller skips argv[0] (program name)
// exactly like CEngineAPI::Initialize does with CommandLineToArgvW.
inline Selection parse(const wchar_t* const* argv, int count)
{
    Selection sel;
    for (int i = 0; i < count; ++i)
    {
        const wchar_t* arg = argv[i];
        if (!arg)
            continue;
        if (iequal(arg, L"-r5_native"))
            sel.native = true;
        else if (iequal(arg, L"-r5"))
            sel.r5 = true;
        else if (iequal(arg, L"-r4"))
            sel.r4 = true;
        else if (iequal(arg, L"-r5_timeline"))
            sel.timeline = true;
        else if (istarts(arg, L"-r5_yard"))
            sel.yard = true;
        else if (iequal(arg, L"-renderer"))
        {
            if (++i >= count || !argv[i])
                sel.missing_value = true;
            else if (iequal(argv[i], kNativeName))
                sel.native = true;
            else if (iequal(argv[i], L"renderer_r5"))
                sel.r5 = true;
            else if (iequal(argv[i], L"renderer_r4"))
                sel.r4 = true;
            else
                sel.invalid = true;
        }
    }
    return sel;
}

// Fail-closed conflicts: the legacy r4+r5 clash plus any native mix with
// another renderer, the rail yard or the timeline diagnostic. Invalid or
// missing -renderer values also conflict so the caller aborts before use.
inline bool is_conflict(const Selection& sel)
{
    if (sel.invalid || sel.missing_value)
        return true;
    if (sel.r4 && (sel.r5 || sel.native))
        return true;
    if (sel.r5 && sel.native)
        return true;
    if (sel.native && (sel.yard || sel.timeline))
        return true;
    return false;
}

// g_current_renderer value for a validated selection: native shares 5 with
// compat so the existing console services keep working.
inline int renderer_number(const Selection& sel) { return (sel.r5 || sel.native) ? 5 : 4; }

// Narrow requested name for the startup marker (Msg %s).
inline const char* requested_name(const Selection& sel)
{
    if (sel.native)
        return "renderer_r5_native";
    return sel.r5 ? "renderer_r5" : "renderer_r4";
}

} // namespace renderer_selection
