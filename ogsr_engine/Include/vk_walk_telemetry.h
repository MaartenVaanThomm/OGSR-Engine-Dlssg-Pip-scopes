#pragma once

// N5.1 opt-in live walk telemetry (-vk_walk) for no-replay in-level player
// control. Pure standard C++ formatting/validation shared with unit tests.
// Author: Gemini 4 Hydrogen (Medium), December 2026.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace vk_walk
{
struct Sample
{
    uint32_t dev = 0;
    bool ready = false;
    bool alive = false;
    bool paused = false;
    uint32_t precache = 0;
    int32_t sector = -1;
    uint32_t mstate = 0;
    bool hasActor = false;
    float actorPos[3]{};
    float camPos[3]{};
    float camDir[3]{};
    bool hasRange = false;
    float forwardRange = 0.0f;
};

inline bool finiteVec3(const float v[3])
{
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

inline bool isFinite(const Sample& s)
{
    if (!s.hasActor || !finiteVec3(s.actorPos))
        return false;
    if (!finiteVec3(s.camPos) || !finiteVec3(s.camDir))
        return false;
    if (s.hasRange && (!std::isfinite(s.forwardRange) || s.forwardRange < 0.0f))
        return false;
    return true;
}

inline std::string formatVec3(const float v[3], bool present = true)
{
    if (!present || !finiteVec3(v))
        return "none";
    char buf[96]{};
    std::snprintf(buf, sizeof(buf), "%.4f,%.4f,%.4f", v[0], v[1], v[2]);
    return buf;
}

inline std::string formatLine(const Sample& s)
{
    const bool finite = isFinite(s);
    const std::string actorStr = formatVec3(s.actorPos, s.hasActor);
    const std::string camStr = formatVec3(s.camPos);
    const std::string dirStr = formatVec3(s.camDir);
    char rangeStr[32]{};
    if (s.hasRange && std::isfinite(s.forwardRange) && s.forwardRange >= 0.0f)
        std::snprintf(rangeStr, sizeof(rangeStr), "%.4f", s.forwardRange);
    else
        std::snprintf(rangeStr, sizeof(rangeStr), "none");

    char line[384]{};
    std::snprintf(line, sizeof(line),
        "VKWALK dev=%u ready=%u alive=%u paused=%u precache=%u finite=%u sector=%d mstate=0x%08x actor=%s cam=%s dir=%s range=%s",
        s.dev,
        s.ready ? 1u : 0u,
        s.alive ? 1u : 0u,
        s.paused ? 1u : 0u,
        s.precache,
        finite ? 1u : 0u,
        s.sector,
        s.mstate,
        actorStr.c_str(),
        camStr.c_str(),
        dirStr.c_str(),
        rangeStr);
    return line;
}

// Engine-side hook called once per presented live Vulkan frame when -vk_walk is active.
void OnPresentedFrame();
} // namespace vk_walk
