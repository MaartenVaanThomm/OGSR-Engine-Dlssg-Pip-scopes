#pragma once
// N7 interactive preview by GPT-6.3 Astra (Codex).
// Keep the game clock and the input queue independent of replay. Never
// accept this mode as a source of reference frames or sampled evidence.
#include <shellapi.h>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
#include "../../Include/level_interactive_args.h"
#include "../../Include/r5_diag_gate.h"

namespace level_interactive
{
inline bool enabled() noexcept;

// -r5_native_only, for headers that do not see HW.nativeOnly.
inline bool nativeOnly() noexcept
{
    static const bool value = r5_diag_gate::has("-r5_native_only");
    return value;
}

// terrain_high (r_terrain_parallax_enable on) is also a native replay path: it needs
// the full single pass and the terrain_high gloss variants outside the preview.
inline bool terrainHigh() noexcept
{
    return nativeOnly() || enabled();
}

// The refusal reason of this process's command line, or empty.
inline std::wstring refusal()
{
    int count = 0;
    auto args = r5_diag_gate::argv(&count);
    if (!args)
        return L"unreadable=command_line";
    std::vector<std::wstring_view> list(args + (count > 0 ? 1 : 0), args + count);
    std::wstring why = level_interactive_args::refusal(list);
    LocalFree(args);
    return why;
}

inline bool enabled() noexcept
{
    static const bool result = r5_diag_gate::has("-n7_interactive") && [] {
        int count = 0;
        auto args = r5_diag_gate::argv(&count);
        if (!args)
            return false;
        bool asked = false;
        for (int i = 1; i < count; ++i)
            asked = asked || std::wstring_view(args[i]) == L"-n7_interactive";
        LocalFree(args);
        return asked && refusal().empty();
    }();
    return result;
}
}
