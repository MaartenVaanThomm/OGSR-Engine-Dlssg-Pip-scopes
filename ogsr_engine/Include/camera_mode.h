#pragma once

#include <string_view>

// Both integer console commands select one mode. Keep their saved values
// alive until cfg_save, which can run after CInput has been destroyed.
struct CameraInputMode
{
    int direct{1}, adjusted{};
    bool active{};

    bool Request(bool adjustedCommand, std::string_view value)
    {
        if (!value.empty() && value.front() == '=')
        {
            value.remove_prefix(1);
            while (!value.empty() && (value.front() == ' ' || value.front() == '\t'))
                value.remove_prefix(1);
        }
        if (value != "0" && value != "1") return false;
        adjusted = adjustedCommand == (value == "1") ? 1 : 0;
        direct = 1-adjusted;
        return true;
    }

    // A console command may arrive inside the input callback. Change both
    // the polling order and the visual mode together on the next frame.
    bool BeginFrame()
    {
        if (active == (adjusted != 0)) return false;
        active = adjusted != 0;
        return true;
    }
};
