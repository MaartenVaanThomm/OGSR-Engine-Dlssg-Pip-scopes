#include "stdafx.h"
#include "ai_stealth.h"
#include "Actor.h"
#include "Inventory.h"
#include "Weapon.h"
#include "WeaponMagazined.h"
#include "Level.h"
#include "GamePersistent.h"
#include "ai_space.h"
#include "level_graph.h"
#include "ai_object_location.h"
#include "../xr_3da/GameMtlLib.h"
#include "../xrServerEntities/ai_sounds.h"

int g_ai_stealth = 1, g_ai_save_fix = 0, g_ai_danger_fix = 0, g_ai_memory_fix = 0, g_ai_hit_memory = 0, g_ai_walls = 0, g_ai_light = 0;
int g_ai_hear = 0, g_ai_hear_mutants = 0, g_ai_mutant_lost = 0, g_ai_mutant_feel = 0, g_ai_mutant_shot = 0, g_ai_bodies = 0, g_ai_drag = 0;
float g_ai_hit_error = 15.f, g_ai_share = 0.f, g_ai_search_time = 0.f, g_ai_alarm_time = 0.f, g_ai_close = 0.f, g_ai_close_time = 0.5f, g_ai_close_dark = 2.f;
float g_ai_notice_fade = 0.f, g_ai_mutant_dogs = 5.f;
// metres at which the enemies hear the player
float g_ai_hear_rifle = 65.f, g_ai_hear_sniper = 100.f, g_ai_hear_mg = 80.f, g_ai_hear_pistol = 50.f, g_ai_hear_shotgun = 50.f, g_ai_hear_silenced = 10.f, g_ai_hear_special = 5.f;
float g_ai_hear_run = 14.f, g_ai_hear_walk = 3.f, g_ai_hear_crouch = 2.f, g_ai_hear_low = 0.f;
// and the mutants that attack, run and walk
float g_ai_hear_mutant_voice = 30.f, g_ai_hear_mutant_run = 20.f, g_ai_hear_mutant_walk = 6.f;
// part of the distance taken away by rain and thunderstorms, and how much of that applies to shots
float g_ai_rain = 0.f, g_ai_storm = 0.f, g_ai_rain_shots = 1.f;
// for the scripts
int g_ai_hunt = 0, g_ai_witness = 0, g_ai_quests = 0;

bool isActorAccelerated(u32 mstate, bool ZoomMode);

