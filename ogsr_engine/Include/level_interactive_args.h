#pragma once
// Why -n7_interactive is refused (M4 A14), std only. Claude Sonnet 5.6 (W1).

#include <span>
#include <string>
#include <string_view>

namespace level_interactive_args
{

// Empty when the arguments arm the mode or do not ask for it. Otherwise the
// first conflicting or missing switch. args excludes the program name.
inline std::wstring refusal(std::span<const std::wstring_view> args)
{
    int requests = 0;
    bool native = false, fx = false, ui = false;
    std::wstring_view conflict;
    for (const std::wstring_view arg : args)
    {
        if (arg == L"-n7_interactive")
            ++requests;
        else if (arg == L"-r5_native")
            native = true;
        else if (arg == L"-level_fx")
            fx = true;
        else if (arg == L"-level_ui")
            ui = true;
        else if (conflict.empty() && (arg.starts_with(L"-immersion_") || arg == L"-level_ui_exit_menu" ||
                     arg == L"-level_ui_dir" || arg == L"-level_ui_frames" || arg == L"-level_live_dir" ||
                     arg == L"-level_live_frames"))
            conflict = arg;
    }
    if (requests == 0)
        return {};
    if (requests > 1)
        return L"repeated=-n7_interactive";
    if (!conflict.empty())
        return L"conflict=" + std::wstring(conflict);
    if (!native)
        return L"missing=-r5_native";
    if (!fx)
        return L"missing=-level_fx";
    if (!ui)
        return L"missing=-level_ui";
    return {};
}

} // namespace level_interactive_args
