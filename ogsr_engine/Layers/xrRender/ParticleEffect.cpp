#include "stdafx.h"

#include "ParticleEffect.h"
#include <xmmintrin.h>

#include "HUDInitializer.h"

using namespace PAPI;
using namespace PS;

static void ApplyTexgen(CBackend& cmd_list, const Fmatrix& mVP)
{
    Fmatrix mTexgen;

    constexpr Fmatrix mTexelAdjust = {0.5f, 0.0f, 0.0f, 0.0f, 0.0f, -0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.5f, 0.5f, 0.0f, 1.0f};

    mTexgen.mul(mTexelAdjust, mVP);
    cmd_list.set_c("mVPTexgen", mTexgen);
}

void PS::OnEffectParticleBirth(void* owner, u32, PAPI::Particle& m, u32)
{
    const CParticleEffect* PE = static_cast<CParticleEffect*>(owner);
    VERIFY(PE);
    const CPEDef* PED = PE->GetDefinition();
    if (PED)
    {
        if (PED->m_Flags.is(CPEDef::dfRandomFrame))
            m.frame = (u16)iFloor(Random.randI(PED->m_Frame.m_iFrameCount) * 255.f);
        if (PED->m_Flags.is(CPEDef::dfAnimated) && PED->m_Flags.is(CPEDef::dfRandomPlayback) && Random.randI(2))
            m.flags.set(Particle::ANIMATE_CCW, TRUE);
    }
}

void PS::OnEffectParticleDead(void*, u32, PAPI::Particle&, u32)
{
    //	CPEDef* PE = static_cast<CPEDef*>(owner);
}

//------------------------------------------------------------------------------
// class CParticleEffect
//------------------------------------------------------------------------------
CParticleEffect::CParticleEffect()
{
    m_HandleEffect = ParticleManager()->CreateEffect(1);
    VERIFY(m_HandleEffect >= 0);
    m_HandleActionList = ParticleManager()->CreateActionList();
    VERIFY(m_HandleActionList >= 0);

    m_Def = nullptr;

    m_RT_Flags.zero();
    m_fElapsedLimit = 0.f;
    m_MemDT = 0;
    m_InitialPosition.set(0, 0, 0);
    m_XFORM.identity();
}

CParticleEffect::~CParticleEffect()
{
    OnDeviceDestroy();

    ParticleManager()->DestroyEffect(m_HandleEffect);
    ParticleManager()->DestroyActionList(m_HandleActionList);
}

void CParticleEffect::Play()
{
    if (m_Def->m_Flags.is(CPEDef::dfTimeLimit))
        m_fElapsedLimit = m_Def->m_fTimeLimit;

    m_RT_Flags.set(flRT_DefferedStop, FALSE);
    m_RT_Flags.set(flRT_Playing, TRUE);

    ParticleManager()->PlayEffect(m_HandleEffect, m_HandleActionList);
}

void CParticleEffect::Stop(BOOL bDefferedStop)
{
    ParticleManager()->StopEffect(m_HandleEffect, m_HandleActionList, bDefferedStop);

    if (bDefferedStop)
    {
        m_RT_Flags.set(flRT_DefferedStop, TRUE);
    }
    else
    {
        m_RT_Flags.set(flRT_Playing, FALSE);
    }
}

void CParticleEffect::RefreshShader()
{
    OnDeviceDestroy();
    OnDeviceCreate();
}

void CParticleEffect::UpdateParent(const Fmatrix& m, const Fvector& velocity, BOOL bXFORM)
{
    m_RT_Flags.set(flRT_XFORM, bXFORM);

    if (bXFORM)
    {
        m_XFORM.set(m);
    }
    else
    {
        m_InitialPosition = m.c;
        ParticleManager()->Transform(m_HandleActionList, m, velocity);
    }
}

