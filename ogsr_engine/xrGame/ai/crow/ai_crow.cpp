////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_crow.cpp
//	Created 	: 13.05.2002
//  Modified 	: 13.05.2002
//	Author		: Dmitriy Iassenev
//	Description : AI Behaviour for monster "Crow"
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "../../physicsshell.h"
#include "ai_crow.h"
#include "../../hudmanager.h"
#include "../../level.h"
#include "../../../Include/xrRender/Kinematics.h"
#include "xrserver_objects_alife_monsters.h"
#include "../../ImmersionReplay.h"
#include "../../../Include/immersion_sim_clock.h"
#include "../../../Include/pip_dlssg_math.h"

#include <algorithm>

namespace
{
// -immersion_reference per-crow stream mixer (FNV-1a plus splitmix64 avalanche, same style as
// HOM.cpp and SkeletonRigid.cpp): equal (seed, counter) inputs give equal outputs on every run.
constexpr u64 crow_ref_mix(u64 h, u64 w)
{
    h ^= w;
    h *= 1099511628211ull;
    return h;
}
constexpr u64 crow_ref_avalanche(u64 z)
{
    z += 0x9e3779b97f4a7c15ull;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}
// Stable 32-bit stream seed from the crow network ID (never a pointer). Distinct tags keep the
// sim and fx streams independent.
u32 crow_ref_seed_for(u16 id, u32 tag)
{
    u64 h = 1469598103934665603ull;
    h = crow_ref_mix(h, immersion_sim::Seed);
    h = crow_ref_mix(h, tag);
    h = crow_ref_mix(h, id);
    return static_cast<u32>(crow_ref_avalanche(h) >> 32);
}
constexpr u32 crow_ref_sim_tag = 0xC20u;
constexpr u32 crow_ref_fx_tag = 0xCF0u;
u32 crow_ref_next(u32 seed, u32 calls)
{
    u64 h = 1469598103934665603ull;
    h = crow_ref_mix(h, seed);
    h = crow_ref_mix(h, calls);
    return static_cast<u32>(crow_ref_avalanche(h) >> 32);
}

// -r5_crow. Normally a crow flies from whichever renderable_Render reaches it
// first, or from its scheduled update when none does, so what each renderer
// admits changes where the crow is. Under this switch one step per device frame
// flies every living crow instead. Claude Sonnet 5.6 (claude-sonnet-5-6).
xr_vector<CAI_Crow*> r5_crows; // spawned crows; main thread only

bool r5_crow_active()
{
    static const bool asked = pipdlssg::PipHasCommandToken(Core.Params, "-r5_crow") &&
        pipdlssg::PipHasCommandToken(Core.Params, "-r5_sfresh");
    return asked && ImmersionReplay::ReferenceActive();
}
} // namespace

bool CAI_Crow::r5_step_owned()
{
    return r5_crow_active() && (st_current == eFlyIdle || st_current == eFlyUp) && g_Alive();
}

void CAI_Crow::r5_step(float dt)
{
    if (getDestroy() || !r5_step_owned() || o_workload_frame == Device.dwFrame)
        return;
    UpdateWorkload(dt);
    // Keep the spatial database on the new position now: otherwise it moves in
    // UpdateCL, which only runs for crows that something rendered.
    if (spatial.node_ptr)
        spatial_move();
}

