#pragma once
// The faults of renderer_r5_vk_planted.dll (CMake option OGSR_VK_PLANTED), a
// test-only build that module_frames uses to show its checks can fail. Included
// only under R5VK_PLANTED. OGSR_VK_PLANT names the fault; it is read at each
// use, so one process can plant several.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <windows.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace gamevk::planted
{
enum class Fault
{
    None,
    EmissiveAfterLocals,  // sun, local lights, emissive
    EmissiveBeforeSun,    // emissive, sun, local lights
    EmissiveAdded,        // blended ONE/ONE instead of replacing
    WallmarksBeforeGrass, // before the grass and HUD draws
};

inline const char* name(Fault fault)
{
    constexpr const char* names[] = {"none", "emissive_after_locals", "emissive_before_sun", "emissive_added",
        "wallmarks_before_grass"};
    return names[static_cast<int>(fault)];
}

inline Fault fault()
{
    char text[32];
    const DWORD length = GetEnvironmentVariableA("OGSR_VK_PLANT", text, sizeof(text));
    if (length && length < sizeof(text))
        for (int i = 1; i < 5; ++i)
            if (!std::strcmp(text, name(static_cast<Fault>(i))))
                return static_cast<Fault>(i);
    return Fault::None;
}

// The planted faults of the V5 captures, one per run: OGSR_VK_V5_FAULT is
// blend_linear, encode_twice, no_grass, weapon_full_depth, exposure_110,
// no_shafts, no_bloom, no_sprite, no_water, no_particles or menu_resets_exposure.
inline const char* v5Name()
{
    static char text[32]{};
    const DWORD length = GetEnvironmentVariableA("OGSR_VK_V5_FAULT", text, sizeof(text));
    return length && length < sizeof(text) ? text : nullptr;
}

// A shared control and fault run (V6): with OGSR_VK_V5_FAULT_FROM=N the fault is
// on only while a captured frame of play N or later is recorded. Without it the
// fault is always on.
inline int32_t capturedPlay = -1; // of the frame being recorded; -1: not captured
// Draws or passes the V5 fault removed or switched in the frame being recorded; logged per captured
// frame, so a shared run shows that the fault did something.
inline uint32_t switched = 0;

inline bool v5Active()
{
    char text[16]{};
    const DWORD length = GetEnvironmentVariableA("OGSR_VK_V5_FAULT_FROM", text, sizeof(text));
    if (!length)
        return true;
    char* end = text;
    const long parsed = length < sizeof(text) ? std::strtol(text, &end, 10) : 0;
    const long from = *end ? 0 : parsed; // trailing characters make it a bad value
    return from > 0 && capturedPlay >= from; // a bad value leaves it off, which the scorer refuses
}

inline bool v5(const char* fault)
{
    const char* set = v5Name();
    return set && !std::strcmp(set, fault) && v5Active();
}
}