void CParticleEffect::OnFrame(u32 frame_dt)
{
    ZoneScoped;

    if (m_Def && m_RT_Flags.is(flRT_Playing))
    {
        m_MemDT += frame_dt;

        int StepCount = 0;
        const u32 uDT_STEP = m_Def->GetUStep();
        const float fDT_STEP = m_Def->GetFStep();
        if (m_MemDT >= uDT_STEP)
        {
            // allow maximum of three steps (99ms) to avoid slowdown after loading
            // it will really skip updates at less than 10fps, which is unplayable
            StepCount = m_MemDT / uDT_STEP;
            m_MemDT = m_MemDT % uDT_STEP;
            clamp(StepCount, 0, 3);
        }

        for (; StepCount; StepCount--)
        {
            if (m_Def->m_Flags.is(CPEDef::dfTimeLimit))
            {
                if (!m_RT_Flags.is(flRT_DefferedStop))
                {
                    m_fElapsedLimit -= fDT_STEP;
                    if (m_fElapsedLimit < 0.f)
                    {
                        m_fElapsedLimit = m_Def->m_fTimeLimit;
                        Stop(true);
                        break;
                    }
                }
            }
            ParticleManager()->Update(m_HandleEffect, m_HandleActionList, fDT_STEP);

            Particle* particles;
            u32 p_cnt;
            ParticleManager()->GetParticles(m_HandleEffect, particles, p_cnt);

            // our actions
            if (m_Def->m_Flags.is(CPEDef::dfFramed | CPEDef::dfAnimated))
                m_Def->ExecuteAnimate(particles, p_cnt, fDT_STEP);
            // no level (an effect in a UI model in the main menu) or turned off (3D models in UI): nothing to bounce off
            if (m_Def->m_Flags.is(CPEDef::dfCollision) && !ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_PARTICLES_COLLISION) && g_pGameLevel && GetWorldCollision())
                m_Def->ExecuteCollision(particles, p_cnt, fDT_STEP, this);

            //-move action
            if (p_cnt)
            {
                vis.box.invalidate();
                float p_size = 0.f;
                for (u32 i = 0; i < p_cnt; i++)
                {
                    Particle& m = particles[i];
                    vis.box.modify((Fvector&)m.pos);
                    if (m.size.x > p_size)
                        p_size = m.size.x;
                    if (m.size.y > p_size)
                        p_size = m.size.y;
                    if (m.size.z > p_size)
                        p_size = m.size.z;
                }
                vis.box.grow(p_size);
                vis.box.getsphere(vis.sphere.P, vis.sphere.R);
            }
            if (m_RT_Flags.is(flRT_DefferedStop) && (0 == p_cnt))
            {
                m_RT_Flags.set(flRT_Playing | flRT_DefferedStop, FALSE);
                break;
            }
        }
    }
    else
    {
        vis.box.set(m_InitialPosition, m_InitialPosition);
        vis.box.grow(EPS_L);
        vis.box.getsphere(vis.sphere.P, vis.sphere.R);
    }
}

BOOL CParticleEffect::Compile(CPEDef* def)
{
    m_Def = def;

    if (m_Def)
    {
        // refresh shader
        RefreshShader();

        // append actions
        IReader F(m_Def->m_Actions.pointer(), m_Def->m_Actions.size());

        ParticleManager()->LoadActions(m_HandleActionList, F, m_Def->m_copFormat);
        ParticleManager()->SetMaxParticles(m_HandleEffect, m_Def->m_MaxParticles);
        ParticleManager()->SetCallback(m_HandleEffect, OnEffectParticleBirth, OnEffectParticleDead, this, 0);

        // time limit
        if (m_Def->m_Flags.is(CPEDef::dfTimeLimit))
            m_fElapsedLimit = m_Def->m_fTimeLimit;
    }

    return TRUE;
}

void CParticleEffect::SetBirthDeadCB(PAPI::OnBirthParticleCB bc, PAPI::OnDeadParticleCB dc, void* owner, u32 p) const
{
    ParticleManager()->SetCallback(m_HandleEffect, bc, dc, owner, p);
}

u32 CParticleEffect::ParticlesCount() { return ParticleManager()->GetParticlesCount(m_HandleEffect); }

