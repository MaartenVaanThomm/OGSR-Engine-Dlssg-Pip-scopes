#pragma once

#include "memory_space.h"

class CWeapon;

// What enemies know about the player (docs/AI_STEALTH.md), console commands of the same names. g_ai_stealth 0 turns all of them off
extern int g_ai_stealth, g_ai_save_fix, g_ai_danger_fix, g_ai_memory_fix, g_ai_hit_memory, g_ai_walls, g_ai_light;
extern int g_ai_hear, g_ai_hear_mutants, g_ai_witness, g_ai_mutant_lost, g_ai_mutant_feel, g_ai_mutant_shot, g_ai_bodies, g_ai_drag;
extern float g_ai_hit_error, g_ai_share, g_ai_search_time, g_ai_alarm_time, g_ai_close, g_ai_close_time, g_ai_close_dark, g_ai_notice_fade, g_ai_mutant_dogs;
extern float g_ai_hear_mutant_voice, g_ai_hear_mutant_run, g_ai_hear_mutant_walk;

namespace ai_stealth
{
inline bool on(int option) { return g_ai_stealth && option; }
inline float value(float option) { return g_ai_stealth ? option : 0.f; }
inline u32 ms(float option) { return u32(value(option) * 1000.f); }

bool is_player(const CObject* object);
bool silenced(const CWeapon* weapon);
// Part of the hearing distance left by rain and storms
float weather(bool shot);

// A remembered place of the player, moved off the real one by up to error metres. The same place gives the same error
void blur(MemorySpace::SObjectParams& place, const CGameObject* listener, float error);
// What a listener makes out of an unsilenced shot: the place when it is near, only the direction from far
void blur_shot(MemorySpace::SObjectParams& place, const CGameObject* listener);
// A clear line without walls between two points
bool no_wall(const Fvector& from, const Fvector& to);

// Memory in the saves (g_ai_save_fix). The game loads the age of a memory with the wrong sign, enables what was forgotten and gives it to the whole squad.
// The format stays: the highest bit of the last time marks a forgotten one
template <typename T>
bool knows(const MemorySpace::CMemoryObject<T>& object, MemorySpace::squad_mask_type mask)
{
    return !on(g_ai_save_fix) || object.m_squad_mask.test(mask);
}

template <typename T>
u32 save_last_time(const MemorySpace::CMemoryObject<T>& object)
{
    const u32 age = Device.dwTimeGlobal >= object.m_level_time ? (Device.dwTimeGlobal - object.m_last_level_time) & 0x7fffffff : 0;
    return on(g_ai_save_fix) && !object.m_enabled ? age | 0x80000000 : age;
}

template <typename T>
void load_times(MemorySpace::CMemoryObject<T>& object, MemorySpace::squad_mask_type mask)
{
    const u32 now = Device.dwTimeGlobal, age = object.m_level_time, last_age = object.m_last_level_time & 0x7fffffff;
    if (!on(g_ai_save_fix))
    {
        object.m_level_time = now + age;
        object.m_last_level_time = now + last_age;
        return;
    }
    object.m_enabled = !(object.m_last_level_time & 0x80000000) && !(g_ai_search_time > 0.f && age > ms(g_ai_search_time));
    object.m_level_time = age < now ? now - age : 1;
    object.m_last_level_time = last_age < now ? now - last_age : 1;
    object.m_squad_mask.assign(mask);
}
} // namespace ai_stealth

float ai_player_sound_walls(const Fvector& ear, const Fvector& sound);