void R5CrowStep()
{
    static bool announced = false;
    if (!announced)
    {
        announced = true;
        if (pipdlssg::PipHasCommandToken(Core.Params, "-r5_crow"))
            Msg("R5CROW armed=%d sfresh=%d reference=%d", r5_crow_active() ? 1 : 0,
                pipdlssg::PipHasCommandToken(Core.Params, "-r5_sfresh") ? 1 : 0, ImmersionReplay::ReferenceActive() ? 1 : 0);
    }
    const float dt = Device.fTimeDelta;
    if (!r5_crow_active() || dt <= EPS_S)
        return;

    std::sort(r5_crows.begin(), r5_crows.end(), [](const CAI_Crow* a, const CAI_Crow* b) { return a->ID() < b->ID(); });
    static u32 steps = 0; // every step of this launch, including those before playback
    ++steps;
    const int play = ImmersionReplay::PlayFrameIndex();
    const bool all = play == 0 || play == 59 || play == 66 || play == 73 || play == 150;
    u32 count = 0;
    u64 hash = 1469598103934665603ull;
    for (CAI_Crow* crow : r5_crows)
    {
        const u32 before = crow->o_workload_frame;
        crow->r5_step(dt);
        if (before == crow->o_workload_frame)
            continue;
        ++count;
        const Fvector& p = crow->Position();
        u32 bits[3];
        std::memcpy(bits, &p, sizeof(bits));
        for (const u32 word : {u32(crow->ID()), bits[0], bits[1], bits[2]})
            hash = crow_ref_mix(hash, word);
        if (play >= 0 && (all || crow->ID() == 684))
            Msg("R5CROW crow play=%d frame=%u id=%u pos=%.4f,%.4f,%.4f", play, Device.dwFrame, u32(crow->ID()), p.x, p.y, p.z);
    }
    if (play >= 0)
        Msg("R5CROW step play=%d frame=%u dt=%.5f steps=%u n=%u h=%016llx", play, Device.dwFrame, dt, steps, count, hash);
}

void CAI_Crow::crow_ref_seed(u16 id)
{
    m_crow_ref_sim_seed = crow_ref_seed_for(id, crow_ref_sim_tag);
    m_crow_ref_sim_calls = 0;
    m_crow_ref_fx_seed = crow_ref_seed_for(id, crow_ref_fx_tag);
    m_crow_ref_fx_calls = 0;
}

u32 CAI_Crow::crow_ref_draw(u32& calls, u32 seed) { return crow_ref_next(seed, calls++); }

int CAI_Crow::crow_ref_randI(u32& calls, u32 seed, int mn, int mx)
{
    if (mx <= mn)
        return mn;
    return mn + static_cast<int>(crow_ref_draw(calls, seed) % static_cast<u32>(mx - mn));
}

float CAI_Crow::crow_ref_randF(u32& calls, u32 seed)
{
    return static_cast<float>(crow_ref_draw(calls, seed)) / 4294967295.0f;
}

float CAI_Crow::crow_ref_randF(u32& calls, u32 seed, float mn, float mx) { return mn + crow_ref_randF(calls, seed) * (mx - mn); }

const MotionID& CAI_Crow::crow_anim_pick(SAnim& anims)
{
    if (ImmersionReplay::ReferenceActive())
        return anims.m_Animations[crow_ref_randI(m_crow_ref_fx_calls, m_crow_ref_fx_seed, 0, (int)anims.m_Animations.size())];
    return anims.GetRandom();
}

ref_sound& CAI_Crow::crow_sound_pick(SSound& sounds)
{
    if (ImmersionReplay::ReferenceActive())
        return sounds.m_Sounds[crow_ref_randI(m_crow_ref_fx_calls, m_crow_ref_fx_seed, 0, (int)sounds.m_Sounds.size())];
    return sounds.GetRandom();
}

void CAI_Crow::SAnim::Load(IKinematicsAnimated* visual, LPCSTR prefix)
{
    const MotionID& M = visual->ID_Cycle_Safe(prefix);
    if (M)
        m_Animations.push_back(M);
    for (int i = 0; (i < MAX_ANIM_COUNT) && (m_Animations.size() < MAX_ANIM_COUNT); ++i)
    {
        string128 sh_anim;
        sprintf_s(sh_anim, "%s_%d", prefix, i);
        const MotionID& M = visual->ID_Cycle_Safe(sh_anim);
        if (M)
            m_Animations.push_back(M);
    }
    R_ASSERT(m_Animations.size());
}

void CAI_Crow::SSound::Load(LPCSTR prefix)
{
    string_path fn;
    if (FS.exist(fn, "$game_sounds$", prefix, ".ogg"))
    {
        m_Sounds.push_back(ref_sound());
        ::Sound->create(m_Sounds.back(), prefix, st_Effect, sg_SourceType);
    }
    for (int i = 0; (i < MAX_SND_COUNT) && (m_Sounds.size() < MAX_SND_COUNT); ++i)
    {
        string64 name;
        sprintf_s(name, "%s_%d", prefix, i);
        if (FS.exist(fn, "$game_sounds$", name, ".ogg"))
        {
            m_Sounds.push_back(ref_sound());
            ::Sound->create(m_Sounds.back(), name, st_Effect, sg_SourceType);
        }
    }
    R_ASSERT(m_Sounds.size());
}

