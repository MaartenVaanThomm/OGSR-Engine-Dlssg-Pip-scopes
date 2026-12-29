#include "stdafx.h"

#include "Rain.h"
#include "igame_persistent.h"
#include "environment.h"

#include "../xr_3da/perlin.h"

#include "render.h"
#include "igame_level.h"
#include "xr_object.h"

#include "../xrGame/ImmersionReplay.h"

CPerlinNoise1D* RainPerlin;

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CEffect_Rain::CEffect_Rain()
{
    state = stIdle;

    snd_Ambient.create("ambient\\rain", st_Effect, sg_Undefined);

    RainPerlin = xr_new<CPerlinNoise1D>(Random.randI(0, 0xFFFF));
    RainPerlin->SetOctaves(2);
    RainPerlin->SetAmplitude(0.66666f);

    p_create();
}

CEffect_Rain::~CEffect_Rain()
{
    xr_delete(RainPerlin);
    snd_Ambient.destroy();

    p_destroy();
}

void CEffect_Rain::Prepare(Fvector2& offset, Fvector3& axis, float W_Velocity, float W_Direction)
{
    // Wind gust, to add variation.
    float Wind_Gust = RainPerlin->GetContinious(Device.fTimeGlobal * 0.3f) * 2.0f;
    // Wind velocity [ 0 ~ 1 ]
    float Wind_Velocity = W_Velocity + Wind_Gust; // g_pGamePersistent->Environment().CurrentEnv->wind_velocity * 0.001f
    clamp(Wind_Velocity, 0.0f, 1.0f);
    // Wind velocity controles the angle
    float pitch = drop_max_angle * Wind_Velocity;
    axis.setHP(W_Direction, pitch - PI_DIV_2);
    // Get distance
    float dist = _sin(pitch) * source_offset;
    float C = PI_DIV_2 - pitch;
    dist /= _sin(C);
    // 0 is North
    float fixNorth = W_Direction - PI_DIV_2;
    // Set offset
    offset.set(dist * _cos(fixNorth), dist * _sin(fixNorth));
}

// Born
void CEffect_Rain::Born(Item& dest, float radius, float speed)
{
    ZoneScoped;

    // Prepare correct angle and distance to hit the player
    Fvector Rain_Axis = {0, -1, 0};
    Fvector2 Rain_Offset;
    float Wind_Direction = -g_pGamePersistent->Environment().CurrentEnv->wind_direction;

    // Wind Velocity [ From 0 ~ 1000 to 0 ~ 1 ]
    float Wind_Velocity = g_pGamePersistent->Environment().CurrentEnv->wind_velocity * 0.001f;
    clamp(Wind_Velocity, 0.0f, 1.0f);
    Prepare(Rain_Offset, Rain_Axis, Wind_Velocity, Wind_Direction);
    // Camera Position
    const Fvector& view = Device.vCameraPosition;

    // Random Position
    float r = radius * 0.5f;
    Fvector2 RandomP = {::Random.randF(-r, r), ::Random.randF(-r, r)};
    // Aim ahead of where the player is facing
    Fvector FinalView = Fvector().mad(view, Device.vCameraDirection, 5.0f);
    // Random direction. Higher angle at lower velocity
    dest.D.random_dir(Rain_Axis, ::Random.randF(-drop_angle, drop_angle) * (1.5f - Wind_Velocity));
    // Set final destination
    dest.P.set(Rain_Offset.x + FinalView.x + RandomP.x, source_offset + view.y, Rain_Offset.y + FinalView.z + RandomP.y);
    // Set speed
    dest.fSpeed = ::Random.randF(drop_speed_min, drop_speed_max) * speed * clampr(Wind_Velocity * 1.5f, 0.5f, 1.0f);
    // Born

    float height = max_distance;
    const BOOL b_hit = RayPick(dest.P, dest.D, height, collide::rqtBoth);
    RenewItem(dest, height, b_hit);
}

BOOL CEffect_Rain::RayPick(const Fvector& s, const Fvector& d, float& range, collide::rq_target tgt)
{
    ZoneScoped;

    collide::rq_result RQ{};
    CObject* E = g_pGameLevel->CurrentViewEntity();
    const BOOL bRes = g_pGameLevel->ObjectSpace.RayPick(s, d, range, tgt, RQ, E);
    if (bRes)
        range = RQ.range;
    return bRes;
}

