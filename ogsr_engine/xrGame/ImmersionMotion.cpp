#include "stdafx.h"
#include "ImmersionMotion.h"

#include "Actor.h"
#include "Weapon.h"
#include "HudItem.h"
#include "player_hud.h"
#include "HUDManager.h"
#include "CharacterPhysicsSupport.h"
#include "PHMovementControl.h"
#include "Inventory.h"
#include "inventory_item.h"
#include "Level.h"
#include "ui/UIDialogWnd.h"
#include "../xr_3da/CameraBase.h"

#include <cmath>

// Global console variables (persisted automatically in user_ogsr.ltx via console_commands.cpp)
int g_immersion_motion{1};
int g_immersion_weight_scale{1};
float g_immersion_cam_scale{1.0f};
float g_immersion_wpn_scale{1.0f};
float g_immersion_wpn_roll{1.0f};
float g_immersion_wpn_stiffness{1.0f};
float g_immersion_wpn_damping{1.0f};
float g_immersion_cam_stiffness{1.0f};
float g_immersion_ads_keep{0.0f};
int g_immersion_ads_wpn{1};
float g_immersion_ads_wpn_scale{1.0f};

namespace
{
SImmersionSpring s_cam_lat{};
float s_stride_phase{0.f};
Fvector s_last_aim_pivot{0.08f, -0.02f, 0.30f};
bool s_has_aim_pivot{false};

inline float SmoothStep01(float edge0, float edge1, float x)
{
    if (edge1 <= edge0)
        return (x >= edge1) ? 1.f : 0.f;
    float t = clampr((x - edge0) / (edge1 - edge0), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

inline float SoftClamp(float value, float limit)
{
    if (limit <= 1e-5f)
        return 0.f;
    return limit * std::tanh(value / limit);
}

inline float EmaAlpha(float dt, float tau)
{
    if (tau <= 1e-5f)
        return 1.f;
    return 1.f - std::exp(-dt / tau);
}

inline float ComputeMassFactor(const CHudItem* item)
{
    if (!g_immersion_weight_scale || !item)
        return 1.0f;

    float w = 3.5f;
    if (const auto* wpn = smart_cast<const CWeapon*>(item))
        w = wpn->Weight();
    else
        w = item->item().Weight();

    // Normalized around a 3.5 kg assault rifle:
    //   ~0.9 kg pistol -> ~0.74 (snappy, agile)
    //   ~3.5 kg rifle  -> ~1.00 (balanced STALKER 2 baseline)
    //   ~7.5 kg PKM    -> ~1.40 (heavy inertia, deeper settle)
    return clampr(0.72f + (w - 0.8f) * 0.105f, 0.72f, 1.42f);
}
} // namespace

float SImmersionSpring::Step(float target, float omega, float zeta, float dt)
{
    if (dt <= 1e-6f || omega <= 1e-4f)
        return x;

    const float x0 = x - target;
    const float v0 = v;
    float x1 = 0.f;
    float v1 = 0.f;

    if (zeta < 0.999f)
    {
        const float wd = omega * std::sqrt(1.f - zeta * zeta);
        const float e = std::exp(-zeta * omega * dt);
        const float c = std::cos(wd * dt);
        const float s = std::sin(wd * dt);
        const float A = x0;
        const float B = (v0 + zeta * omega * x0) / wd;
        x1 = e * (A * c + B * s);
        v1 = e * ((B * wd - A * zeta * omega) * c - (A * wd + B * zeta * omega) * s);
    }
    else if (zeta <= 1.001f)
    {
        const float e = std::exp(-omega * dt);
        const float A = x0;
        const float B = v0 + omega * x0;
        x1 = e * (A + B * dt);
        v1 = e * (v0 - omega * B * dt);
    }
    else
    {
        const float sq = std::sqrt(zeta * zeta - 1.f);
        const float r1 = -omega * (zeta - sq);
        const float r2 = -omega * (zeta + sq);
        const float c2 = (v0 - r1 * x0) / (r2 - r1);
        const float c1 = x0 - c2;
        const float e1 = std::exp(r1 * dt);
        const float e2 = std::exp(r2 * dt);
        x1 = c1 * e1 + c2 * e2;
        v1 = c1 * r1 * e1 + c2 * r2 * e2;
    }

    if (!_valid(x1) || !_valid(v1))
    {
        Reset();
        return 0.f;
    }

    x = target + x1;
    v = v1;
    return x;
}

CImmersionMotion& CImmersionMotion::Get()
{
    static CImmersionMotion instance;
    return instance;
}

void CImmersionMotion::Reset()
{
    m_initialized = false;
    m_last_cam_frame = 0;
    m_last_wpn_frame = 0;
    m_last_actor_id = u16(-1);
    m_last_wpn_id = u16(-1);

    m_prev_yaw = 0.f;
    m_prev_pitch = 0.f;
    m_prev_pos.set(0.f, 0.f, 0.f);
    m_prev_local_vel.set(0.f, 0.f, 0.f);
    m_prev_in_air = false;
    m_prev_crouch = false;
    m_prev_landing = false;
    m_peak_air_down_speed = 0.f;

    m_yaw_vel_ema = 0.f;
    m_pitch_vel_ema = 0.f;
    m_local_vel_ema.set(0.f, 0.f, 0.f);
    m_local_accel_ema.set(0.f, 0.f, 0.f);
    m_ads_blend = 0.f;
    m_ui_blend = 1.f;

    m_cam_roll.Reset();
    m_cam_pitch.Reset();
    m_cam_y.Reset();
    m_cam_surge.Reset();
    s_cam_lat.Reset();
    s_stride_phase = 0.f;
    s_has_aim_pivot = false;

    m_wpn_yaw.Reset();
    m_wpn_pitch.Reset();
    m_wpn_roll.Reset();
    m_wpn_x.Reset();
    m_wpn_y.Reset();
    m_wpn_z.Reset();
}

void CImmersionMotion::UpdateAndApplyCamera(CActor* actor, CCameraBase* cam, float dt, Fvector& point, Fvector& dangle)
{
    if (!IsEnabled())
    {
        if (m_initialized)
            Reset();
        return;
    }

    if (!actor || !cam || !actor->g_Alive())
    {
        if (m_initialized)
            Reset();
        return;
    }

    if (Device.Paused() || dt <= 1e-6f)
        return;

    const float cdt = clampr(dt, 0.0005f, 0.05f);
    const Fvector cur_pos = actor->XFORM().c;
    const u32 mstate = actor->MovingState();
    const bool ui_open = (g_hud && HUD().GetUI() && HUD().GetUI()->MainInputReceiver() != nullptr);

    // Detect level change, save load, actor respawn or teleport -> clean re-init without impulse spike
    const bool need_reinit = !m_initialized || (actor->ID() != m_last_actor_id) ||
        (cur_pos.distance_to_sqr(m_prev_pos) > 6.25f) ||
        (Device.dwFrame > m_last_cam_frame + 12);

    if (need_reinit)
    {
        Reset();
        m_initialized = true;
        m_last_actor_id = actor->ID();
        m_last_cam_frame = Device.dwFrame;
        m_prev_yaw = cam->yaw;
        m_prev_pitch = cam->pitch;
        m_prev_pos = cur_pos;
        m_prev_crouch = (mstate & mcCrouch) != 0;
        m_prev_landing = (mstate & (mcLanding | mcLanding2)) != 0;
        return;
    }

    const bool new_frame = (Device.dwFrame != m_last_cam_frame);
    if (new_frame)
    {
        m_last_cam_frame = Device.dwFrame;

        // 1. Angular camera velocities (rad/s) directly from camera yaw/pitch -> 0 ms aim input lag
        float raw_yaw_vel = angle_difference_signed(cam->yaw, m_prev_yaw) / cdt;
        float raw_pitch_vel = angle_difference_signed(cam->pitch, m_prev_pitch) / cdt;
        m_prev_yaw = cam->yaw;
        m_prev_pitch = cam->pitch;

        // Suppress mouse turn impulse while a UI dialog owns cursor
        if (ui_open)
        {
            raw_yaw_vel = 0.f;
            raw_pitch_vel = 0.f;
        }

        clamp(raw_yaw_vel, -14.f, 14.f);
        clamp(raw_pitch_vel, -10.f, 10.f);

        const float a_ang = EmaAlpha(cdt, 0.018f);
        m_yaw_vel_ema += (raw_yaw_vel - m_yaw_vel_ema) * a_ang;
        m_pitch_vel_ema += (raw_pitch_vel - m_pitch_vel_ema) * a_ang;

        // 2. Horizontal world velocity projected into flat camera basis (right / forward)
        Fvector world_vel{};
        world_vel.sub(cur_pos, m_prev_pos);
        world_vel.div(cdt);
        m_prev_pos = cur_pos;

        // Flat basis from cam->yaw (X-Ray CameraFirstEye: yaw grows turning right -> +X = sin(yaw), +Z = cos(yaw))
        const float sy = std::sin(cam->yaw);
        const float cy = std::cos(cam->yaw);
        const Fvector flat_fwd{sy, 0.f, cy};
        const Fvector flat_right{cy, 0.f, -sy};

        Fvector local_vel{};
        local_vel.x = world_vel.dotproduct(flat_right);
        local_vel.y = world_vel.y;
        local_vel.z = world_vel.dotproduct(flat_fwd);

        clamp(local_vel.x, -12.f, 12.f);
        clamp(local_vel.y, -20.f, 20.f);
        clamp(local_vel.z, -14.f, 14.f);

        const float a_vel = EmaAlpha(cdt, 0.040f);
        m_local_vel_ema.lerp(m_local_vel_ema, local_vel, a_vel);

        Fvector raw_accel{};
        raw_accel.sub(m_local_vel_ema, m_prev_local_vel);
        raw_accel.div(cdt);
        m_prev_local_vel = m_local_vel_ema;

        clamp(raw_accel.x, -18.f, 18.f);
        clamp(raw_accel.y, -24.f, 24.f);
        clamp(raw_accel.z, -18.f, 18.f);

        const float a_acc = EmaAlpha(cdt, 0.050f);
        m_local_accel_ema.lerp(m_local_accel_ema, raw_accel, a_acc);

        // 3. Landing & crouch transition detection (smooth velocity impulses, zero hard snaps)
        auto* mv = actor->character_physics_support() ? actor->character_physics_support()->movement() : nullptr;
        const bool in_air = mv ? (mv->Environment() == CPHMovementControl::peInAir) : ((mstate & (mcFall | mcJump)) != 0);
        const bool is_landing = (mstate & (mcLanding | mcLanding2)) != 0;
        const bool is_crouch = (mstate & mcCrouch) != 0;

        if (in_air)
        {
            if (-local_vel.y > m_peak_air_down_speed)
                m_peak_air_down_speed = -local_vel.y;
        }

        const bool landed_now = (m_prev_in_air && !in_air && m_peak_air_down_speed > 1.8f) || (is_landing && !m_prev_landing);
        if (landed_now)
        {
            float impact = m_peak_air_down_speed;
            if (mv && mv->GetContactSpeed() > impact)
                impact = mv->GetContactSpeed();
            const float strength = clampr((impact - 1.5f) / 6.5f, 0.20f, 1.35f);

            // Camera knee compression + slight forward head nod
            m_cam_y.Impulse(-0.42f * strength);
            m_cam_pitch.Impulse(deg2rad(18.0f) * strength);
            m_cam_roll.Impulse(deg2rad(5.0f) * strength * ((m_local_vel_ema.x >= 0.f) ? -1.f : 1.f));

            // Heavy weapon drop & nose dip in hands
            m_wpn_y.Impulse(-0.20f * strength);
            m_wpn_pitch.Impulse(deg2rad(26.0f) * strength);
            m_wpn_roll.Impulse(deg2rad(-14.0f) * strength);
            m_wpn_z.Impulse(-0.045f * strength);
        }

        if (!in_air)
            m_peak_air_down_speed = 0.f;

        if (is_crouch != m_prev_crouch)
        {
            if (is_crouch)
            {
                // Dropping into crouch: compact downward settle
                m_cam_y.Impulse(-0.16f);
                m_cam_pitch.Impulse(deg2rad(7.5f));
                m_wpn_y.Impulse(-0.09f);
                m_wpn_pitch.Impulse(deg2rad(10.0f));
                m_wpn_roll.Impulse(deg2rad(-9.0f));
            }
            else
            {
                // Standing up: subtle upward heave
                m_cam_y.Impulse(0.11f);
                m_cam_pitch.Impulse(deg2rad(-4.5f));
                m_wpn_y.Impulse(0.06f);
                m_wpn_pitch.Impulse(deg2rad(-7.0f));
                m_wpn_roll.Impulse(deg2rad(6.0f));
            }
        }

        m_prev_in_air = in_air;
        m_prev_landing = is_landing;
        m_prev_crouch = is_crouch;

        // 4. Smooth ADS & UI attenuation factors (critical for True PiP Scopes eyebox stability!)
        float target_ads = actor->IsZoomAimingMode() ? 1.f : 0.f;
        bool is_3dss_pip_scope = false;
        if (const auto* wpn = smart_cast<const CWeapon*>(actor->inventory().ActiveItem()))
        {
            const float zf = wpn->GetZRotatingFactor();
            if (zf > target_ads)
                target_ads = zf;
            if (wpn->IsZoomed() && target_ads < 0.01f)
                target_ads = 1.f;
            is_3dss_pip_scope = wpn->IsScopeAttached() && wpn->Is3dssEnabled();
        }
        // Track fast when entering ADS (instant eyebox stabilization), smooth when leaving
        const float ads_tau = (target_ads > m_ads_blend) ? 0.025f : 0.08f;
        m_ads_blend += (target_ads - m_ads_blend) * EmaAlpha(cdt, ads_tau);
        clamp(m_ads_blend, 0.f, 1.f);

        const float ui_tgt = ui_open ? 0.15f : 1.0f;
        m_ui_blend += (ui_tgt - m_ui_blend) * EmaAlpha(cdt, 0.06f);

        // 5. Step camera 2nd-order springs
        const float c_stiff = clampr(g_immersion_cam_stiffness, 0.4f, 2.5f);
        const float ads_keep = is_3dss_pip_scope ? 0.f : clampr(g_immersion_ads_keep, 0.f, 0.35f);
        const float cam_ads_mult = 1.f - SmoothStep01(0.0f, 0.85f, m_ads_blend) * (1.f - ads_keep);
        const float cam_scale = clampr(g_immersion_cam_scale, 0.f, 2.5f) * cam_ads_mult;

        // Horizon roll: responsive mouse turn banking + strafe lean (extra physical presence when unarmed)
        // X-Ray sign: negative dangle.z tilts head/horizon to the RIGHT
        const bool is_unarmed = (actor->inventory().ActiveItem() == nullptr);
        const float turn_boost = is_unarmed ? 1.45f : 1.0f;
        const float roll_from_strafe = -SoftClamp(m_local_vel_ema.x * deg2rad(0.36f), deg2rad(2.00f));
        const float roll_from_turn = -SoftClamp(m_yaw_vel_ema * deg2rad(0.72f) * turn_boost, deg2rad(2.25f) * (is_unarmed ? 1.32f : 1.0f));
        const float tgt_cam_roll = (roll_from_strafe + roll_from_turn) * cam_scale;
        const float tgt_cam_lat = SoftClamp(m_yaw_vel_ema * 0.0052f * turn_boost, 0.013f * turn_boost) * cam_scale;

        // Braking/acceleration pitch & surge (e.g. abrupt stop from sprint: soft nose dive & forward lean)
        // X-Ray sign: positive dangle.x dips camera nose DOWN
        float tgt_cam_pitch = 0.f;
        float tgt_cam_surge = 0.f;
        if (m_local_accel_ema.z < -1.0f)
        {
            const float decel = (-m_local_accel_ema.z) - 1.0f;
            tgt_cam_pitch = SoftClamp(decel * deg2rad(0.14f), deg2rad(1.85f)) * cam_scale;
            tgt_cam_surge = SoftClamp(decel * 0.0020f, 0.024f) * cam_scale;
        }
        else if (m_local_accel_ema.z > 1.2f)
        {
            const float accel = m_local_accel_ema.z - 1.2f;
            tgt_cam_pitch = -SoftClamp(accel * deg2rad(0.08f), deg2rad(0.95f)) * cam_scale;
            tgt_cam_surge = -SoftClamp(accel * 0.0012f, 0.014f) * cam_scale;
        }

        // Smooth, well-damped springs (zeta >= 0.74 -> tactile settle, zero jitter for DLSS-G Optical Flow)
        const float roll_omega = (is_unarmed ? 9.6f : 10.2f) * c_stiff;
        const float roll_zeta = is_unarmed ? 0.74f : 0.76f;
        m_cam_roll.Step(tgt_cam_roll, roll_omega, roll_zeta, cdt);
        m_cam_pitch.Step(tgt_cam_pitch, 10.0f * c_stiff, 0.78f, cdt);
        m_cam_y.Step(0.f, 11.5f * c_stiff, 0.76f, cdt);
        m_cam_surge.Step(tgt_cam_surge, 9.5f * c_stiff, 0.82f, cdt);
        s_cam_lat.Step(tgt_cam_lat, 9.8f * c_stiff, 0.78f, cdt);
    }

    // 6. Apply camera springs to point & dangle (consumed immediately by C->Update -> ApplyDevice -> OnCameraUpdated)
    const bool is_3dss_pip = [actor]() {
        if (const auto* wpn = smart_cast<const CWeapon*>(actor->inventory().ActiveItem()))
            return wpn->IsScopeAttached() && wpn->Is3dssEnabled();
        return false;
    }();
    const float ads_keep_apply = is_3dss_pip ? 0.f : clampr(g_immersion_ads_keep, 0.f, 0.35f);
    const float apply_mult = (1.f - SmoothStep01(0.0f, 0.85f, m_ads_blend) * (1.f - ads_keep_apply)) *
        (clampr(g_immersion_cam_scale, 0.f, 2.5f) > 0.f ? 1.f : 0.f);

    if (apply_mult > 1e-4f)
    {
        const float sy = std::sin(cam->yaw);
        const float cy = std::cos(cam->yaw);
        const Fvector flat_fwd{sy, 0.f, cy};
        const Fvector flat_right{cy, 0.f, -sy};

        const float cam_scale_imp = clampr(g_immersion_cam_scale, 0.f, 2.5f);
        const float out_pitch = clampr(m_cam_pitch.x * apply_mult, -deg2rad(4.0f), deg2rad(5.0f));
        const float out_roll = clampr(m_cam_roll.x * apply_mult, -deg2rad(4.2f), deg2rad(4.2f));
        const float out_y = clampr(m_cam_y.x * cam_scale_imp * apply_mult, -0.075f, 0.045f);
        const float out_surge = clampr(m_cam_surge.x * apply_mult, -0.025f, 0.032f);
        const float out_lat = clampr(s_cam_lat.x * apply_mult, -0.022f, 0.022f);

        dangle.x += out_pitch;
        dangle.z += out_roll;
        point.y += out_y;
        point.mad(flat_fwd, out_surge);
        point.mad(flat_right, out_lat);
    }
}

void CImmersionMotion::UpdateAndApplyWeapon(CHudItem* item, const CActor* actor, Fmatrix& trans)
{
    if (!IsEnabled() || !item || !actor || !m_initialized)
        return;

    if (Device.Paused())
        return;

    const float cdt = clampr(Device.fTimeDelta, 0.0005f, 0.05f);

    // Detect zoom factor and whether an active 3D True PiP scope is mounted
    float zoom_f = actor->IsZoomAimingMode() ? 1.f : 0.f;
    bool is_pip_scope = false;
    if (const auto* wpn = smart_cast<const CWeapon*>(item))
    {
        zoom_f = _max(zoom_f, wpn->GetZRotatingFactor());
        if (wpn->IsZoomed() && zoom_f < 0.01f)
            zoom_f = 1.f;
        is_pip_scope = wpn->IsScopeAttached() && wpn->Is3dssEnabled();
    }
    const float z = SmoothStep01(0.0f, 0.85f, zoom_f);
    const float ads_sc = g_immersion_ads_wpn ? clampr(g_immersion_ads_wpn_scale, 0.f, 2.0f) : 0.f;

    // Cache exact optical/sight centerline in pre-aim space (-aim_hud_offset_pos) so ADS/PiP roll never shifts the eyebox!
    if (const attachable_hud_item* hi = item->HudItemData())
    {
        const u8 off_idx = item->GetCurrentHudOffsetIdx();
        if (off_idx > 0 && off_idx < hud_item_measures::m_hands_offset_type_size)
        {
            const Fvector& aim_pos = hi->m_measures.m_hands_offset[hud_item_measures::m_hands_offset_pos][off_idx];
            s_last_aim_pivot.set(-aim_pos.x, -aim_pos.y, 0.30f);
            s_has_aim_pivot = true;
        }
    }

    // Per-channel multipliers: 1.0 in hipfire (identical to v1.2), controlled & PiP-safe in ADS (0.0 when g_immersion_ads_wpn == 0)
    const float mult_roll = 1.f + ((is_pip_scope ? 0.34f : 0.44f) * ads_sc - 1.f) * z;
    const float mult_rot = 1.f + ((is_pip_scope ? 0.16f : 0.30f) * ads_sc - 1.f) * z;
    const float mult_xy = 1.f + ((is_pip_scope ? 0.15f : 0.34f) * ads_sc - 1.f) * z;
    const float mult_z = 1.f + ((is_pip_scope ? 0.22f : 0.38f) * ads_sc - 1.f) * z;

    // Step weapon springs strictly ONCE per render frame (safe for dual-hand / detector HUD items)
    if (Device.dwFrame != m_last_wpn_frame)
    {
        m_last_wpn_frame = Device.dwFrame;

        // Reset weapon springs cleanly when switching active weapon
        const u16 wpn_id = item->object().ID();
        if (wpn_id != m_last_wpn_id)
        {
            m_last_wpn_id = wpn_id;
            s_has_aim_pivot = false;
            m_wpn_yaw.Reset();
            m_wpn_pitch.Reset();
            m_wpn_roll.Reset();
            m_wpn_x.Reset();
            m_wpn_y.Reset();
            m_wpn_z.Reset();
        }

        const float mass = ComputeMassFactor(item);
        const float inv_sqrt_mass = 1.f / std::sqrt(mass);
        const float w_scale = clampr(g_immersion_wpn_scale, 0.f, 2.5f) * m_ui_blend;
        const float w_stiff = clampr(g_immersion_wpn_stiffness, 0.4f, 2.5f);
        const float w_damp = clampr(g_immersion_wpn_damping, 0.5f, 1.8f);

        const float amp = w_scale * mass;
        const float roll_amp = amp * clampr(g_immersion_wpn_roll, 0.f, 2.5f);

        // Movement-driven stride disruption ONLY while walking/strafing on ground in ADS (strictly 0.0 when standing still!)
        const float horiz_speed = std::sqrt(m_local_vel_ema.x * m_local_vel_ema.x + m_local_vel_ema.z * m_local_vel_ema.z);
        const float move_weight = m_prev_in_air ? 0.f : SmoothStep01(0.18f, 1.15f, horiz_speed);
        if (move_weight > 0.001f)
        {
            const float stride_omega = clampr(4.2f + horiz_speed * 2.15f, 4.5f, 10.5f);
            s_stride_phase += cdt * stride_omega;
            if (s_stride_phase > PI_MUL_2)
                s_stride_phase -= PI_MUL_2;
        }
        const float crouch_k = m_prev_crouch ? 0.62f : 1.0f;
        const float stride_ads = z * (ads_sc > 0.f ? 1.f : 0.f) * move_weight * crouch_k * amp;
        const float stride_roll = stride_ads * clampr(g_immersion_wpn_roll, 0.f, 2.5f);

        const float st_yaw = std::cos(s_stride_phase) * deg2rad(1.35f) * stride_ads;
        const float st_pitch = std::sin(2.f * s_stride_phase - 0.5f) * deg2rad(1.55f) * stride_ads;
        const float st_roll = std::sin(s_stride_phase) * deg2rad(3.20f) * stride_roll;
        const float st_x = std::sin(s_stride_phase) * 0.0080f * stride_ads;
        const float st_y = std::cos(2.f * s_stride_phase) * 0.0075f * stride_ads;
        const float st_z = -std::fabs(std::sin(s_stride_phase)) * 0.0040f * stride_ads;

        const float max_yaw = deg2rad(5.6f) * amp;
        const float max_pitch = deg2rad(4.2f) * amp;
        const float max_roll = deg2rad(11.5f) * roll_amp;

        const float tgt_yaw =
            -SoftClamp(m_yaw_vel_ema * 0.0360f * amp, max_yaw)
            - SoftClamp(m_local_vel_ema.x * deg2rad(0.36f) * amp, deg2rad(2.0f) * amp)
            + st_yaw;

        const float tgt_pitch =
            -SoftClamp(m_pitch_vel_ema * 0.0300f * amp, max_pitch)
            - SoftClamp(m_local_accel_ema.z * deg2rad(0.13f) * amp, deg2rad(1.7f) * amp)
            + st_pitch;

        // Metro-style axial pendulum roll (works both in hipfire and around optical axis in ADS):
        // Turning RIGHT (+yaw_vel) or strafing RIGHT (+local_vel.x) -> bottom lags LEFT (-roll) and catches up later.
        const float tgt_roll =
            -SoftClamp(m_yaw_vel_ema * 0.0880f * roll_amp, max_roll)
            - SoftClamp(m_local_vel_ema.x * deg2rad(0.85f) * roll_amp, deg2rad(4.8f) * roll_amp)
            + st_roll;

        const float tgt_x =
            -SoftClamp(m_yaw_vel_ema * 0.0115f * amp, 0.028f * amp)
            - SoftClamp(m_local_vel_ema.x * 0.0052f * amp, 0.026f * amp)
            + st_x;

        const float tgt_y =
            SoftClamp(m_pitch_vel_ema * 0.0085f * amp, 0.022f * amp)
            - SoftClamp(m_local_vel_ema.y * 0.0040f * amp, 0.022f * amp)
            + st_y;

        const float tgt_z =
            -SoftClamp(m_local_accel_ema.z * 0.0022f * amp, 0.024f * amp)
            - SoftClamp(m_local_vel_ema.z * 0.0020f * w_scale, 0.015f * w_scale)
            + st_z;

        // Slightly tighter, better-damped settle in ADS so sight picture recovers crisply after movement stops
        const float ads_stiff_boost = 1.f + 0.14f * z;
        const float ads_damp_boost = 1.f + 0.12f * z;

        const float omega_rot = 16.5f * w_stiff * ads_stiff_boost * inv_sqrt_mass;
        const float omega_roll = 10.8f * w_stiff * ads_stiff_boost * inv_sqrt_mass;
        const float omega_pos = 15.0f * w_stiff * ads_stiff_boost * inv_sqrt_mass;
        const float zeta_rot = clampr(0.62f * w_damp * ads_damp_boost, 0.42f, 1.35f);
        const float zeta_roll = clampr(0.58f * w_damp * ads_damp_boost, 0.40f, 1.35f);
        const float zeta_pos = clampr(0.68f * w_damp * ads_damp_boost, 0.45f, 1.35f);

        m_wpn_yaw.Step(tgt_yaw, omega_rot, zeta_rot, cdt);
        m_wpn_pitch.Step(tgt_pitch, omega_rot, zeta_rot, cdt);
        m_wpn_roll.Step(tgt_roll, omega_roll, zeta_roll, cdt);
        m_wpn_x.Step(tgt_x, omega_pos, zeta_pos, cdt);
        m_wpn_y.Step(tgt_y, omega_pos, zeta_pos, cdt);
        m_wpn_z.Step(tgt_z, omega_pos, zeta_pos, cdt);
    }

    if ((mult_roll <= 1e-4f && mult_rot <= 1e-4f && mult_xy <= 1e-4f && mult_z <= 1e-4f) || g_immersion_wpn_scale <= 1e-4f)
        return;

    // Smoothly interpolated safety clamps (strict PiP eyebox guard in full zoom even at high ADS scale)
    const float lim_yaw = deg2rad(8.0f + ((is_pip_scope ? 1.4f : 2.6f) - 8.0f) * z);
    const float lim_pitch = deg2rad(6.5f + ((is_pip_scope ? 1.3f : 2.4f) - 6.5f) * z);
    const float lim_roll = deg2rad(15.0f + ((is_pip_scope ? 5.2f : 6.8f) - 15.0f) * z);
    const float lim_x = 0.044f + ((is_pip_scope ? 0.0045f : 0.012f) - 0.044f) * z;
    const float lim_y_dn = 0.045f + ((is_pip_scope ? 0.0045f : 0.012f) - 0.045f) * z;
    const float lim_y_up = 0.032f + ((is_pip_scope ? 0.0040f : 0.010f) - 0.032f) * z;
    const float lim_z_dn = 0.038f + ((is_pip_scope ? 0.0075f : 0.014f) - 0.038f) * z;
    const float lim_z_up = 0.032f + ((is_pip_scope ? 0.0065f : 0.012f) - 0.032f) * z;

    const float w_imp_scale = clampr(g_immersion_wpn_scale, 0.f, 2.5f) * m_ui_blend;
    const float out_yaw = clampr(m_wpn_yaw.x * mult_rot, -lim_yaw, lim_yaw);
    const float out_pitch = clampr(m_wpn_pitch.x * mult_rot, -lim_pitch, lim_pitch);
    const float out_roll = clampr(m_wpn_roll.x * mult_roll, -lim_roll, lim_roll);
    const float out_x = clampr(m_wpn_x.x * mult_xy, -lim_x, lim_x);
    const float out_y = clampr(m_wpn_y.x * mult_xy * (w_imp_scale > 0.f ? 1.f : 0.f), -lim_y_dn, lim_y_up);
    const float out_z = clampr(m_wpn_z.x * mult_z, -lim_z_dn, lim_z_up);

    // Smoothly blend pivots from hipfire bore/grip to exact ADS optical centerline (zero PiP ocular drift!)
    const Fvector ads_sep_piv = s_has_aim_pivot ? Fvector{s_last_aim_pivot.x, s_last_aim_pivot.y, 0.24f} : Fvector{0.08f, -0.02f, 0.24f};
    const Fvector ads_roll_piv = s_has_aim_pivot ? Fvector{s_last_aim_pivot.x, s_last_aim_pivot.y, 0.32f} : Fvector{0.08f, -0.02f, 0.32f};

    Fvector sep_pivot{}, roll_pivot{};
    sep_pivot.lerp(Fvector{0.06f, -0.08f, 0.24f}, ads_sep_piv, z);
    roll_pivot.lerp(Fvector{0.095f, -0.055f, 0.36f}, ads_roll_piv, z);

    // 1. Yaw + Pitch + XYZ separation
    Fmatrix M_sep, tmp;
    M_sep.rotateX(out_pitch);
    tmp.rotateY(out_yaw);
    M_sep.mulA_43(tmp);
    Fvector rP{};
    M_sep.transform_dir(rP, sep_pivot);
    M_sep.c.set(sep_pivot).add(Fvector{out_x, out_y, out_z}).sub(rP);

    // 2. Metro-style axial roll strictly around bore (hipfire) or exact optical centerline (ADS/PiP)
    Fmatrix M_roll;
    M_roll.rotateZ(out_roll);
    Fvector rR{};
    M_roll.transform_dir(rR, roll_pivot);
    M_roll.c.set(roll_pivot).sub(rR);

    trans.mulB_43(M_sep);
    trans.mulB_43(M_roll);
}