void CAI_Crow::SSound::SetPosition(const Fvector& pos)
{
    for (int i = 0; i < (int)m_Sounds.size(); ++i)
        if (m_Sounds[i]._feedback())
            m_Sounds[i].set_position(pos);
}

void CAI_Crow::SSound::Unload()
{
    for (int i = 0; i < (int)m_Sounds.size(); ++i)
        ::Sound->destroy(m_Sounds[i]);
}

void cb_OnHitEndPlaying(CBlend* B) { ((CAI_Crow*)B->CallbackParam)->OnHitEndPlaying(B); }

void CAI_Crow::OnHitEndPlaying(CBlend* /**B/**/) { bPlayDeathIdle = true; }

CAI_Crow::CAI_Crow() { init(); }

CAI_Crow::~CAI_Crow()
{
    // removing all data no more being neded
    m_Sounds.m_idle.Unload();
}

void CAI_Crow::init()
{
    st_current = eUndef;
    st_target = eFlyIdle;
    // Reference mode draws nothing from the shared generator here (the network ID is not known
    // yet); net_Spawn re-derives the goal deterministically from the ID-seeded sim stream.
    if (ImmersionReplay::ReferenceActive())
        vGoalDir.set(0, 0, 0);
    else
        vGoalDir.set(10.0f * (Random.randF() - Random.randF()), 10.0f * (Random.randF() - Random.randF()), 10.0f * (Random.randF() - Random.randF()));
    vCurrentDir.set(0, 0, 1);
    vHPB.set(0, 0, 0);
    fDHeading = 0;
    fGoalChangeDelta = 10.f;
    fGoalChangeTime = 0.f;
    fSpeed = 5.f;
    fASpeed = 0.2f;
    fMinHeight = 40.f;
    vVarGoal.set(10.f, 10.f, 100.f);
    fIdleSoundDelta = 10.f;
    fIdleSoundTime = fIdleSoundDelta;
    bPlayDeathIdle = false;
}

void CAI_Crow::Load(LPCSTR section)
{
    inherited::Load(section);
    //////////////////////////////////////////////////////////////////////////
    ISpatial* self = smart_cast<ISpatial*>(this);
    if (self)
    {
        self->spatial.type &= ~STYPE_VISIBLEFORAI;
        self->spatial.type &= ~STYPE_REACTTOSOUND;
    }
    //////////////////////////////////////////////////////////////////////////

    // sounds
    m_Sounds.m_idle.Load("monsters\\crow\\idle");
    // play defaut

    fSpeed = pSettings->r_float(section, "speed");
    fASpeed = pSettings->r_float(section, "angular_speed");
    fGoalChangeDelta = pSettings->r_float(section, "goal_change_delta");
    fMinHeight = pSettings->r_float(section, "min_height");
    vVarGoal = pSettings->r_fvector3(section, "goal_variability");
    fIdleSoundDelta = pSettings->r_float(section, "idle_sound_delta");
    // Reference mode draws nothing from the shared generator here; net_Spawn sets the same
    // formula deterministically from the ID-seeded sim stream once the ID is known.
    fIdleSoundTime = ImmersionReplay::ReferenceActive() ? fIdleSoundDelta : fIdleSoundDelta + fIdleSoundDelta * Random.randF(-.5f, .5f);
}

