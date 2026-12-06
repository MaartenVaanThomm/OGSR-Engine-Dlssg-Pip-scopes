#pragma once

// Test-only parser approximating CInifile, not the engine's parser: it understands section headers,
// ';' comments and case-insensitive section names, just enough to check pip_scopes.ltx key names and
// ranges. It is stricter than the engine on purpose (Weapon.cpp, pip_cfg_load silently clamps
// out-of-range values, so a typo like lens_scale = 12 is caught here instead of being clamped
// without a word). Do not use it for loading; only the tests include this header.

#include <cstdlib>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "../ogsr_engine/Include/pip_dlssg_math.h"

namespace pipcfg
{
struct Range
{
    const char* key;
    float lo, hi;
};

inline const Range* Ranges(size_t& n)
{
    static const Range r[] = {
        {"lens_scale", pipdlssg::kLensScaleMin, pipdlssg::kLensScaleMax},
        {"body", pipdlssg::kBodyMin, pipdlssg::kBodyMax},
        {"z_offset", pipdlssg::kZOffsetMin, pipdlssg::kZOffsetMax},
    };
    n = sizeof(r) / sizeof(r[0]);
    return r;
}

// Counts what was validated, so a test can tell a checked non-empty file from a vacuous pass
// over comments. `keys` counts every known-key entry that reached value checking.
struct Result
{
    std::vector<std::string> errors; // human-readable; empty = valid
    size_t sections = 0; // distinct sections seen
    size_t keys = 0;
};

// Returns the validation result with counts; empty errors = valid (an empty or comment-only
// file is valid: every key is optional and the game falls back to the console values).
inline Result ValidateCounted(const std::string& text)
{
    Result r;
    std::istringstream in(text);
    std::string line, section;
    std::set<std::string> sections, keysInSection;
    int lineNo = 0;

    auto err = [&](const std::string& m) { r.errors.push_back("line " + std::to_string(lineNo) + ": " + m); };

    while (std::getline(in, line))
    {
        ++lineNo;
        if (const auto semi = line.find(';'); semi != std::string::npos)
            line.erase(semi); // ltx comment
        line = pipdlssg::TrimLtx(line);
        if (line.empty())
            continue;

        if (line.front() == '[')
        {
            if (line.back() != ']' || line.size() < 3)
            {
                err("malformed section header '" + line + "'");
                section.clear();
                continue;
            }
            section = pipdlssg::ToLowerAscii<std::string>(line.substr(1, line.size() - 2).c_str());
            keysInSection.clear();
            // The engine keys the map by lower-cased section, so a case-only duplicate would overwrite silently.
            if (!sections.insert(section).second)
                err("duplicate section [" + section + "] (names are case-insensitive)");
            continue;
        }

        const auto eq = line.find('=');
        if (eq == std::string::npos)
        {
            err("expected 'key = value', got '" + line + "'");
            continue;
        }
        if (section.empty())
        {
            err("key outside any section");
            continue;
        }

        const std::string key = pipdlssg::TrimLtx(line.substr(0, eq));
        const std::string val = pipdlssg::TrimLtx(line.substr(eq + 1));

        size_t n = 0;
        const Range* ranges = Ranges(n);
        const Range* known = nullptr;
        for (size_t i = 0; i < n; ++i)
            if (key == ranges[i].key)
                known = &ranges[i];
        if (!known)
        {
            err("[" + section + "] unknown key '" + key + "'");
            continue;
        }
        ++r.keys;
        if (!keysInSection.insert(key).second)
            err("[" + section + "] duplicate key '" + key + "'");

        char* end = nullptr;
        const float v = std::strtof(val.c_str(), &end);
        if (val.empty() || *end != '\0')
        {
            err("[" + section + "] " + key + ": '" + val + "' is not a number");
            continue;
        }
        if (v < known->lo || v > known->hi)
            err("[" + section + "] " + key + " = " + val + " is outside " + std::to_string(known->lo) + " .. " + std::to_string(known->hi));
    }
    r.sections = sections.size();
    return r;
}

// Returns human-readable errors; empty = valid.
inline std::vector<std::string> Validate(const std::string& text) { return ValidateCounted(text).errors; }
} // namespace pipcfg