bool CParticleEffect::GetVisibleBox(Fbox& box, const float min_visibility)
{
    Particle* particles;
    u32 p_cnt;
    ParticleManager()->GetParticles(m_HandleEffect, particles, p_cnt);

    bool any = false;
    for (u32 i = 0; i < p_cnt; ++i)
    {
        const Particle& m = particles[i];
        // additive sprites show by their colour, blended ones by their alpha: both scale with colour x alpha
        if (m.colorA * std::max({m.colorR, m.colorG, m.colorB}) < min_visibility)
            continue;

        const float r = std::max(m.size.x, m.size.y) * 0.5f;
        Fbox p;
        p.set(m.pos.x - r, m.pos.y - r, m.pos.z - r, m.pos.x + r, m.pos.y + r, m.pos.z + r);
        if (any)
            box.merge(p);
        else
            box.set(p);
        any = true;
    }
    return any;
}

void CParticleEffect::Depart()
{
    dxParticleCustom::Depart();

    ParticleManager()->StopEffect(m_HandleEffect, m_HandleActionList, FALSE);

    m_RT_Flags.zero();
    m_fElapsedLimit = 0.f;
    m_MemDT = 0;
    m_InitialPosition.set(0, 0, 0);
    m_XFORM.identity();
    vis.clear();
}

//------------------------------------------------------------------------------
// Render
//------------------------------------------------------------------------------
void CParticleEffect::Copy(dxRender_Visual*) { FATAL("Can't duplicate particle system - NOT IMPLEMENTED"); }