BOOL CAI_Crow::net_Spawn(CSE_Abstract* DC)
{
    BOOL R = inherited::net_Spawn(DC);
    // Reference mode: the ID is valid from here on. Seed the per-crow streams and re-derive the
    // values init()/Load() left neutral, in the same draw order and ranges the live path uses
    // (six goal draws, then the idle-time draw), so the first scheduled frame is deterministic.
    if (ImmersionReplay::ReferenceActive())
    {
        crow_ref_seed(ID());
        vGoalDir.set(10.0f * (crow_ref_randF(m_crow_ref_sim_calls, m_crow_ref_sim_seed) - crow_ref_randF(m_crow_ref_sim_calls, m_crow_ref_sim_seed)),
            10.0f * (crow_ref_randF(m_crow_ref_sim_calls, m_crow_ref_sim_seed) - crow_ref_randF(m_crow_ref_sim_calls, m_crow_ref_sim_seed)),
            10.0f * (crow_ref_randF(m_crow_ref_sim_calls, m_crow_ref_sim_seed) - crow_ref_randF(m_crow_ref_sim_calls, m_crow_ref_sim_seed)));
        fIdleSoundTime = fIdleSoundDelta + fIdleSoundDelta * crow_ref_randF(m_crow_ref_sim_calls, m_crow_ref_sim_seed, -.5f, .5f);
        // vOldPosition is otherwise first written by state_Flying; pin it to the spawn position
        // so the opening FlyIdle/FlyUp choice below does not read uninitialized memory.
        vOldPosition.set(Position());
    }
    setVisible(TRUE);
    setEnabled(TRUE);

    // animations
    IKinematicsAnimated* M = smart_cast<IKinematicsAnimated*>(Visual());
    R_ASSERT(M);
    m_Anims.m_death.Load(M, "norm_death");
    m_Anims.m_death_dead.Load(M, "norm_death_dead");
    m_Anims.m_death_idle.Load(M, "norm_death_idle");
    m_Anims.m_fly.Load(M, "norm_fly_fwd");
    m_Anims.m_idle.Load(M, "norm_idle");

    // Crow fixes by Sin! (Gunslinger mod)  --#SM+#--
    // [bug] баг - кто-то забыл проинициализировать, из-за чего при неудачном стечении обстоятельств вороны вне сектора обзора не летают... Исправим.
    o_workload_frame = 0;
    o_workload_rframe = 0;

    // без этого уже сбитые вороны "воскресают" при перезагрузке игры и начинают вести себя некорректно (начинают летать, при попадании не падают на землю) --#SM+#--
    if (GetfHealth() > 0)
    {
        st_current = ECrowStates::eFlyIdle;
        st_target = ECrowStates::eFlyIdle;

        // disable UpdateCL, enable only on HIT
        processing_deactivate();
    }
    else
    {
        st_current = ECrowStates::eDeathFall;
        st_target = ECrowStates::eDeathDead;

        // turn on physic
        processing_activate();
        CreateSkeleton();
    }

    renderable.visual->ignore_optimization = true;

    if (R)
        r5_crows.push_back(this);

    return R;
}

void CAI_Crow::net_Destroy()
{
    std::erase(r5_crows, this);

    inherited::net_Destroy();

    m_Anims.m_death.m_Animations.clear();
    m_Anims.m_death_dead.m_Animations.clear();
    m_Anims.m_death_idle.m_Animations.clear();
    m_Anims.m_fly.m_Animations.clear();
    m_Anims.m_idle.m_Animations.clear();
}

// crow update
void CAI_Crow::switch2_FlyUp() { smart_cast<IKinematicsAnimated*>(Visual())->PlayCycle(crow_anim_pick(m_Anims.m_fly)); }
void CAI_Crow::switch2_FlyIdle() { smart_cast<IKinematicsAnimated*>(Visual())->PlayCycle(crow_anim_pick(m_Anims.m_idle)); }
void CAI_Crow::switch2_DeathDead()
{
    // AI need to pickup this
    ISpatial* self = smart_cast<ISpatial*>(this);
    if (self)
        self->spatial.type |= STYPE_VISIBLEFORAI;
    //
    smart_cast<IKinematicsAnimated*>(Visual())->PlayCycle(crow_anim_pick(m_Anims.m_death_dead));
}
void CAI_Crow::switch2_DeathFall()
{
    Fvector V;
    V.mul(XFORM().k, fSpeed);
    //	m_PhysicMovementControl->SetVelocity(V);
    smart_cast<IKinematicsAnimated*>(Visual())->PlayCycle(crow_anim_pick(m_Anims.m_death), TRUE, cb_OnHitEndPlaying, this);
}

