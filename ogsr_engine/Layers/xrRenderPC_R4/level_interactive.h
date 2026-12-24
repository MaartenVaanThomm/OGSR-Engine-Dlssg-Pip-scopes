#pragma once
// N7 interactive preview by GPT-6.3 Astra (Codex).
// Keep the game clock and the input queue independent of replay. Never
// accept this mode as a source of reference frames or sampled evidence.
#include <shellapi.h>
#include <string_view>

namespace level_interactive
{
inline bool enabled() noexcept
{
    static const bool result = [] {
        int count = 0;
        auto args = CommandLineToArgvW(GetCommandLineW(), &count);
        if (!args)
            return false;
        int requests = 0;
        bool native = false, fx = false, ui = false, conflict = false;
        for (int i = 1; i < count; ++i)
        {
            const std::wstring_view arg(args[i]);
            if (arg == L"-n7_interactive")
                ++requests;
            else if (arg == L"-r5_native")
                native = true;
            else if (arg == L"-level_fx")
                fx = true;
            else if (arg == L"-level_ui")
                ui = true;
            else if (arg.starts_with(L"-immersion_") || arg == L"-level_ui_exit_menu" ||
                arg == L"-level_ui_dir" || arg == L"-level_ui_frames" ||
                arg == L"-level_live_dir" || arg == L"-level_live_frames")
                conflict = true;
        }
        LocalFree(args);
        return requests == 1 && native && fx && ui && !conflict;
    }();
    return result;
}
}
