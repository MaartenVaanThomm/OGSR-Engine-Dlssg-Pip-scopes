// Private 2E negative controls for the native UI checker (std only).
// Author: Claude Sonnet 5.6 (worker E).
#pragma once
#include <cwchar>
#include <string>
#include <vector>
#include "level_ui.h"

namespace r5_ui_neg {
struct Options
{
    std::string drop; // substring of the logical atlas name; draws using it are removed
    bool blank{}; // submit an empty UI frame
    bool freeze{}; // keep the first decoded frame of each movie
    bool noLoading{}; // do not capture the loading screen
    bool any() const { return !drop.empty() || blank || freeze || noLoading; }
};

// Returns false on a missing or non-ASCII -r5_ui_drop value.
inline bool parse(int argc, const wchar_t* const* argv, Options& out)
{
    out = Options{};
    for (int i = 1; i < argc; ++i)
    {
        if (std::wcscmp(argv[i], L"-r5_ui_blank") == 0)
            out.blank = true;
        else if (std::wcscmp(argv[i], L"-r5_ui_freeze") == 0)
            out.freeze = true;
        else if (std::wcscmp(argv[i], L"-r5_ui_noload") == 0)
            out.noLoading = true;
        else if (std::wcscmp(argv[i], L"-r5_ui_drop") == 0)
        {
            if (i + 1 >= argc || !argv[i + 1][0] || argv[i + 1][0] == L'-')
                return false;
            for (const wchar_t* c = argv[++i]; *c; ++c)
            {
                if (*c > 127)
                    return false;
                out.drop.push_back(static_cast<char>(*c >= L'A' && *c <= L'Z' ? *c + 32 : *c));
            }
        }
    }
    return true;
}

// Returns the number of removed draws.
inline size_t apply(const Options& options, std::vector<level_ui::Draw>& draws)
{
    const size_t before = draws.size();
    if (options.blank)
        draws.clear();
    else if (!options.drop.empty())
        std::erase_if(draws, [&](const level_ui::Draw& d) { return d.name.find(options.drop) != std::string::npos; });
    return before - draws.size();
}
}