void CEffect_Rain::RenewItem(Item& dest, float height, BOOL bHit)
{
    dest.uv_set = Random.randI(2);
    if (bHit)
    {
        dest.dwTime_Life = Device.dwTimeGlobal + iFloor(1000.f * height / dest.fSpeed) - Device.dwTimeDelta;
        dest.dwTime_Hit = Device.dwTimeGlobal + iFloor(1000.f * height / dest.fSpeed) - Device.dwTimeDelta;
        dest.Phit.mad(dest.P, dest.D, height);
    }
    else
    {
        dest.dwTime_Life = Device.dwTimeGlobal + iFloor(1000.f * height / dest.fSpeed) - Device.dwTimeDelta;
        dest.dwTime_Hit = Device.dwTimeGlobal + iFloor(2 * 1000.f * height / dest.fSpeed) - Device.dwTimeDelta;
        dest.Phit.set(dest.P);
    }
}

void CEffect_Rain::OnFrame()
{
    if (!g_pGameLevel)
        return;

    ZoneScoped;

    // Parse states
    float rain_density = g_pGamePersistent->Environment().CurrentEnv->rain_density;
    float wind_velocity = g_pGamePersistent->Environment().CurrentEnv->wind_velocity * 0.001f;
    clamp(wind_velocity, 0.0f, 1.0f);
    wind_velocity *= (rain_density > 0.0f ? 1.0f : 0.0f); // Only when raining
    // 50% of the volume is by rain_density and 50% wind_velocity;
    float factor = rain_density * 0.5f + wind_velocity * 0.5f;
    static float hemi_factor = 0.f;

    CObject* E = g_pGameLevel->CurrentViewEntity();
    if (E && E->renderable_ROS())
    {
        const float* hemi_cube = E->renderable_ROS()->get_luminocity_hemi_cube();
        float hemi_val = _max(hemi_cube[0], hemi_cube[1]);
        hemi_val = _max(hemi_val, hemi_cube[2]);
        hemi_val = _max(hemi_val, hemi_cube[3]);
        hemi_val = _max(hemi_val, hemi_cube[5]);

        float f = hemi_val;
        float t = Device.fTimeDelta;
        clamp(t, 0.001f, 1.0f);
        hemi_factor = hemi_factor * (1.0f - t) + f * t;
    }

    switch (state)
    {
    case stIdle:
        if (factor < EPS_L)
        {
            if (snd_Ambient._feedback())
                snd_Ambient.stop();
            return;
        }
        if (snd_Ambient._feedback())
        {
            snd_Ambient.stop();
            return;
        }
        snd_Ambient.play(nullptr, sm_Looped | sm_2D);
        if (snd_Ambient._feedback()) //Simp: в редких случаях такое случается
            snd_Ambient.set_position({});
        snd_Ambient.set_range(source_offset, source_offset * 2.f);
        state = stWorking;
        break;
    case stWorking:
        if (factor < EPS_L)
        {
            snd_Ambient.stop();
            state = stIdle;
            return;
        }
        break;
    }

    // ambient sound
    if (snd_Ambient._feedback())
    {
        snd_Ambient.set_volume(_max(0.1f, factor) * hemi_factor);
    }
}

void CEffect_Rain::Render(CBackend& cmd_list)
{
    if (!g_pGameLevel)
        return;

    m_pRender->Render(cmd_list, *this);
}

void CEffect_Rain::Calculate()
{
    if (!g_pGameLevel)
        return;

    if (!ImmersionReplay::ReferenceActive())
    {
        m_pRender->Calculate(*this);
        return;
    }

    const std::scoped_lock lock{m_refLock};
    if (m_refRandom.Prepare(ImmersionReplay::ReferenceRainGeneration()))
        ResetReference();

    const CRandom before = ::Random;
    m_refOutcome = immersion_sim::RainCall::none;
    {
        const immersion_sim::StreamExchange scope{*m_refRandom.stream, ::Random};
        m_pRender->Calculate(*this);
    }
    LogReference(before == ::Random, immersion_sim::StateDigest(::Random));
}

// Everything a previous run left behind besides the stream: the drops, the splashes and the gust noise.
void CEffect_Rain::ResetReference()
{
    items.clear();
    p_destroy();
    p_create();

    xr_delete(RainPerlin);
    RainPerlin = xr_new<CPerlinNoise1D>(static_cast<int>(immersion_sim::ReferenceRainSeed & 0xFFFFu));
    RainPerlin->SetOctaves(2);
    RainPerlin->SetAmplitude(0.66666f);
    RainPerlin->SkipCrtSeed();
}