void CParticleEffect::OnDeviceCreate()
{
    if (m_Def)
    {
        if (m_Def->m_Flags.is(CPEDef::dfSprite))
        {
            geom.create(FVF::F_LIT, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
            shader = m_Def->m_CachedShader;
        }
    }
}

void CParticleEffect::OnDeviceDestroy()
{
    if (m_Def)
    {
        if (m_Def->m_Flags.is(CPEDef::dfSprite))
        {
            geom.destroy();
            shader.destroy();
        }
    }
}

IC void FillSprite(FVF::LIT*& pv, const Fvector& T, const Fvector& R, const Fvector& pos, const Fvector2& lt, const Fvector2& rb, float r1, float r2, u32 clr, float sina, float cosa)
{
    ZoneScoped;

    __m128 Vr, Vt, _T, _R, _pos, _zz, _sa, _ca, a, b, c, d;

    _sa = _mm_set1_ps(sina);
    _ca = _mm_set1_ps(cosa);

    _T = _mm_load_ss((float*)&T.x);
    _T = _mm_loadh_pi(_T, (__m64*)&T.y);

    _R = _mm_load_ss((float*)&R.x);
    _R = _mm_loadh_pi(_R, (__m64*)&R.y);

    _pos = _mm_load_ss((float*)&pos.x);
    _pos = _mm_loadh_pi(_pos, (__m64*)&pos.y);

    _zz = _mm_setzero_ps();

    Vr = _mm_mul_ps(_mm_set1_ps(r1), _mm_add_ps(_mm_mul_ps(_T, _sa), _mm_mul_ps(_R, _ca)));
    Vt = _mm_mul_ps(_mm_set1_ps(r2), _mm_sub_ps(_mm_mul_ps(_T, _ca), _mm_mul_ps(_R, _sa)));

    a = _mm_sub_ps(Vt, Vr);
    b = _mm_add_ps(Vt, Vr);
    c = _mm_sub_ps(_zz, a);
    d = _mm_sub_ps(_zz, b);

    a = _mm_add_ps(a, _pos);
    d = _mm_add_ps(d, _pos);
    b = _mm_add_ps(b, _pos);
    c = _mm_add_ps(c, _pos);

    _mm_store_ss((float*)&pv->p.x, d);
    _mm_storeh_pi((__m64*)&pv->p.y, d);
    pv->color = clr;
    pv->t.set(lt.x, rb.y);
    pv++;

    _mm_store_ss((float*)&pv->p.x, a);
    _mm_storeh_pi((__m64*)&pv->p.y, a);
    pv->color = clr;
    pv->t.set(lt.x, lt.y);
    pv++;

    _mm_store_ss((float*)&pv->p.x, c);
    _mm_storeh_pi((__m64*)&pv->p.y, c);
    pv->color = clr;
    pv->t.set(rb.x, rb.y);
    pv++;

    _mm_store_ss((float*)&pv->p.x, b);
    _mm_storeh_pi((__m64*)&pv->p.y, b);
    pv->color = clr;
    pv->t.set(rb.x, lt.y);
    pv++;
}

IC void FillSprite(FVF::LIT*& pv, const Fvector& pos, const Fvector& dir, const Fvector2& lt, const Fvector2& rb, float r1, float r2, u32 clr, float sina, float cosa)
{
    ZoneScoped;

    const Fvector& T = dir;
    Fvector R;

    // R.crossproduct(T,Device.vCameraDirection).normalize_safe();

    __m128 _t, _t1, _t2, _r, _r1, _r2;

    // crossproduct

    _t = _mm_load_ss((float*)&T.x);
    _t = _mm_loadh_pi(_t, (__m64*)&T.y);

    _r = _mm_load_ss((float*)&Device.vCameraDirection.x);
    _r = _mm_loadh_pi(_r, (__m64*)&Device.vCameraDirection.y);

    _t1 = _mm_shuffle_ps(_t, _t, _MM_SHUFFLE(0, 3, 1, 2));
    _t2 = _mm_shuffle_ps(_t, _t, _MM_SHUFFLE(2, 0, 1, 3));

    _r1 = _mm_shuffle_ps(_r, _r, _MM_SHUFFLE(2, 0, 1, 3));
    _r2 = _mm_shuffle_ps(_r, _r, _MM_SHUFFLE(0, 3, 1, 2));

    _t1 = _mm_mul_ps(_t1, _r1);
    _t2 = _mm_mul_ps(_t2, _r2);

    _t1 = _mm_sub_ps(_t1, _t2); // z | y | 0 | x

    // normalize_safe

    _t2 = _mm_mul_ps(_t1, _t1); // zz | yy | 00 | xx
    _r1 = _mm_movehl_ps(_t2, _t2); // zz | yy | zz | yy
    _t2 = _mm_add_ss(_t2, _r1); // zz | yy | 00 | xx + yy
    _r1 = _mm_shuffle_ps(_r1, _r1, _MM_SHUFFLE(1, 1, 1, 1)); // zz | zz | zz | zz
    _t2 = _mm_add_ss(_t2, _r1); // zz | yy | 00 | xx + yy + zz

    _r1 = _mm_set_ss(std::numeric_limits<float>::min());

    if (_mm_comigt_ss(_t2, _r1))
    {
        _t2 = _mm_rsqrt_ss(_t2);
        _t2 = _mm_shuffle_ps(_t2, _t2, _MM_SHUFFLE(0, 0, 0, 0));
        _t1 = _mm_mul_ps(_t1, _t2);
    }

    _mm_store_ss((float*)&R.x, _t1);
    _mm_storeh_pi((__m64*)&R.y, _t1);

    FillSprite(pv, T, R, pos, lt, rb, r1, r2, clr, sina, cosa);
}

extern ENGINE_API float psHUD_FOV;

__forceinline void magnitude_sse(Fvector& vec, float& res)
{
    __m128 tv, tu;

    tv = _mm_load_ss((float*)&vec.x); // tv = 0 | 0 | 0 | x
    tv = _mm_loadh_pi(tv, (__m64*)&vec.y); // tv = z | y | 0 | x
    tv = _mm_mul_ps(tv, tv); // tv = zz | yy | 0 | xx
    tu = _mm_movehl_ps(tv, tv); // tu = zz | yy | zz | yy
    tv = _mm_add_ss(tv, tu); // tv = zz | yy | 0 | xx + yy
    tu = _mm_shuffle_ps(tu, tu, _MM_SHUFFLE(1, 1, 1, 1)); // tu = zz | zz | zz | zz
    tv = _mm_add_ss(tv, tu); // tv = zz | yy | 0 | xx + yy + zz
    tv = _mm_sqrt_ss(tv); // tv = zz | yy | 0 | sqrt( xx + yy + zz )

    _mm_store_ss((float*)&res, tv);
}

void ParticleRenderStream(CParticleEffect& pPE, PAPI::Particle* particles, FVF::LIT* pv, u32 p_from, u32 p_to)
{
    float sina = 0.0f, cosa = 0.0f;
    // Xottab_DUTY: changed angle to be float instead of DWORD
    // But it must be 0xFFFFFFFF or otherwise some particles won't play
    float angle = float(0xFFFFFFFF); // XXX: check if we can replace with flt_max

    for (u32 i = p_from; i < p_to; i++)
    {
        Particle& m = particles[i];

        Fvector2 lt, rb;
        lt.set(0.f, 0.f);
        rb.set(1.f, 1.f);

        _mm_prefetch((char*)&particles[i + 1], _MM_HINT_NTA);

        if (angle != m.rot.x)
        {
            angle = m.rot.x;
            sina = std::sinf(angle);
            cosa = std::cosf(angle);
        }

        _mm_prefetch(64 + (char*)&particles[i + 1], _MM_HINT_NTA);

        if (pPE.m_Def->m_Flags.is(CPEDef::dfFramed))
            pPE.m_Def->m_Frame.CalculateTC(iFloor(float(m.frame) / 255.f), lt, rb);

        float r_x = m.size.x * 0.5f;
        float r_y = m.size.y * 0.5f;
        float speed = 0.0f;

        BOOL speed_calculated = FALSE;

        if (pPE.m_Def->m_Flags.is(CPEDef::dfVelocityScale))
        {
            magnitude_sse(m.vel, speed);
            speed_calculated = TRUE;
            r_x += speed * pPE.m_Def->m_VelocityScale.x;
            r_y += speed * pPE.m_Def->m_VelocityScale.y;
        }

        if (pPE.m_Def->m_Flags.is(CPEDef::dfAlignToPath))
        {
            if (!speed_calculated)
                magnitude_sse(m.vel, speed);

            if ((speed < EPS_S) && pPE.m_Def->m_Flags.is(CPEDef::dfWorldAlign))
            {
                Fmatrix M;
                M.setXYZ(pPE.m_Def->m_APDefaultRotation);
                if (pPE.m_RT_Flags.is(CParticleEffect::flRT_XFORM))
                {
                    Fvector p;
                    pPE.m_XFORM.transform_tiny(p, m.pos);
                    M.mulA_43(pPE.m_XFORM);
                    FillSprite(pv, M.k, M.i, p, lt, rb, r_x, r_y, color_rgba_f(m.colorR, m.colorG, m.colorB, m.colorA), sina, cosa);
                }
                else
                {
                    FillSprite(pv, M.k, M.i, m.pos, lt, rb, r_x, r_y, color_rgba_f(m.colorR, m.colorG, m.colorB, m.colorA), sina, cosa);
                }
            }
            else if ((speed >= EPS_S) && pPE.m_Def->m_Flags.is(CPEDef::dfFaceAlign))
            {
                Fmatrix M;
                M.identity();
                M.k.div(m.vel, speed);
                M.j.set(0, 1, 0);
                if (_abs(M.j.dotproduct(M.k)) > .99f)
                    M.j.set(0, 0, 1);
                M.i.crossproduct(M.j, M.k);
                M.i.normalize();
                M.j.crossproduct(M.k, M.i);
                M.j.normalize();

                if (pPE.m_RT_Flags.is(CParticleEffect::flRT_XFORM))
                {
                    Fvector p;
                    pPE.m_XFORM.transform_tiny(p, m.pos);
                    M.mulA_43(pPE.m_XFORM);
                    FillSprite(pv, M.j, M.i, p, lt, rb, r_x, r_y, color_rgba_f(m.colorR, m.colorG, m.colorB, m.colorA), sina, cosa);
                }
                else
                {
                    FillSprite(pv, M.j, M.i, m.pos, lt, rb, r_x, r_y, color_rgba_f(m.colorR, m.colorG, m.colorB, m.colorA), sina, cosa);
                }
            }
            else
            {
                Fvector dir;
                if (speed >= EPS_S)
                    dir.div(m.vel, speed);
                else
                    dir.setHP(-pPE.m_Def->m_APDefaultRotation.y, -pPE.m_Def->m_APDefaultRotation.x);

                if (pPE.m_RT_Flags.is(CParticleEffect::flRT_XFORM))
                {
                    Fvector p, d;
                    pPE.m_XFORM.transform_tiny(p, m.pos);
                    pPE.m_XFORM.transform_dir(d, dir);
                    FillSprite(pv, p, d, lt, rb, r_x, r_y, color_rgba_f(m.colorR, m.colorG, m.colorB, m.colorA), sina, cosa);
                }
                else
                {
                    FillSprite(pv, m.pos, dir, lt, rb, r_x, r_y, color_rgba_f(m.colorR, m.colorG, m.colorB, m.colorA), sina, cosa);
                }
            }
        }
        else
        {
            if (pPE.m_RT_Flags.is(CParticleEffect::flRT_XFORM))
            {
                Fvector p;
                pPE.m_XFORM.transform_tiny(p, m.pos);
                FillSprite(pv, Device.vCameraTop, Device.vCameraRight, p, lt, rb, r_x, r_y, color_rgba_f(m.colorR, m.colorG, m.colorB, m.colorA), sina, cosa);
            }
            else
            {
                FillSprite(pv, Device.vCameraTop, Device.vCameraRight, m.pos, lt, rb, r_x, r_y, color_rgba_f(m.colorR, m.colorG, m.colorB, m.colorA), sina, cosa);
            }
        }
    }
}

// Light at the place of smoke and dust, for particle_blend.vs and .ps: how much of the sky and the sun it sees and the four strongest lamps around
void CParticleEffect::SetLight(CBackend& cmd_list)
{
    static const shared_str c_light{"particle_light"}, c_lamps{"particle_lamps"};
    R_constant* C = cmd_list.get_c(c_light)._get();
    if (!C)
        return;

    if (!g_pGameLevel || fis_zero(ps_r_smoke_light))
    {
        cmd_list.set_c(C, 0.f, 0.f, 0.f, 0.f);
        return;
    }

    Fvector center = vis.sphere.P;
    if (m_RT_Flags.is(flRT_XFORM))
        m_XFORM.transform_tiny(center);

    const light* lamps[LAMPS]{};
    float power[LAMPS]{};
    const auto add = [&](const xr_vector<light*>& list) {
        for (const light* L : list)
        {
            // A point light with shadows is here as its 6 faces
            if (L->flags.bHudMode || (L->flags.type == IRender_Light::OMNIPART && L->omniparent && L != L->omniparent->omnipart[0]))
                continue;

            const float dist = _max(L->position.distance_to(center) - vis.sphere.R, 0.f);
            float p = _max(1.f - _sqr(dist / (L->range * 0.95f)), 0.f) * (L->color.r + L->color.g + L->color.b);
            for (u32 i = 0; i < LAMPS && L; i++)
                if (p > power[i])
                {
                    std::swap(p, power[i]);
                    std::swap(L, lamps[i]);
                }
        }
    };
    const light_Package& package = RImplementation.Lights.package;
    add(package.v_shadowed);
    add(package.v_spot);
    add(package.v_point);

    // Rays to the sun, the sky and the lamps. From a point a little closer to the camera: dust of a hit starts inside the wall
    Fvector from;
    from.sub(Device.vCameraPosition, center);
    const float dist = from.magnitude();
    from.mul(_min(0.3f, dist * 0.5f) / _max(dist, EPS_L)).add(center);

    const auto trace = [&](const u32 i) {
        constexpr Fvector sky[SKY_RAYS] = {{0.f, 1.f, 0.f}, {0.7f, 0.7f, 0.1f}, {-0.1f, 0.7f, 0.7f}, {-0.7f, 0.7f, -0.1f}, {0.1f, 0.7f, -0.7f}};
        Fvector dir;
        float range = 50.f;
        if (i < LAMPS)
        {
            dir.sub(lamps[i]->position, from);
            range = dir.magnitude() - 0.4f; // the lamp itself is not in the way
        }
        else if (i < LAMPS + SKY_RAYS)
            dir.set(sky[i - LAMPS]);
        else
        {
            dir.invert(smart_cast<light*>(RImplementation.Lights.sun_adapted._get())->direction);
            range = 500.f;
        }
        m_Light.free[i] = range < EPS_L || !g_pGameLevel->ObjectSpace.RayTest(from, dir.normalize(), range, collide::rqtStatic, nullptr, nullptr);
    };

    // All at the start, then one ray per frame
    const auto old = m_Light;
    for (u32 i = 0; i < RAYS; i++)
    {
        const u32 was = i < LAMPS ? static_cast<u32>(std::find(old.lamps, old.lamps + LAMPS, lamps[i]) - old.lamps) : i;
        const bool fresh = !old.started || (i < LAMPS && was == LAMPS);
        if (!fresh)
        {
            m_Light.free[i] = old.free[was];
            m_Light.seen[i] = old.seen[was];
        }
        if ((fresh || i == old.next) && (i >= LAMPS || lamps[i]))
            trace(i);
        const float target = m_Light.free[i] ? 1.f : 0.f;
        m_Light.seen[i] = fresh ? target : m_Light.seen[i] + (target - m_Light.seen[i]) * _min(Device.fTimeDelta * 4.f, 1.f);
    }
    std::copy_n(lamps, LAMPS, m_Light.lamps);
    m_Light.next = (old.next + 1) % RAYS;
    m_Light.started = true;

    const float* seen = m_Light.seen + LAMPS;
    const float open = seen[0] * 0.4f + (seen[1] + seen[2] + seen[3] + seen[4]) * 0.15f;
    // Interiors are dimmed as in combine_1, about half of r_indoor_light in a place as dark as most of them
    const float ambient = 2.f * ps_r2_sun_lumscale_amb * (open + (1.f - open) * (0.5f + 0.5f * ps_r_indoor_light));
    cmd_list.set_c(C, ps_r_smoke_light, ps_r2_sun_lumscale * seen[SKY_RAYS], ps_r2_sun_lumscale_hemi * ps_r2_sun_lumscale_hemi * open, ambient);

    C = cmd_list.get_c(c_lamps)._get();
    for (u32 i = 0; i < LAMPS; i++)
    {
        const light* L = lamps[i];
        if (!L)
        {
            for (u32 k = 0; k < 3; k++)
                cmd_list.set_ca(C, i * 3 + k, 0.f, 0.f, 0.f, 0.f);
            continue;
        }

        const float scale = L->get_LOD() * m_Light.seen[i];
        cmd_list.set_ca(C, i * 3 + 0, L->position.x, L->position.y, L->position.z, 1.f / _sqr(L->range * 0.95f));
        cmd_list.set_ca(C, i * 3 + 1, L->color.r * scale, L->color.g * scale, L->color.b * scale, L->flags.type == IRender_Light::SPOT ? cosf(L->cone * 0.5f) : -2.f);
        cmd_list.set_ca(C, i * 3 + 2, L->direction.x, L->direction.y, L->direction.z, 0.f);
    }
}

void CParticleEffect::Render(CBackend& cmd_list, float, bool)
{
    if (ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_PARTICLES))
        return;

    // Get a pointer to the particles in gp memory
    PAPI::Particle* particles;
    u32 p_cnt;
    ParticleManager()->GetParticles(m_HandleEffect, particles, p_cnt);

    if (p_cnt > 0)
    {
        if (m_Def && m_Def->m_Flags.is(CPEDef::dfSprite))
        {
            u32 dwOffset, dwCount{p_cnt * 4};

            FVF::LIT* pv_start = (FVF::LIT*)RImplementation.Vertex.Lock(dwCount, geom->vb_stride, dwOffset);

            ParticleRenderStream(*this, particles, pv_start, 0, p_cnt);

            RImplementation.Vertex.Unlock(dwCount, geom->vb_stride);

            {
                const CHUDTransformHelper initializer(cmd_list, false);

                if (GetHudMode())
                {
                    initializer.SetHUDMode();

                    RImplementation.rmNear(cmd_list);
                    ApplyTexgen(cmd_list, Device.mFullTransform);
                }

                cmd_list.set_xform_world(Fidentity);
                cmd_list.set_Geometry(geom);

                SetLight(cmd_list);

                cmd_list.set_CullMode(m_Def->m_Flags.is(CPEDef::dfCulling) ? (m_Def->m_Flags.is(CPEDef::dfCullCCW) ? CULL_CCW : CULL_CW) : CULL_NONE);
                cmd_list.Render(D3DPT_TRIANGLELIST, dwOffset, 0, dwCount, 0, dwCount / 2);
                cmd_list.set_CullMode(CULL_CCW);

                if (GetHudMode())
                {
                    initializer.SetDefaultMode();

                    RImplementation.rmNormal(cmd_list);
                    ApplyTexgen(cmd_list, Device.mFullTransform);
                }
            }
        }
    }
}
