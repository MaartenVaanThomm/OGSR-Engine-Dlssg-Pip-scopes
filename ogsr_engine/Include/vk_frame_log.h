#pragma once
// The per-frame log rows (accepted view LEVEL* rows, per-frame R5VK rows) are written only with -r5_frame_log
// or -vk_validation on the command line. Errors, warnings, refusals, events and sampled-frame rows are not gated.
// Read once; engine and renderer module each read the process command line.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

#include <string_view>

#pragma comment(lib, "shell32.lib")

namespace vk_frame_log {
inline bool requested(const wchar_t* const* args, int count) {
    for (int i = 0; i < count; ++i) {
        const std::wstring_view arg = args[i];
        if (arg == L"-r5_frame_log" || arg == L"-vk_validation")
            return true;
    }
    return false;
}

inline bool on() {
    static const bool value = [] {
        int count = 0;
        wchar_t** args = CommandLineToArgvW(GetCommandLineW(), &count);
        const bool result = args && requested(args, count);
        if (args)
            LocalFree(args);
        return result;
    }();
    return value;
}
} // namespace vk_frame_log