namespace ai_stealth
{
bool is_player(const CObject* object) { return object && g_actor && object->ID() == Actor()->ID(); }

bool silenced(const CWeapon* weapon) { return weapon && weapon->IsSilencerAttached(); }

static float shot_distance(const CWeapon* weapon, float file_distance)
{
    if (!weapon)
        return file_distance;
    if (weapon->IsSilencerAttached())
        return pSettings->r_s32(weapon->cNameSect(), "silencer_status") == ALife::eAddonPermanent ? g_ai_hear_special : g_ai_hear_silenced;

    switch (weapon->ef_weapon_type())
    {
    case 5: return g_ai_hear_pistol;
    case 6:
    case 7:
    case 8: return g_ai_hear_rifle;
    case 9: return g_ai_hear_shotgun;
    case 10: return g_ai_hear_mg;
    case 11: return g_ai_hear_sniper;
    default: return file_distance; // launchers
    }
}

static float step_distance(const CActor* actor)
{
    const u32 state = actor->MovingState();
    const bool fast = isActorAccelerated(state, actor->IsZoomAimingMode());
    if (state & mcCrouch)
        return fast ? g_ai_hear_crouch : g_ai_hear_low;
    return fast ? g_ai_hear_run : g_ai_hear_walk;
}

float weather(bool shot)
{
    const auto& env = *GamePersistent().Environment().CurrentEnv;
    const float rain = std::clamp(env.rain_density / 0.1f, 0.f, 1.f);
    return 1.f - rain * (env.bolt_period > 0.f ? _max(g_ai_storm, g_ai_rain) : g_ai_rain) * (shot ? g_ai_rain_shots : 1.f);
}

// Each wall leaves 0.3 of the distance
static float walls(const Fvector& ear, const Fvector& sound)
{
    Fvector dir;
    dir.sub(sound, ear);
    const float range = dir.magnitude();
    if (range < 0.5f)
        return 1.f;
    dir.div(range);

    CDB::COLLIDER collider;
    collider.ray_query(CDB::OPT_CULL, Level().ObjectSpace.GetStaticModel(), ear, dir, range - 0.2f);
    xr_vector<float> hits;
    for (size_t i = 0; i < collider.r_count(); ++i)
    {
        const auto& hit = collider.r_begin()[i];
        const SGameMtl* material = GMLib.GetMaterialByIdx(Level().ObjectSpace.GetStaticTris()[hit.id].material);
        if (!material->Flags.test(SGameMtl::flPassable) && material->fVisTransparencyFactor <= 0.f)
            hits.push_back(hit.range);
    }
    std::sort(hits.begin(), hits.end());

    float result = 1.f, last = -1.f;
    for (const float hit : hits)
    {
        if (hit - last > 0.5f)
            result *= 0.3f;
        last = hit;
    }
    return result;
}

bool no_wall(const Fvector& from, const Fvector& to)
{
    Fvector dir;
    dir.sub(to, from);
    const float range = dir.magnitude();
    if (range < 0.1f)
        return true;
    dir.div(range);
    collide::rq_result result;
    return !Level().ObjectSpace.RayPick(from, dir, range, collide::rqtStatic, result, nullptr);
}

static bool set_place(MemorySpace::SObjectParams& place, const Fvector& position)
{
    const auto& graph = ai().level_graph();
    if (!graph.valid_vertex_position(position))
        return false;
    const u32 vertex = graph.vertex_id(position);
    if (!graph.valid_vertex_id(vertex) || _abs(graph.vertex_plane_y(vertex, position.x, position.z) - place.m_position.y) > 4.f)
        return false;
    place.m_level_vertex_id = vertex;
    place.m_position = position;
    return true;
}

// Random numbers that are the same for the same listener and the same 3 m of the place
struct SPlaceRandom
{
    std::minstd_rand generator;
    SPlaceRandom(const CGameObject* listener, const Fvector& position)
        : generator(1 + u32(listener->ID()) * 7919 + u32(iFloor(position.x / 3.f) + 5000) * 613 + u32(iFloor(position.z / 3.f) + 5000) * 3571)
    {
        generator.discard(3);
    }
    float operator()(float from, float to) { return std::uniform_real_distribution<float>(from, to)(generator); }
};

void blur(MemorySpace::SObjectParams& place, const CGameObject* listener, float error)
{
    const Fvector real = place.m_position;
    error = _min(error, listener->Position().distance_to_xz(real) * 0.5f);
    SPlaceRandom random(listener, real);
    for (int i = 0; i < 8; ++i)
    {
        const float angle = random(0.f, PI_MUL_2), distance = random(0.4f, 1.f) * error;
        if (set_place(place, Fvector().set(real.x + _cos(angle) * distance, real.y, real.z + _sin(angle) * distance)))
            return;
    }
}

void blur_shot(MemorySpace::SObjectParams& place, const CGameObject* listener)
{
    const Fvector real = place.m_position, me = listener->Position();
    const float distance = me.distance_to_xz(real);
    const CWeapon* weapon = smart_cast<const CWeapon*>(Actor()->inventory().ActiveItem());
    if (distance < shot_distance(weapon, 60.f) / 3.f)
        return blur(place, listener, 3.f);

    SPlaceRandom random(listener, real);
    for (int i = 0; i < 8; ++i)
    {
        // no further than 25 m, so that a whole camp does not walk to a far shot
        const float angle = atan2f(real.z - me.z, real.x - me.x) + random(-0.15f, 0.15f), step = random(0.5f, 1.f) * _min(distance, 25.f);
        const Fvector position = Fvector().set(me.x + _cos(angle) * step, me.y, me.z + _sin(angle) * step);
        place.m_position.y = me.y;
        if (set_place(place, position))
            return;
        place.m_position = position;
        place.m_level_vertex_id = listener->ai_location().level_vertex_id();
    }
}
} // namespace ai_stealth

// For IGame_Level::SoundEvent_Register. Changes the distance of a sound of the player and tells whether it has one of its own, then its volume does not count
bool ai_player_sound(int type, float& distance)
{
    using namespace ai_stealth;
    if (!g_ai_stealth || !g_actor)
        return false;

    const bool shot = (type & SOUND_TYPE_WEAPON_SHOOTING) == SOUND_TYPE_WEAPON_SHOOTING;
    bool own = false;
    if (g_ai_hear)
    {
        if (shot)
        {
            const CInventoryItem* item = Actor()->inventory().ActiveItem();
            if (!item || smart_cast<const CWeaponMagazined*>(item))
            {
                distance = shot_distance(smart_cast<const CWeapon*>(item), distance);
                own = true;
            }
        }
        else if ((type & SOUND_TYPE_MONSTER_STEP) == SOUND_TYPE_MONSTER_STEP)
        {
            distance = step_distance(Actor());
            own = true;
        }
    }
    distance *= weather(shot);
    return own;
}

// Only under the ground, on the big maps every hill and tree would be a wall
float ai_player_sound_walls(const Fvector& ear, const Fvector& sound)
{
    const char* weather = GamePersistent().Environment().GetWeather().c_str();
    return ai_stealth::on(g_ai_walls) && weather && !strncmp(weather, "indoor", 6) ? ai_stealth::walls(ear, sound) : 1.f;
}