// One row per call, wet or dry: who called, from which camera, what the guard did and the state it left.
void CEffect_Rain::LogReference(bool callerKept, u32 caller)
{
    static constexpr const char* outcomes[] = {"none", "duplicate", "dry", "compute"};

    immersion_sim::Digest state;
    for (const Item& item : items)
        state.add(item); // ten floats and three u32, no padding
    u32 splashes = 0;
    for (const Particle* P = particle_active; P; P = P->next, ++splashes)
    {
        state.add(P->mXForm);
        state.add(P->time);
    }

    const Fvector& p = Device.vCameraPosition;
    const Fvector& d = Device.vCameraDirection;
    Msg("immersion_sim: rain gen=%u dev_frame=%u play=%d view=%s call=%s thread=%u fov=%.3f pos=%.4f,%.4f,%.4f dir=%.5f,%.5f,%.5f "
        "drops=%u splashes=%u state=%08x rng=%08x caller=%08x caller_kept=%d",
        m_refRandom.generation, Device.dwFrame, ImmersionReplay::PlayFrameIndex(), m_refPip ? "pip" : "main", outcomes[static_cast<u32>(m_refOutcome)],
        GetCurrentThreadId(), Device.fFOV, p.x, p.y, p.z, d.x, d.y, d.z, static_cast<u32>(items.size()), splashes, state.value,
        immersion_sim::StateDigest(*m_refRandom.stream), caller, callerKept ? 1 : 0);
}

// One row per view from both renderers, also when nothing was emitted: compare these between R4 and native.
void CEffect_Rain::LogReferenceView(const ReferenceView& view, bool pip)
{
    const std::scoped_lock lock{m_refLock};
    immersion_sim::Digest state;
    u32 alive = 0;
    for (const Particle* P = particle_active; P; P = P->next, ++alive)
    {
        state.add(P->mXForm);
        state.add(P->time);
    }
    Msg("immersion_sim: rain_view dev_frame=%u play=%d view=%s streaks=%u streak_set=%08x streak_geom=%08x splashes=%u splash_geom=%08x "
        "aged_alive=%u aged_state=%08x",
        Device.dwFrame, ImmersionReplay::PlayFrameIndex(), pip ? "pip" : "main", view.streaks, view.streakSet.value, view.streakGeom.value,
        view.splashes, view.splashGeom.value, alive, state.value);
}

// startup _new_ particle system
void CEffect_Rain::Hit(Fvector& pos)
{
    if (::Random.randF() > 0.2f)
        return;

    Particle* P = p_allocate();
    if (nullptr == P)
        return;

    const Fsphere& bv_sphere = m_pRender->GetDropBounds();

    P->time = particles_time;
    P->mXForm.rotateY(::Random.randF(PI_MUL_2));
    P->mXForm.translate_over(pos);
    P->mXForm.transform_tiny(P->bounds.P, bv_sphere.P);
    P->bounds.R = bv_sphere.R;
}

// initialize particles pool
void CEffect_Rain::p_create()
{
    // pool
    particle_pool.resize(max_particles);
    for (u32 it = 0; it < particle_pool.size(); it++)
    {
        Particle& P = particle_pool[it];
        P.prev = it ? (&particle_pool[it - 1]) : nullptr;
        P.next = (it < (particle_pool.size() - 1)) ? (&particle_pool[it + 1]) : nullptr;
    }

    // active and idle lists
    particle_active = nullptr;
    particle_idle = &particle_pool.front();
}

// destroy particles pool
void CEffect_Rain::p_destroy()
{
    // active and idle lists
    particle_active = nullptr;
    particle_idle = nullptr;

    // pool
    particle_pool.clear();
}

// _delete_ node from _list_
void CEffect_Rain::p_remove(Particle* P, Particle*& LST)
{
    VERIFY(P);
    Particle* prev = P->prev;
    P->prev = nullptr;
    Particle* next = P->next;
    P->next = nullptr;
    if (prev)
        prev->next = next;
    if (next)
        next->prev = prev;
    if (LST == P)
        LST = next;
}

// insert node at the top of the head
void CEffect_Rain::p_insert(Particle* P, Particle*& LST)
{
    VERIFY(P);
    P->prev = nullptr;
    P->next = LST;
    if (LST)
        LST->prev = P;
    LST = P;
}

// determine size of _list_
int CEffect_Rain::p_size(Particle* P)
{
    if (nullptr == P)
        return 0;
    int cnt = 0;
    while (P)
    {
        P = P->next;
        cnt += 1;
    }
    return cnt;
}

// alloc node
CEffect_Rain::Particle* CEffect_Rain::p_allocate()
{
    Particle* P = particle_idle;
    if (nullptr == P)
        return nullptr;
    p_remove(P, particle_idle);
    p_insert(P, particle_active);
    return P;
}

// xr_free node
void CEffect_Rain::p_free(Particle* P)
{
    p_remove(P, particle_active);
    p_insert(P, particle_idle);
}