void CAI_Crow::state_Flying(float fdt)
{
    // Update position and orientation of the planes
    float fAT = fASpeed * fdt;
    Fvector& vDirection = XFORM().k;

    // Tweak orientation based on last position and goal
    Fvector vOffset;
    vOffset.sub(vGoalDir, Position());

    // First, tweak the pitch
    if (vOffset.y > 1.0)
    { // We're too low
        vHPB.y += fAT;
        if (vHPB.y > 0.8f)
            vHPB.y = 0.8f;
    }
    else if (vOffset.y < -1.0)
    { // We're too high
        vHPB.y -= fAT;
        if (vHPB.y < -0.8f)
            vHPB.y = -0.8f;
    }
    else // Add damping
        vHPB.y *= 0.95f;

    // Now figure out yaw changes
    vOffset.y = 0.0f;
    vDirection.y = 0.0f;

    vDirection.normalize();
    vOffset.normalize();

    float fDot = vDirection.dotproduct(vOffset);
    fDot = (1.0f - fDot) / 2.0f * fAT * 10.0f;

    vOffset.crossproduct(vOffset, vDirection);

    if (vOffset.y > 0.01f)
        fDHeading = (fDHeading * 9.0f + fDot) * 0.1f;
    else if (vOffset.y < 0.01f)
        fDHeading = (fDHeading * 9.0f - fDot) * 0.1f;

    vHPB.x += fDHeading;
    vHPB.z = -fDHeading * 9.0f;

    // Update position
    vOldPosition.set(Position());
    XFORM().setHPB(vHPB.x, vHPB.y, vHPB.z);
    Position().mad(vOldPosition, vDirection, fSpeed * fdt);
}

static Fvector vV = {0, 0, 0};
void CAI_Crow::state_DeathFall()
{
    Fvector tAcceleration;
    tAcceleration.set(0, -10.f, 0);
    if (m_pPhysicsShell)
    {
        Fvector velocity;
        m_pPhysicsShell->get_LinearVel(velocity);
        if (velocity.y > -0.001f)
            st_target = eDeathDead;
    }
    if (bPlayDeathIdle)
    {
        smart_cast<IKinematicsAnimated*>(Visual())->PlayCycle(crow_anim_pick(m_Anims.m_death_idle));
        bPlayDeathIdle = false;
    }
}

