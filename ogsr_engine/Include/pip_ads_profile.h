#pragma once
#include "pip_dlssg_math.h"
#include <charconv>
#include <cmath>
#include <string_view>

namespace pipads
{
// These powers model exit pupils only. Never pass them to a projection,
// control sensitivity, scope zoom, or reticle scale.
inline float PupilPower(int level)
{
    constexpr float powers[] = {1.f,1.8171206f,3.3019273f,6.f};
    return powers[(std::clamp)(level,1,4)-1];
}

inline int ProfileNumber(const char* text)
{
    return text && text[0] >= '0' && text[0] <= '4' && !text[1] ? text[0]-'0' : -1;
}

inline int EffectiveProfile(int global, int weapon)
{
    return weapon >= 1 && weapon <= 4 ? weapon : global;
}

enum class ConfigGroup { Geometry, Blackout, SafeHeight };
constexpr float minSafeCm = -15.f, maxSafeCm = 10.f;
constexpr float inheritSafeCm = minSafeCm-1.f;

inline bool ParseSafeCm(std::string_view text, float& value)
{
    if (text.empty()) return false;
    if (text.front() == '+')
    {
        text.remove_prefix(1);
        if (text.empty() || text.front() == '-') return false;
    }
    const auto* end = text.data()+text.size();
    float cm{};
    const auto parsed = std::from_chars(text.data(),end,cm,std::chars_format::fixed);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isfinite(cm) || cm < minSafeCm || cm > maxSafeCm)
        return false;
    value = cm;
    return true;
}

inline float SafeCm(float global, float specific)
{
    if (specific >= minSafeCm && specific <= maxSafeCm) return specific;
    return std::isfinite(global) ? (std::clamp)(global,minSafeCm,maxSafeCm) : 0.f;
}

// Preserve every other weapon and the independent groups of keys.
// An empty replacement clears the override. No matching key means no write.
template<class Lines>
bool EditScopeSection(Lines& lines, const char* weapon, ConfigGroup group, const Lines& replacement)
{
    using Str = typename Lines::value_type;
    const auto lower = [](const Str& s) {
        return pipdlssg::ToLowerAscii<Str>(pipdlssg::TrimLtx(s).c_str());
    };
    const Str section = lower(weapon);
    if (section.empty()) return false;
    std::size_t first = lines.size(), end = lines.size();
    bool found = false;
    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        const Str t = pipdlssg::TrimLtx(lines[i]);
        if (t.empty() || t[0] != '[') continue;
        if (found) { end = i; break; }
        const auto close = t.find(']');
        if (close != Str::npos && lower(t.substr(1,close-1)) == section)
        {
            first = i+1;
            found = true;
        }
    }
    if (!found)
    {
        if (replacement.empty()) return false;
        if (!lines.empty() && !pipdlssg::TrimLtx(lines.back()).empty()) lines.emplace_back("");
        lines.emplace_back("["+section+"]");
        lines.insert(lines.end(),replacement.begin(),replacement.end());
        return true;
    }

    Lines out(lines.begin(),lines.begin()+first);
    out.insert(out.end(),replacement.begin(),replacement.end());
    bool removed = false;
    for (std::size_t i = first; i < end; ++i)
    {
        const auto eq = lines[i].find('=');
        const Str key = eq == Str::npos ? Str{} : lower(lines[i].substr(0,eq));
        const bool ours = group == ConfigGroup::SafeHeight ? key == "safe_height_cm" :
            group == ConfigGroup::Blackout ? key == "ads_blackout" :
            key == "lens_scale" || key == "body" || key == "z_offset";
        if (ours) removed = true;
        else out.push_back(lines[i]);
    }
    if (!removed && replacement.empty()) return false;
    out.insert(out.end(),lines.begin()+end,lines.end());
    lines.swap(out);
    return true;
}
} // namespace pipads
