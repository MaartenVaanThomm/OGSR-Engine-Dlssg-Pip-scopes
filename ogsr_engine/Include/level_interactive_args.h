#pragma once

// The one rule for -n7_interactive, shared by the renderer (level_interactive.h) and the Vulkan
// startup gate (vk_startup_options.h) so they cannot disagree. Standard library only.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <string_view>

namespace level_interactive_args
{
struct Args
{
    int requests = 0;
    bool native = false, vulkan = false, live = false, world = false, collect = false;
    bool fx = false, ui = false, immersion = false, replayOnly = false;
};

// Arguments after the executable name.
inline Args Scan(const wchar_t* const* args, int count)
{
    Args r;
    for (int i = 0; i < count; ++i)
    {
        const std::wstring_view arg(args[i]);
        if (arg == L"-n7_interactive")
            ++r.requests;
        else if (arg == L"-r5_native")
            r.native = true;
        else if (arg == L"-renderer_r5_vk")
            r.vulkan = true;
        else if (arg == L"-vk_live")
            r.live = true;
        else if (arg == L"-vk_world")
            r.world = true;
        else if (arg == L"-vk_collect")
            r.collect = true;
        else if (arg == L"-level_fx")
            r.fx = true;
        else if (arg == L"-level_ui")
            r.ui = true;
        else if (arg.substr(0, 11) == L"-immersion_")
            r.immersion = true;
        else if (arg == L"-level_ui_exit_menu" || arg == L"-level_ui_inventory" || arg == L"-vk_replay_next" ||
            arg == L"-level_ui_dir" || arg == L"-level_ui_frames" || arg == L"-level_live_dir" || arg == L"-level_live_frames")
            r.replayOnly = true;
    }
    return r;
}

// Why the Vulkan startup refuses the request; nullptr without -n7_interactive, for the DX12
// -r5_native preview and for an accepted Vulkan request.
inline const char* VulkanProblem(const Args& a)
{
    if (!a.requests || (a.native && !a.vulkan))
        return nullptr;
    if (a.requests > 1)
        return "duplicate -n7_interactive request";
    if (a.immersion)
        return "-n7_interactive cannot be combined with -immersion_* switches";
    if (!a.vulkan)
        return "-n7_interactive requires -renderer_r5_vk (not the R4 renderer)";
    if (!a.collect)
        return "-n7_interactive requires -vk_collect";
    if (!a.live || !a.world)
        return "-n7_interactive requires -vk_live -vk_world";
    if (!a.ui || !a.fx)
        return "-n7_interactive requires -level_fx -level_ui";
    if (a.replayOnly)
        return "-n7_interactive rejects replay-only and capture switches";
    return nullptr;
}

inline bool Enabled(const Args& a)
{
    if (a.requests != 1 || !a.fx || !a.ui || a.immersion || a.replayOnly)
        return false;
    return (a.native && !a.vulkan) || (a.vulkan && VulkanProblem(a) == nullptr);
}
}