void CAI_Crow::Die(CObject* who)
{
    inherited::Die(who);
    processing_activate(); // enable UpdateCL for dead crows - especially for physics support
                           // and do it especially before Creating physics shell or it definitely throws processing enable/disable calls: underflow
    CreateSkeleton();
};
void CAI_Crow::UpdateWorkload(float fdt)
{
    if (o_workload_frame == Device.dwFrame)
        return;
    o_workload_frame = Device.dwFrame;
    switch (st_current)
    {
    case eFlyIdle:
    case eFlyUp: state_Flying(fdt); break;
    case eDeathFall: state_DeathFall(); break;
    }
}
void CAI_Crow::UpdateCL()
{
    inherited::UpdateCL();
    if (m_pPhysicsShell)
    {
        m_pPhysicsShell->Update();
        XFORM().set(m_pPhysicsShell->mXFORM);
    }
}
void CAI_Crow::renderable_Render(u32 context_id, IRenderable* root)
{
    if (o_workload_rframe != Device.dwFrame && !r5_step_owned())
    {
        // CAI_Crow::renderable_Render вызывается только для ВИДИМЫХ В ЭТОМ КАДРЕ объектов --#SM+#--
        // из-за этого вороны, видимые в мире, но не видимые в зуме, замедляются - fDeltaTime для кадров линзы не учитывается
        UpdateWorkload(Device.fTimeDelta * (Device.dwFrame - o_workload_frame));
        o_workload_rframe = Device.dwFrame;
    }

    inherited::renderable_Render(context_id, root);
}
void CAI_Crow::shedule_Update(u32 DT)
{
    float fDT = float(DT) / 1000.F;
    spatial.type &= ~STYPE_VISIBLEFORAI;

    inherited::shedule_Update(DT);

    if (st_target != st_current)
    {
        switch (st_target)
        {
        case eFlyUp: switch2_FlyUp(); break;
        case eFlyIdle: switch2_FlyIdle(); break;
        case eDeathFall: switch2_DeathFall(); break;
        case eDeathDead: switch2_DeathDead(); break;
        }
        st_current = st_target;
    }

    switch (st_current)
    {
    case eFlyIdle:
        if (Position().y > vOldPosition.y)
            st_target = eFlyUp;
        break;
    case eFlyUp:
        if (Position().y <= vOldPosition.y)
            st_target = eFlyIdle;
        break;
    case eDeathFall: state_DeathFall(); break;
    }
    if ((eDeathFall != st_current) && (eDeathDead != st_current))
    {
        // Reference mode draws from the ID-seeded per-crow sim stream (same order and ranges
        // the live path uses); otherwise the shared generator is used exactly as before.
        const bool ref = ImmersionReplay::ReferenceActive();
        auto refF = [this](float mn, float mx) { return crow_ref_randF(m_crow_ref_sim_calls, m_crow_ref_sim_seed, mn, mx); };
        // At random times, change the direction (goal) of the plane
        if (fGoalChangeTime <= 0)
        {
            fGoalChangeTime += fGoalChangeDelta + fGoalChangeDelta * (ref ? refF(-0.5f, 0.5f) : Random.randF(-0.5f, 0.5f));
            Fvector vP;
            vP.set(Device.vCameraPosition.x, Device.vCameraPosition.y + fMinHeight, Device.vCameraPosition.z);
            vGoalDir.x = vP.x + vVarGoal.x * (ref ? refF(-0.5f, 0.5f) : Random.randF(-0.5f, 0.5f));
            vGoalDir.y = vP.y + vVarGoal.y * (ref ? refF(-0.5f, 0.5f) : Random.randF(-0.5f, 0.5f));
            vGoalDir.z = vP.z + vVarGoal.z * (ref ? refF(-0.5f, 0.5f) : Random.randF(-0.5f, 0.5f));
        }
        fGoalChangeTime -= fDT;
        // sounds
        if (fIdleSoundTime <= 0)
        {
            fIdleSoundTime = fIdleSoundDelta + fIdleSoundDelta * (ref ? refF(-0.5f, 0.5f) : Random.randF(-0.5f, 0.5f));
            // if (st_current==eFlyIdle)
            ::Sound->play_at_pos(crow_sound_pick(m_Sounds.m_idle), H_Root(), Position());
        }
        fIdleSoundTime -= fDT;
    }
    m_Sounds.m_idle.SetPosition(Position());

    // work
    if (r5_step_owned() || o_workload_rframe >= (Device.dwFrame - 2)) //--#SM+#--
        ;
    else
        UpdateWorkload(fDT);
}

void CAI_Crow::net_Export(CSE_Abstract* E)
{
    R_ASSERT(Local());

    CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(E);
    creature->fHealth = GetfHealth();
    creature->timestamp = Level().timeServer();
    creature->flags = 0;
    creature->o_Position = Position();
    float yaw, pitch, bank;
    XFORM().getHPB(yaw, pitch, bank);
    creature->o_model = yaw;
    creature->o_torso.yaw = yaw;
    creature->o_torso.pitch = pitch;
    creature->o_torso.roll = 0;
    creature->s_team = u8(g_Team());
    creature->s_squad = u8(g_Squad());
    creature->s_group = u8(g_Group());
}

//---------------------------------------------------------------------
void CAI_Crow::HitSignal(float /**HitAmount/**/, Fvector& /**local_dir/**/, CObject* who, s16 /**element/**/)
{
    SetfHealth(0);
    if (eDeathDead != st_current)
    {
        st_target = eDeathFall;
    }
    else
        smart_cast<IKinematicsAnimated*>(Visual())->PlayCycle(crow_anim_pick(m_Anims.m_death_dead));
}

void CAI_Crow::CreateSkeleton()
{
    m_pPhysicsShell = P_build_SimpleShell(this, 0.3f, false);
    m_pPhysicsShell->SetMaterial(smart_cast<IKinematics*>(Visual())->LL_GetData(smart_cast<IKinematics*>(Visual())->LL_GetBoneRoot()).game_mtl_idx);
}

void CAI_Crow::Hit(SHit* pHDS)
{
    SHit HDS = *pHDS;
    HDS.impulse /= 100.f;
    inherited::Hit(&HDS);
}

BOOL CAI_Crow::UsedAI_Locations() { return (FALSE); }

void CAI_Crow::create_physic_shell()
{
    // do not delete!!!
}
