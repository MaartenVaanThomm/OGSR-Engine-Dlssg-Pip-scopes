#pragma once

#include <cstdlib>

namespace vkproof
{
struct Bound { const void* wrapper; const void* hardware; };

inline bool active()
{
    static const bool enabled = [] {
        const char* value = std::getenv("OGSR_VK_PROOF");
        return value && value[0] == '1' && value[1] == '\0';
    }();
    return enabled;
}

// Only the immediate context on the calling thread is represented.
inline thread_local Bound selected_vs{};
inline thread_local Bound selected_ps{};
inline thread_local Bound selected_gs{};

inline Bound bound(char stage)
{
    switch (stage)
    {
    case 'v': return selected_vs;
    case 'p': return selected_ps;
    case 'g': return selected_gs;
    default: return {};
    }
}

inline void select(char stage, const void* wrapper, const void* hardware)
{
    if (!active()) return;
    switch (stage)
    {
    case 'v': selected_vs = {wrapper, hardware}; break;
    case 'p': selected_ps = {wrapper, hardware}; break;
    case 'g': selected_gs = {wrapper, hardware}; break;
    }
}

inline void invalidate()
{
    if (!active()) return;
    selected_vs = {};
    selected_ps = {};
    selected_gs = {};
}
}
