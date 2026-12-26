//----------------------------------------------------
// file: PSObject.cpp
//----------------------------------------------------
#include "stdafx.h"

#include "ParticlesObject.h"
#include "../Include/xrRender/RenderVisual.h"
#include "../Include/xrRender/ParticleCustom.h"
#include "..\xr_3da\render.h"
#include "..\xr_3da\IGame_Persistent.h"
#include "ImmersionReplay.h"
#include "../Include/immersion_sim_clock.h"
#include <cstring>

namespace
{
// FNV-1a mix plus splitmix64 avalanche, same mixer family as the crow/IK/skeleton/HOM
// reference paths: equal stable inputs give equal seeds on every run.
u64 particle_ref_mix(u64 h, u64 w)
{
    h ^= w;
    h *= 1099511628211ull;
    return h;
}

u64 particle_ref_avalanche(u64 z)
{
    z += 0x9e3779b97f4a7c15ull;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

// Stable per-frame particle seed: effect-name bytes (never a pointer), the last known
// spawn/attach translation, the fixed frame and sim time, mixed with immersion_sim::Seed.
// Per-frame reseeding keeps the stream independent of history and of which worker thread
// runs the step, so repeated reference runs draw identically whatever the pool schedule is.
u32 particle_reference_seed(const char* name, u32 name_len, const Fvector& spawn, u32 frame, u32 sim_ms)
{
    u64 h = 1469598103934665603ull;
    for (u32 i = 0; i < name_len; ++i)
        h = particle_ref_mix(h, static_cast<u64>(static_cast<u8>(name[i])));
    h = particle_ref_mix(h, name_len);
    u32 bits[3];
    static_assert(sizeof(bits) == sizeof(spawn), "Fvector is three floats");
    std::memcpy(bits, &spawn.x, sizeof(bits));
    h = particle_ref_mix(h, (static_cast<u64>(bits[1]) << 32) | bits[0]);
    h = particle_ref_mix(h, bits[2]);
    h = particle_ref_mix(h, frame);
    h = particle_ref_mix(h, sim_ms);
    h = particle_ref_mix(h, immersion_sim::Seed);
    return static_cast<u32>(particle_ref_avalanche(h) >> 32);
}

// -immersion_reference only: PAPI draws (drand48 maps to ::Random.randF in psystem.h) and the
// particle birth callback (CParticleEffect::OnEffectParticleBirth) all consume the calling
// thread's thread-local ::Random, but PerformFrame runs on MT_PARTICLES pool workers
// (r2_R_calculate fans every batch through particles_pool even with r_mt_particles off),
// whose generators are seeded from OS entropy per thread and whose batch-to-worker assignment
// varies with timing. The guard swaps the calling thread's generator for the stable stream
// above for the duration of IParticleCustom::OnFrame and restores it after, so a particle
// step neither perturbs nor reads any thread's shared stream. Without the reference flag the
// constructor does nothing and the default stream is untouched.
class CParticleReferenceRng
{
public:
    explicit CParticleReferenceRng(u32 seed) : m_active(ImmersionReplay::ReferenceActive())
    {
        if (m_active)
        {
            m_saved = xr_new<CRandom>(Random);
            Random.seed(seed);
        }
    }
    ~CParticleReferenceRng()
    {
        if (m_active)
        {
            Random = *m_saved;
            xr_delete(m_saved);
        }
    }

private:
    CParticleReferenceRng(const CParticleReferenceRng&) = delete;
    CParticleReferenceRng& operator=(const CParticleReferenceRng&) = delete;

    const bool m_active;
    CRandom* m_saved = nullptr;
};
} // namespace

CParticlesObject::CParticlesObject(LPCSTR p_name, BOOL bAutoRemove, bool destroy_on_game_load) : inherited(destroy_on_game_load)
{
    Init(p_name, IRender_Sector::INVALID_SECTOR_ID, bAutoRemove);
}

void CParticlesObject::Init(LPCSTR p_name, IRender_Sector::sector_id_t sector_id, BOOL bAutoRemove)
{
    m_bLooped = false;
    m_bAutoRemove = bAutoRemove;
    // Reference-mode seed input; never read on the live path.
    m_refSpawnPos.set(0.f, 0.f, 0.f);

    // create visual
    renderable.visual = Render->model_CreateParticles(p_name);
    VERIFY(renderable.visual);
    IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
    VERIFY(V);
    const float time_limit = V->GetTimeLimit();

    if (time_limit > 0.f)
    {
        m_iLifeTime = iFloor(time_limit * 1000.f);
    }
    else
    {
        if (bAutoRemove)
        {
            R_ASSERT3(!m_bAutoRemove, "Can't set auto-remove flag for looped particle system.", p_name);
        }
        else
        {
            m_iLifeTime = 0;
            m_bLooped = true;
        }
    }

    // spatial
    spatial.type = 0;
    spatial.sector_id = sector_id;

    // sheduled
    shedule.t_min = 20;
    shedule.t_max = 50;
    shedule_register();

    static std::atomic<u32> created{0};
    m_order = created.fetch_add(1, std::memory_order_relaxed);
    dwLastTime = Device.dwTimeGlobal;
}

//----------------------------------------------------
CParticlesObject::~CParticlesObject()
{
    //	we do not need this since CPS_Instance does it
    //	shedule_unregister(true);
}

void CParticlesObject::UpdateSpatial()
{
    // spatial	(+ workaround occasional bug inside particle-system)
    if (_valid(renderable.visual->getVisData().sphere))
    {
        Fvector P;
        float R;
        renderable.xform.transform_tiny(P, renderable.visual->getVisData().sphere.P);
        R = renderable.visual->getVisData().sphere.R;
        if (0 == spatial.type)
        {
            // First 'valid' update - register
            spatial.type = STYPE_RENDERABLE;
            spatial.sphere.set(P, R);
            spatial_register();
        }
        else
        {
            BOOL bMove = FALSE;
            if (!P.similar(spatial.sphere.P, EPS_L * 10.f))
                bMove = TRUE;
            if (!fsimilar(R, spatial.sphere.R, 0.15f))
                bMove = TRUE;
            if (bMove)
            {
                spatial.sphere.set(P, R);
                spatial_move();
            }
        }
    }
}

const shared_str CParticlesObject::Name()
{
    IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
    VERIFY(V);
    return (V) ? V->Name() : "";
}

//----------------------------------------------------
void CParticlesObject::Play(bool hudMode)
{
    dwLastTime = Device.dwTimeGlobal - 33ul;
    market = Device.dwFrame - 1;
    m_refSpawnPos.set(renderable.xform.c);

    IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
    VERIFY(V);
    V->SetHudMode(hudMode);
    V->Play();

    DoWork();
}

void CParticlesObject::play_at_pos(const Fvector& pos, BOOL xform)
{
    dwLastTime = Device.dwTimeGlobal - 33ul;
    market = Device.dwFrame - 1;
    m_refSpawnPos.set(pos);

    Fmatrix m;
    m.translate(pos);

    IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
    VERIFY(V);
    V->UpdateParent(m, {}, xform);
    V->Play();

    DoWork();
}

void CParticlesObject::Stop(BOOL bDefferedStop)
{
    IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
    VERIFY(V);
    V->Stop(bDefferedStop);
}

void CParticlesObject::shedule_Update(u32 _dt)
{
    inherited::shedule_Update(_dt);

    // Reference mode: the staleness slack below draws the scheduler thread's ::Random in the
    // live path; use the same stable per-frame seed instead (same [30, 30 + 60) window the
    // live 30 + Random.randI(60) uses), so scheduling neither perturbs nor reads shared RNG.
    u32 slack = 0;
    if (ImmersionReplay::ReferenceActive())
    {
        const shared_str effect_name = Name();
        const char* name = effect_name.c_str() ? effect_name.c_str() : "";
        slack = particle_reference_seed(name, effect_name.size(), m_refSpawnPos, ImmersionReplay::ReferenceTick(), Device.dwTimeGlobal) % 60;
    }
    else
    {
        slack = static_cast<u32>(Random.randI(60));
    }
    // Reference mode: StepReferenceParticles steps every system; the scheduler's timing is renderer dependent.
    if (!ImmersionReplay::ReferenceActive() && market < Device.dwFrame - (30 + slack)) // если не рендерили на прошлом кадре - ГГ не видит
    {
        DoWork();
    }
}

void CParticlesObject::DoWork()
{
    // Update
    if (m_bDead)
        return;

    if (market != Device.dwFrame)
    {
        market = Device.dwFrame;

        ZoneScoped;

        const u32 dt = Device.dwTimeGlobal - dwLastTime;
        if (dt)
        {
            IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
            VERIFY(V);
            // Reference mode only: isolate this step from worker-thread entropy (see above).
            const bool reference = ImmersionReplay::ReferenceActive();
            const shared_str effect_name = reference ? V->Name() : shared_str();
            const char* name = effect_name.c_str() ? effect_name.c_str() : "";
            const CParticleReferenceRng ref_rng(
                reference ? particle_reference_seed(name, effect_name.size(), m_refSpawnPos, ImmersionReplay::ReferenceTick(), Device.dwTimeGlobal) : 0u);
            V->OnFrame(dt);

            dwLastTime = Device.dwTimeGlobal;
        }

        UpdateSpatial();
    }
}

void CParticlesObject::PerformFrame()
{
    // Reference mode: render visibility does not decide when a system steps.
    if (!ImmersionReplay::ReferenceActive())
        DoWork();
}

void ImmersionReplay::StepReferenceParticles()
{
    if (!ReferenceActive() || !g_pGamePersistent)
        return;
    auto& live = g_pGamePersistent->ps_active;
    static xr_vector<std::pair<u32, CPS_Instance*>> order;
    order.clear();
    for (CPS_Instance* instance : live)
        if (auto* particles = dynamic_cast<CParticlesObject*>(instance))
            order.emplace_back(particles->Order(), instance);
    std::sort(order.begin(), order.end()); // the set itself is ordered by address
    for (const auto& [id, instance] : order)
        if (live.count(instance)) // a step may destroy another system
            static_cast<CParticlesObject*>(instance)->DoWork();
}

void CParticlesObject::SetXFORM(const Fmatrix& m)
{
    IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
    VERIFY(V);
    V->UpdateParent(m, {}, TRUE);
    renderable.xform.set(m);
    m_refSpawnPos.set(m.c);
    UpdateSpatial();
}

void CParticlesObject::UpdateParent(const Fmatrix& m, const Fvector& vel)
{
    IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
    VERIFY(V);
    V->UpdateParent(m, vel, FALSE);
    m_refSpawnPos.set(m.c);
    UpdateSpatial();
}

Fvector& CParticlesObject::Position() { return renderable.visual->getVisData().sphere.P; }

float CParticlesObject::shedule_Scale() { return Device.vCameraPosition.distance_to(Position()) / 200.f; }

void CParticlesObject::renderable_Render(u32 context_id, IRenderable* root)
{
    R_ASSERT(renderable.visual);

    ::Render->add_Visual(context_id, root, renderable.visual, renderable.xform);
}

bool CParticlesObject::IsAutoRemove()
{
    if (m_bAutoRemove)
        return true;
    else
        return false;
}
void CParticlesObject::SetAutoRemove(bool auto_remove)
{
    VERIFY(!IsLooped());
    m_bAutoRemove = auto_remove;
}

//играются ли партиклы, отличается от PSI_Alive, тем что после
//остановки Stop партиклы могут еще доигрывать анимацию IsPlaying = true
bool CParticlesObject::IsPlaying()
{
    IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
    VERIFY(V);
    return !!V->IsPlaying();
}
