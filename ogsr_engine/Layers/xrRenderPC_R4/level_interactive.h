#pragma once
// N7 interactive preview by GPT-6.3 Astra (Codex).
// Keep the game clock and the input queue independent of replay. Never
// accept this mode as a source of reference frames or sampled evidence.
#include <shellapi.h>
#include <string_view>
#include "../../Include/level_interactive_args.h"

namespace level_interactive
{
inline bool enabled() noexcept
{
    static const bool result = [] {
        int count = 0;
        auto args = CommandLineToArgvW(GetCommandLineW(), &count);
        if (!args)
            return false;
        const bool on = level_interactive_args::Enabled(level_interactive_args::Scan(args + 1, count - 1));
        LocalFree(args);
        return on;
    }();
    return result;
}

// The Vulkan preview does not draw night vision, heat vision or the gas mask and packs the view
// without them. The DX12 preview shares these headers, so the caller says whether it is collecting.
inline bool omitsViewEffects(bool vulkanCollecting) noexcept { return vulkanCollecting && enabled(); }
inline int packedPnvMode(int mode, bool vulkanCollecting) noexcept { return omitsViewEffects(vulkanCollecting) ? 0 : mode; }
}
