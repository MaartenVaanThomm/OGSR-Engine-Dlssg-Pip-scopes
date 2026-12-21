#include "stdafx.h"
#include "ImmersionMotion.h"
#include "ImmersionReplay.h"
#include "../Include/pip_dlssg_math.h"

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
#include "../xr_3da/Render.h"

#include <cmath>
#include <atomic>

// Global console variables (persisted automatically in user_ogsr.ltx via console_commands.cpp)
int g_immersion_motion{1};
int g_immersion_weight_scale{1};
float g_immersion_cam_scale{1.0f};
float g_immersion_wpn_scale{1.0f};
float g_immersion_wpn_roll{1.0f};
float g_immersion_wpn_stiffness{0.65f}; // hip only (Dec 2026: heavier than PR #8's 1.0)
float g_immersion_wpn_damping{1.3f}; // hip only (PR #8: 1.0)
float g_immersion_cam_stiffness{1.0f};
float g_immersion_ads_keep{0.0f};
int g_immersion_ads_wpn{1};
float g_immersion_ads_wpn_scale{0.75f};
int g_immersion_ads_lead{1};
float g_immersion_hip_turn{1.f};
float g_immersion_hip_turn_soft{0.35f};
float g_immersion_ads_damping{0.85f};
float g_immersion_ads_stiffness{1.2f};
float g_immersion_aim_settle{1.f};
float g_immersion_aim_settle_time{1.f};
float g_immersion_aim_mount{1.f};
float g_immersion_aim_pivot{0.3f};
float g_immersion_ads_push{1.f};
float g_immersion_ads_push_pitch{1.f};
float g_immersion_ads_breath{1.f};
int g_pip_kick_axes{1};
float g_immersion_aim_mount_time{1.f};
int g_pip_aim_path_log{0};
int g_pip_romeo_motion{1};
int g_pip_romeo_support{1};
int g_pip_romeo_momentum{1};
int g_pip_romeo_pan{1};
int g_pip_scope_axis{1};
int g_pip_trigger_pivot{1};
float g_pip_return_speed{1.35f};
float g_pip_rebound{.12f};
int g_pip_romeo_366{1};
float g_pip_brake{1.f};
float g_pip_blackout{1.f};
float g_pip_walk_optics{1.f};
float g_pip_move_blur{.55f};
float g_pip_move_time{.16f};
float g_pip_shot_blur{.80f};
float g_pip_shot_time{.22f};
int g_pip_springs{1};
float g_pip_move_threshold{.5f};
float g_pip_turn_stiffness{romeohands::DefaultTurnStiffness};
float g_pip_roll_stiffness{romeohands::DefaultRollStiffness};
static std::atomic<u32> g_romeo_trace_frame{u32(-1)};
bool TracePipFrame(u32 frame)
{
    return g_romeo_trace_frame.load(std::memory_order_relaxed) == frame;
}

struct PipMouseSample
{
    int dx{}, dy{};
    unsigned events{};
    float yaw{}, pitch{};
    romeoads::AimInput input{};
};
static PipMouseSample mousePan{};
void RecordPipMouse(int dx, int dy, float yawDelta, float pitchDelta)
{
    mousePan.dx += dx;
    mousePan.dy += dy;
    mousePan.input.Record(yawDelta,pitchDelta);
    mousePan.yaw += yawDelta;
    mousePan.pitch += pitchDelta;
    ++mousePan.events;
}
int g_pip_romeo_glass{1};
int g_pip_romeo_field{1};
Fvector g_immersion_kick_shoulder{0.f, -0.10f, -0.10f};
bool g_immersion_hinge_info_req{false};
int g_immersion_shot_axis{0};
float g_pip_aim_align{3.0f};
float g_pip_kick{1.0f};

namespace
{
using ImmersionReplay::Channel;
inline float ReadImmersionFloat(float value, float defaultValue, float minValue, float maxValue)
{
    if (!std::isfinite(value))
        return defaultValue;
    return clampr(value, minValue, maxValue);
}

inline float SmoothStep01(float edge0, float edge1, float x)
{
    if (edge1 <= edge0)
        return (x >= edge1) ? 1.f : 0.f;
    float t = clampr((x - edge0) / (edge1 - edge0), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

inline float SoftClamp(Channel channel, float value, float limit, bool record = true)
{
    const float limited = limit <= 1e-5f ? 0.f : limit * std::tanh(value / limit);
    if (record)
        ImmersionReplay::LogSoftClamp(channel, value, limited);
    return limited;
}

// Shot kick spring: ~5.4 Hz, underdamped -- peaks ~40 ms after the shot, swings past rest and bounces about twice
// before it settles (~0.4 s), like the eyepiece of a rifle that has just fired.
constexpr float kKickOmega = 34.f;
constexpr float kKickZeta = 0.32f;
// [Dec 2026] g_pip_kick_axes 1: each kick axis springs back at its own rate (z, y, x, pitch, yaw, roll), so the weapon
// comes back along a curving path and the lens shadow comes and goes from different sides; peaks stay the same.
// Pitch keeps the base spring, the sideways axes are slower and less damped. 0 = one spring for all (before).
constexpr float kKickAxisOmega[6] = {36.f, 30.f, 22.f, 34.f, 21.f, 26.f};
constexpr float kKickAxisZeta[6] = {0.40f, 0.32f, 0.28f, 0.32f, 0.27f, 0.30f};
inline float KickOmega(int axis) { return g_pip_kick_axes ? kKickAxisOmega[axis] : kKickOmega; }
inline float KickZeta(int axis) { return g_pip_kick_axes ? kKickAxisZeta[axis] : kKickZeta; }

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

    float x1 = 0.f;
    float v1 = 0.f;
    pipdlssg::AnalyticDampedSpringStep(x, v, target, omega, zeta, dt, x1, v1);

    if (!_valid(x1) || !_valid(v1))
    {
        Reset();
        return 0.f;
    }

    x = x1;
    v = v1;
    return x;
}

CImmersionMotion& CImmersionMotion::Get()
{
    static CImmersionMotion instance;
    return instance;
}

int CImmersionMotion::SlotForItem(const CHudItem* item) const
{
    if (!item || !g_player_hud)
        return -1;
    for (int i = 0; i < 2; ++i)
    {
        const attachable_hud_item* att = g_player_hud->attached_item((u16)i);
        if (att && att->m_parent_hud_item == item)
            return i;
    }
    return -1;
}

void CImmersionMotion::Reset()
{
    m_initialized = false;
    m_hands = HandState{};
    m_guide = GuideState{};
    // R7: the hook-time anchor is intentionally left alone -- the next hook call measures the real
    // gap since the last one and re-inits on a true discontinuity (> 0.25 s).
    m_last_actor_ptr = nullptr;
    m_last_actor_id = u16(-1);

    m_prev_yaw = 0.f;
    m_prev_pitch = 0.f;
    m_prev_pos.set(0.f, 0.f, 0.f);
    m_prev_local_vel.set(0.f, 0.f, 0.f);
    m_prev_in_air = false;
    m_prev_crouch = false;
    m_prev_landing = false;
    m_peak_air_down_speed = 0.f;
    m_landing_armed = false;

    m_yaw_vel_ema = 0.f;
    m_pitch_vel_ema = 0.f;
    m_local_vel_ema.set(0.f, 0.f, 0.f);
    m_local_accel_ema.set(0.f, 0.f, 0.f);
    m_move_mem.set(0.f, 0.f, 0.f);
    m_turn_mem_yaw = 0.f;
    m_turn_mem_pitch = 0.f;
    m_ads_blend = 0.f;
    m_ui_blend = 1.f;

    m_cam_roll.Reset();
    m_cam_pitch.Reset();
    m_cam_y.Reset();
    m_cam_surge.Reset();
    m_cam_lat.Reset();

    for (auto& s : m_wpn)
    {
        s.yaw.Reset();
        s.pitch.Reset();
        s.roll.Reset();
        s.x.Reset();
        s.y.Reset();
        s.z.Reset();
        s.last_frame = u32(-1);
        s.last_item_id = u16(-1);
        s.has_aim_pivot = false;
        s.stride_phase = 0.f;
        s.sway_world.identity();
        s.sway_valid = false;
        s.ResetExtras();
    }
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

    const float fixedDt = ImmersionReplay::FixedDt();
    if (Device.Paused() || (fixedDt == 0.f && dt <= 1e-6f))
        return;

    // R7: the hook runs on the scheduler with integer-ms dt (which can be 0), not every render frame.
    // Measure real elapsed time between hook calls here (S1's intent; u32 ms subtraction is wrap-safe)
    // and use it for all derivatives and EMAs. Only spring stepping uses the clamped value.
    // The passed dt is ignored beyond the guard above.
    const u32 now_ms = Device.dwTimeGlobal;
    const float hook_dt = float(now_ms - m_last_hook_time_ms) / 1000.f;
    const bool same_tick = fixedDt == 0.f && hook_dt < 0.0005f && m_initialized;

    // S1: real elapsed time for derivatives and smoothing; the clamped value only steps the springs.
    const float rdt = fixedDt > 0.f ? fixedDt : _max(hook_dt, 1e-6f);
    const float cdt = fixedDt > 0.f ? fixedDt : clampr(hook_dt, 0.0005f, 0.05f);
    const Fvector cur_pos = actor->XFORM().c;
    const u32 mstate = actor->MovingState();
    const bool ui_open = (g_hud && HUD().GetUI() && HUD().GetUI()->MainInputReceiver() != nullptr);

    // Detect level change, save load, actor respawn/recreate or teleport -> clean re-init without impulse spike.
    // The actor pointer catches same-level quick loads that reuse the actor ID within metres and frames (S6).
    // Reinit on real discontinuities only: a 1-2 frame scheduler gap must NOT reset anything (R7).
    const bool need_reinit = !m_initialized || (actor != m_last_actor_ptr) || (actor->ID() != m_last_actor_id) || (cur_pos.distance_to_sqr(m_prev_pos) > 6.25f) ||
        (fixedDt == 0.f && hook_dt > 0.25f);

    if (need_reinit)
    {
        Reset();
        m_initialized = true;
        m_last_actor_ptr = actor;
        m_last_actor_id = actor->ID();
        m_last_hook_time_ms = now_ms;
        m_prev_yaw = cam->yaw;
        m_prev_pitch = cam->pitch;
        m_prev_pos = cur_pos;
        m_prev_crouch = (mstate & mcCrouch) != 0;
        m_prev_landing = (mstate & (mcLanding | mcLanding2)) != 0;
        return;
    }

    m_last_hook_time_ms = now_ms;

    // A fixed step is charged at most once per rendered frame. Other scheduler
    // calls still apply the current spring position and keep the real-time anchor fresh.
    if (!same_tick && (fixedDt == 0.f || ImmersionReplay::TakeFixedCameraStep()))
    {
        ImmersionReplay::BeginCameraSample(cdt);
        // 1. Angular camera velocities (rad/s) directly from camera yaw/pitch -> 0 ms aim input lag
        float raw_yaw_vel = angle_difference_signed(cam->yaw, m_prev_yaw) / rdt;
        float raw_pitch_vel = angle_difference_signed(cam->pitch, m_prev_pitch) / rdt;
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

        const float a_ang = EmaAlpha(rdt, 0.018f);
        m_yaw_vel_ema += (raw_yaw_vel - m_yaw_vel_ema) * a_ang;
        m_pitch_vel_ema += (raw_pitch_vel - m_pitch_vel_ema) * a_ang;
        const float a_mem = EmaAlpha(rdt, 0.45f); // "a moment ago": aim-in approach error, kick spread
        m_turn_mem_yaw += (raw_yaw_vel - m_turn_mem_yaw) * a_mem;
        m_turn_mem_pitch += (raw_pitch_vel - m_turn_mem_pitch) * a_mem;

        // 2. Horizontal world velocity projected into flat camera basis (right / forward)
        Fvector world_vel{};
        world_vel.sub(cur_pos, m_prev_pos);
        world_vel.div(rdt);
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

        const float a_vel = EmaAlpha(rdt, 0.040f);
        m_local_vel_ema.lerp(m_local_vel_ema, local_vel, a_vel);
        m_move_mem.lerp(m_move_mem, local_vel, a_mem);

        Fvector raw_accel{};
        raw_accel.sub(m_local_vel_ema, m_prev_local_vel);
        raw_accel.div(rdt);
        m_prev_local_vel = m_local_vel_ema;

        clamp(raw_accel.x, -18.f, 18.f);
        clamp(raw_accel.y, -24.f, 24.f);
        clamp(raw_accel.z, -18.f, 18.f);

        const float a_acc = EmaAlpha(rdt, 0.050f);
        m_local_accel_ema.lerp(m_local_accel_ema, raw_accel, a_acc);

        // 3. Smooth ADS & UI attenuation factors (critical for True PiP Scopes eyebox stability!).
        // Computed before the impulses so one-shot kicks use the same ADS attenuation as the targets (S2).
        float target_ads = actor->IsZoomAimingMode() ? 1.f : 0.f;
        bool is_3dss_pip_scope = false;
        if (const auto* wpn = smart_cast<const CWeapon*>(actor->inventory().ActiveItem()))
        {
            is_3dss_pip_scope = wpn->IsScopeAttached() && wpn->Is3dssEnabled();
            const float zf = wpn->GetZRotatingFactor();
            if (zf > target_ads)
                target_ads = zf;
            if (wpn->IsZoomed() && target_ads < 0.01f)
                target_ads = 1.f;
        }
        // Track fast when entering ADS (instant eyebox stabilization), smooth when leaving
        const float ads_tau = (target_ads > m_ads_blend) ? 0.025f : 0.08f;
        m_ads_blend += (target_ads - m_ads_blend) * EmaAlpha(rdt, ads_tau);
        clamp(m_ads_blend, 0.f, 1.f);

        // S8: a dialog owning the cursor stills the hands completely, not to 15%
        const float ui_tgt = ui_open ? 0.f : 1.0f;
        m_ui_blend += (ui_tgt - m_ui_blend) * EmaAlpha(rdt, 0.06f);

        const float ads_keep = is_3dss_pip_scope ? 0.f : ReadImmersionFloat(g_immersion_ads_keep, 0.0f, 0.0f, 0.35f);
        const float cam_ads_mult = 1.f - SmoothStep01(0.0f, 0.85f, m_ads_blend) * (1.f - ads_keep);

        // 4. Landing & crouch transition detection (smooth velocity impulses, zero hard snaps)
        auto* mv = actor->character_physics_support() ? actor->character_physics_support()->movement() : nullptr;
        const bool in_air = mv ? (mv->Environment() == CPHMovementControl::peInAir) : ((mstate & (mcFall | mcJump)) != 0);
        // Tylko probka ruchu. Romeo nie korzysta ze sprezyn i mnoznikow poprzedniego ADS.
        const bool on_ladder = mv && (mv->Environment() == CPHMovementControl::peAtWall);
        const bool is_landing = (mstate & (mcLanding | mcLanding2)) != 0;
        const bool is_crouch = (mstate & mcCrouch) != 0;

        // S2: one-shot kicks scale with the user scales -- 0 means no kick, not the same kick.
        // Roll kicks additionally respect g_immersion_wpn_roll 0. Camera kicks use the same ADS
        // attenuation as the continuous targets (computed above).
        const float cam_imp = ReadImmersionFloat(g_immersion_cam_scale, 1.0f, 0.f, 2.5f) * cam_ads_mult;
        const float wpn_imp = ReadImmersionFloat(g_immersion_wpn_scale, 1.0f, 0.f, 2.5f);
        const float roll_imp = wpn_imp * ReadImmersionFloat(g_immersion_wpn_roll, 1.0f, 0.f, 2.5f);

        if (in_air && !on_ladder)
        {
            if (-local_vel.y > m_peak_air_down_speed)
                m_peak_air_down_speed = -local_vel.y;
            m_landing_armed = true; // S3: arm while airborne, fire at most once below
        }
        else
        {
            // S3: single landing edge. A hard slope contact can set mcLanding while the controller
            // still reports peInAir; the old code fired on that edge and again on leaving the air.
            // Grabbing a ladder (peAtWall) disarms without firing -- it is not a landing.
            const bool left_air = m_prev_in_air && !in_air;
            if (m_landing_armed && !on_ladder && ((left_air && m_peak_air_down_speed > 1.8f) || (is_landing && !m_prev_landing)))
            {
                float impact = m_peak_air_down_speed;
                if (mv && mv->GetContactSpeed() > impact)
                    impact = mv->GetContactSpeed();
                const float strength = clampr((impact - 1.5f) / 6.5f, 0.20f, 1.35f);

                // Camera knee compression + slight forward head nod
                m_cam_y.Impulse(-0.42f * strength * cam_imp);
                m_cam_pitch.Impulse(deg2rad(18.0f) * strength * cam_imp);
                m_cam_roll.Impulse(deg2rad(5.0f) * strength * cam_imp * ((m_local_vel_ema.x >= 0.f) ? -1.f : 1.f));

                // Heavy weapon drop & nose dip in hands (actor-global event -> all slots)
                for (auto& s : m_wpn)
                {
                    s.y.Impulse(-0.20f * strength * wpn_imp);
                    s.pitch.Impulse(deg2rad(26.0f) * strength * wpn_imp);
                    s.roll.Impulse(deg2rad(-14.0f) * strength * roll_imp);
                    s.z.Impulse(-0.045f * strength * wpn_imp);
                }
            }
            m_landing_armed = false;
            if (!in_air)
                m_peak_air_down_speed = 0.f;
        }

        if (is_crouch != m_prev_crouch)
        {
            if (is_crouch)
            {
                // Dropping into crouch: compact downward settle
                m_cam_y.Impulse(-0.16f * cam_imp);
                m_cam_pitch.Impulse(deg2rad(7.5f) * cam_imp);
                for (auto& s : m_wpn)
                {
                    s.y.Impulse(-0.09f * wpn_imp);
                    s.pitch.Impulse(deg2rad(10.0f) * wpn_imp);
                    s.roll.Impulse(deg2rad(-9.0f) * roll_imp);
                }
            }
            else
            {
                // Standing up: subtle upward heave
                m_cam_y.Impulse(0.11f * cam_imp);
                m_cam_pitch.Impulse(deg2rad(-4.5f) * cam_imp);
                for (auto& s : m_wpn)
                {
                    s.y.Impulse(0.06f * wpn_imp);
                    s.pitch.Impulse(deg2rad(-7.0f) * wpn_imp);
                    s.roll.Impulse(deg2rad(6.0f) * roll_imp);
                }
            }
        }

        m_prev_in_air = in_air;
        m_prev_landing = is_landing;
        m_prev_crouch = is_crouch;

        // 5. Step camera 2nd-order springs
        const float c_stiff = ReadImmersionFloat(g_immersion_cam_stiffness, 1.0f, 0.4f, 2.5f);
        const float cam_scale = ReadImmersionFloat(g_immersion_cam_scale, 1.0f, 0.f, 2.5f) * cam_ads_mult;

        // Horizon roll: mouse turn banking and strafe lean.
        const bool is_unarmed = (actor->inventory().ActiveItem() == nullptr);
        const float turn_boost = is_unarmed ? 1.45f : 1.0f;
        const float roll_from_strafe = -SoftClamp(Channel::CamRoll, m_local_vel_ema.x * deg2rad(0.36f), deg2rad(2.00f));
        const float roll_from_turn = -SoftClamp(Channel::CamRoll, m_yaw_vel_ema * deg2rad(0.72f) * turn_boost, deg2rad(2.25f) * (is_unarmed ? 1.32f : 1.0f));
        const float tgt_cam_roll = (roll_from_strafe + roll_from_turn) * cam_scale;
        const float tgt_cam_lat = SoftClamp(Channel::CamLat, m_yaw_vel_ema * 0.0052f * turn_boost, 0.013f * turn_boost) * cam_scale;

        // Braking/acceleration pitch & surge (e.g. abrupt stop from sprint: soft nose dive & forward lean)
        // X-Ray sign: positive dangle.x dips camera nose DOWN
        float tgt_cam_pitch = 0.f;
        float tgt_cam_surge = 0.f;
        if (m_local_accel_ema.z < -1.0f)
        {
            const float decel = (-m_local_accel_ema.z) - 1.0f;
            tgt_cam_pitch = SoftClamp(Channel::CamPitch, decel * deg2rad(0.14f), deg2rad(1.85f)) * cam_scale;
            tgt_cam_surge = SoftClamp(Channel::CamSurge, decel * 0.0020f, 0.024f) * cam_scale;
        }
        else if (m_local_accel_ema.z > 1.2f)
        {
            const float accel = m_local_accel_ema.z - 1.2f;
            tgt_cam_pitch = -SoftClamp(Channel::CamPitch, accel * deg2rad(0.08f), deg2rad(0.95f)) * cam_scale;
            tgt_cam_surge = -SoftClamp(Channel::CamSurge, accel * 0.0012f, 0.014f) * cam_scale;
        }

        // Smooth, well-damped springs (zeta >= 0.74 -> tactile settle, zero jitter for DLSS-G Optical Flow)
        const float roll_omega = (is_unarmed ? 9.6f : 10.2f) * c_stiff;
        const float roll_zeta = is_unarmed ? 0.74f : 0.76f;
        m_cam_roll.Step(tgt_cam_roll, roll_omega, roll_zeta, cdt);
        ImmersionReplay::LogSpring(Channel::CamRoll, tgt_cam_roll, m_cam_roll.x, m_cam_roll.v);
        m_cam_pitch.Step(tgt_cam_pitch, 10.0f * c_stiff, 0.78f, cdt);
        ImmersionReplay::LogSpring(Channel::CamPitch, tgt_cam_pitch, m_cam_pitch.x, m_cam_pitch.v);
        m_cam_y.Step(0.f, 11.5f * c_stiff, 0.76f, cdt);
        ImmersionReplay::LogSpring(Channel::CamY, 0.f, m_cam_y.x, m_cam_y.v);
        m_cam_surge.Step(tgt_cam_surge, 9.5f * c_stiff, 0.82f, cdt);
        ImmersionReplay::LogSpring(Channel::CamSurge, tgt_cam_surge, m_cam_surge.x, m_cam_surge.v);
        m_cam_lat.Step(tgt_cam_lat, 9.8f * c_stiff, 0.78f, cdt);
        ImmersionReplay::LogSpring(Channel::CamLat, tgt_cam_lat, m_cam_lat.x, m_cam_lat.v);
    }

    // 6. Apply camera springs to point & dangle (consumed immediately by C->Update -> ApplyDevice -> OnCameraUpdated)
    // Fade residual spring motion too, so fully aimed PiP has a stationary camera.
    const auto* active_wpn = smart_cast<const CWeapon*>(actor->inventory().ActiveItem());
    const bool pip = active_wpn && active_wpn->IsScopeAttached() && active_wpn->Is3dssEnabled();
    if (pip && active_wpn->HasPipModelBlend())
    {
        const auto& c = active_wpn->PipMotion().frame.camera;
        const float scale = ReadImmersionFloat(g_immersion_cam_scale, 1.f, 0.f, 2.5f);
        dangle.x += c.pitch * scale;
        dangle.y += c.yaw * scale;
        dangle.z += c.roll * scale;
        ImmersionReplay::LogOutput(Channel::CamPitch, c.pitch, c.pitch * scale);
        ImmersionReplay::LogOutput(Channel::CamRoll, c.roll, c.roll * scale);
        return;
    }
    const float keep = pip ? 0.f : ReadImmersionFloat(g_immersion_ads_keep, 0.f, 0.f, 0.35f);
    const float apply_mult = (1.f - SmoothStep01(0.f, 0.85f, m_ads_blend) * (1.f - keep)) *
        (ReadImmersionFloat(g_immersion_cam_scale, 1.0f, 0.f, 2.5f) > 0.f ? 1.f : 0.f);

    if (apply_mult > 1e-4f)
    {
        const float sy = std::sin(cam->yaw);
        const float cy = std::cos(cam->yaw);
        const Fvector flat_fwd{sy, 0.f, cy};
        const Fvector flat_right{cy, 0.f, -sy};

        const float out_pitch = clampr(m_cam_pitch.x * apply_mult, -deg2rad(4.0f), deg2rad(5.0f));
        const float out_roll = clampr(m_cam_roll.x * apply_mult, -deg2rad(4.2f), deg2rad(4.2f));
        const float out_y = clampr(m_cam_y.x * apply_mult, -0.075f, 0.045f);
        const float out_surge = clampr(m_cam_surge.x * apply_mult, -0.025f, 0.032f);
        const float out_lat = clampr(m_cam_lat.x * apply_mult, -0.022f, 0.022f);

        ImmersionReplay::LogOutput(Channel::CamPitch, m_cam_pitch.x * apply_mult, out_pitch);
        ImmersionReplay::LogOutput(Channel::CamRoll, m_cam_roll.x * apply_mult, out_roll);
        ImmersionReplay::LogOutput(Channel::CamY, m_cam_y.x * apply_mult, out_y);
        ImmersionReplay::LogOutput(Channel::CamSurge, m_cam_surge.x * apply_mult, out_surge);
        ImmersionReplay::LogOutput(Channel::CamLat, m_cam_lat.x * apply_mult, out_lat);

        dangle.x += out_pitch;
        dangle.z += out_roll;
        point.y += out_y;
        point.mad(flat_fwd, out_surge);
        point.mad(flat_right, out_lat);
    }
}

// UpdateCL aktora oblicza kosci przed aktualizacja HUD. Odczyt bez modyfikacji
// szkieletu i bez dodatkowego CalculateBones w przebiegu renderowania.
static romeohands::ArmMount ReadActorArms(CActor* actor, const Fmatrix& view)
{
    using namespace romeohands;
    auto* skeleton = actor->Visual() ? actor->Visual()->dcast_PKinematics() : nullptr;
    if (!skeleton)
        return {};
    const auto point = [&](const shared_str& name, Vec& dest) {
        const u16 id = skeleton->LL_BoneID(name);
        if (id == BI_NONE)
            return false;
        Fvector v;
        actor->XFORM().transform_dir(v,skeleton->LL_GetTransform(id).c);
        Fvector origin = actor->XFORM().c;
        origin.sub(Device.vCameraPosition).sub(view.c);
        v.add(origin);
        if (!_valid(v))
            return false;
        dest = {v.dotproduct(view.i),v.dotproduct(view.j),v.dotproduct(view.k)};
        return true;
    };
    static const shared_str right[]{"bip01_r_upperarm","bip01_r_clavicle","r_upperarm","r_clavicle"};
    static const shared_str left[]{"bip01_l_upperarm","bip01_l_clavicle","l_upperarm","l_clavicle"};
    for (int i=0; i<4; ++i)
    {
        ArmMount sample{};
        sample.source = i+1;
        if (point(right[i],sample.right) && point(left[i],sample.left) && sample.Valid())
            return sample;
    }
    return {};
}

// Kosc spustu w modelu broni. Jej poczatek jest w ukladzie przedmiotu,
// a obrot HUD dziala przed macierza przedmiotu. Potrzebne jest pelne
// przeksztalcenie punktu, razem z przesunieciem uchwytu modelu.
static const char* PipTriggerPoint(IKinematics* model, const Fmatrix& frame, Fvector& pivot)
{
    if (!model)
        return nullptr;
    static const shared_str names[]{"spusk","trigger","trigger_jnt"};
    for (const auto& name : names)
    {
        const u16 id = model->LL_BoneID(name);
        if (id == BI_NONE)
            continue;
        Fvector point;
        frame.transform_tiny(point,model->LL_GetTransform(id).c);
        if (_valid(point))
        {
            pivot.set(point);
            return name.c_str();
        }
    }
    return nullptr;
}

static const char* ComposePipPan(CHudItem* item, const romeohands::PanMotion& pan, float amount, bool scopeAxis,
                          Fmatrix& local, Fvector& pivot, Fvector& axis)
{
    const char* source = "aim";
    pivot.set(.08f,-.02f,.24f);
    axis.set(.08f,-.02f,.32f);
    const auto* hi = item->HudItemData();
    Fmatrix frame;
    Fvector hand{};
    bool found = false;
    // Tak jak w bazie, przy braku kosci uzyj osi z pozy celowania.
    if (scopeAxis && hi)
    {
        const u8 idx = item->GetCurrentHudOffsetIdx();
        if (idx > 0 && idx < hud_item_measures::m_hands_offset_type_size)
        {
            const auto& offsets = hi->m_measures.m_hands_offset;
            const auto& pos = offsets[hud_item_measures::m_hands_offset_pos][idx];
            const auto& rot = offsets[hud_item_measures::m_hands_offset_rot][idx];
            Fmatrix R, part, inv;
            R.rotateX(rot.x);
            part.rotateY(rot.y);
            R.mulA_43(part);
            part.rotateZ(rot.z);
            R.mulA_43(part);
            inv.invert(R);
            inv.transform_dir(pivot,Fvector{-pos.x,-pos.y,.24f});
            inv.transform_dir(axis,Fvector{-pos.x,-pos.y,.32f});
        }
    }
    if (hi && g_player_hud->item_frame_in_trans(hi->m_attach_place_idx,frame,hand,found))
    {
        if (found && _valid(hand))
        {
            pivot.set(hand);
            source = "hand";
        }
        if (pan.triggerPivot)
        {
            if (const char* trigger = PipTriggerPoint(hi->m_model,frame,pivot))
                source = trigger;
        }
        // Takze przy osi spustu odczytaj punkt lufy dla niezaleznego przechylu.
        if (hi->m_model && hi->m_measures.m_prop_flags.test(hud_item_measures::e_fire_point))
        {
            Fvector tip{}, bore{};
            hi->m_model->LL_GetTransform(hi->m_measures.m_fire_bone).transform_tiny(tip,hi->m_measures.m_fire_point_offset);
            frame.transform_tiny(bore,tip);
            if (_valid(bore))
            {
                axis.set(bore.x,bore.y,axis.z);
                if (!pan.triggerPivot && found && _valid(hand))
                    pivot.lerp(hand,bore,ReadImmersionFloat(g_immersion_aim_pivot,.3f,0.f,1.f));
            }
        }
    }

    Fmatrix turn, yaw;
    turn.rotateX(pan.elevation*amount);
    yaw.rotateY(pan.heading*amount);
    turn.mulA_43(yaw);
    romeohands::AnchorPan(turn,pivot);
    if (!pan.triggerPivot)
        turn.c.z += pan.z*amount;
    romeohands::ApplyBoreRoll(turn,axis,pan.roll*amount);
    local.mulB_43(turn);
    return pan.triggerPivot ? source : "legacy";
}

void CImmersionMotion::UpdateWeapon(CHudItem* item, CActor* actor, Fmatrix& trans, const Fmatrix& hudView, float hudRoll, Fmatrix* pipRest)
{
    const int slot = SlotForItem(item);
    if (slot < 0)
        return;
    SWeaponSlot& S = m_wpn[slot];
    if (slot == 0)
    {
        shader_exports.set_custom_params("s3ds_pip_turn_eye", Fvector4{0.f,0.f,0.f,1.f});
        shader_exports.set_custom_params("s3ds_pip_walk", Fvector4{});
    }

    if (!IsEnabled() || !item || !actor || !m_initialized)
    {
        S.sway_valid = false;
        return;
    }

    // S6: actor recreated (level load / quick load reusing the ID) or camera left first-eye
    // (third person, holder) -> drop everything; the camera path re-inits on return.
    if (actor != m_last_actor_ptr || !actor->g_Alive() || actor->active_cam() != eacFirstEye)
    {
        S.sway_valid = false;
        if (actor != m_last_actor_ptr || (actor && actor->active_cam() != eacFirstEye))
            Reset();
        return;
    }

    // R7: the HUD runs on render frames while the hook runs on the scheduler, so step/apply while
    // the last hook call is fresh (< 0.25 s) instead of dropping a frame. Beyond that the EMAs are
    // stale: trans stays unswayed and the slot is invalidated (a stale W must never meet an
    // unswayed transform in setup_firedeps).
    const float fixedDt = ImmersionReplay::FixedDt();
    if ((fixedDt == 0.f && Device.dwTimeGlobal - m_last_hook_time_ms >= 250) || Device.Paused())
    {
        S.sway_valid = false;
        return;
    }

    const float cdt = fixedDt > 0.f ? fixedDt : clampr(Device.fTimeDelta, 0.0005f, 0.05f);
    const bool recordWeapon = ImmersionReplay::Recording() && actor->inventory().ActiveItem() == &item->item();

    // PiP. Wejscie z kamery FirstEye, lokalny ruch HUD i osobna odpowiedz
    // obu dloni po animacji kosci. Bez drugiej kamery sledzacej widok.
    if (item->HasPipModelBlend())
    {
        using namespace romeohands;
        const auto& pose = item->PipMotion().frame.pose;
        const float k = ReadImmersionFloat(g_immersion_wpn_scale,1.f,0.f,2.5f)*m_ui_blend;
        const float amount = item->PipModelBlend()*k;

        const bool freeHands = g_player_hud && g_player_hud->script_anim_part == u8(-1) && !g_player_hud->script_anim_item_model;
        if (slot == 0 && freeHands)
        {
            auto& guide = m_guide;
            const auto* camera = actor->cam_FirstEye();
            const u16 id = item->object().ID();
            if (guide.frame != Device.dwFrame || guide.id != id)
            {
                const float dt = fixedDt > 0.f ? fixedDt : clampr(Device.fTimeDelta,0.f,.05f);
                const float y = angle_difference_signed(guide.yaw,camera->yaw);
                const float p = angle_difference_signed(guide.pitch,camera->pitch);
                const bool scopeAxis = g_pip_scope_axis != 0;
                const bool base366 = !scopeAxis && g_pip_romeo_366 != 0;
                // Tryb 2 nie dodaje drugiego obrotu w nadgarstkach.
                const int mode = scopeAxis ? 2 :
                    (!base366 && g_pip_romeo_support && g_pip_romeo_momentum && g_immersion_ads_wpn ? g_pip_romeo_pan : 0);
                guide.reset = guide.scopeAxis != scopeAxis || guide.base366 != base366 || guide.mode != mode ||
                              guide.id != id || Device.dwFrame-guide.frame > 1u ||
                              (fixedDt == 0.f && Device.fTimeDelta > .1f) ||
                              (((!base366 && !scopeAxis) || !mousePan.events) && (_abs(y) > .65f || _abs(p) > .65f));
                guide.scopeAxis = scopeAxis;
                guide.base366 = base366;
                guide.mode = mode;
                if (guide.reset)
                {
                    guide.response = Guidance{};
                    guide.pan = PanMotion{};
                    guide.brake = Brake{};
                    guide.blur = guide.movement = {};
                    guide.focusGate = {};
                }
                // Optyka nadal dostaje ruch myszy. Nie zmieniaj trybu prowadzenia
                // na starszy i nie zeruj ostrosci po przelaczeniu sprezyn.
                const bool springs = g_pip_springs != 0;
                if (springs != guide.pan.enabled)
                {
                    guide.pan.SetEnabled(springs);
                    guide.brake = Brake{};
                    guide.response.horizontal = guide.response.vertical = guide.response.panSide = 0.f;
                }
                guide.id = id;
                guide.yaw = camera->yaw;
                guide.pitch = camera->pitch;
                const float invTime = dt > .00001f && !guide.reset ? 1.f/dt : 0.f;
                guide.yawRate = y*invTime;
                guide.pitchRate = p*invTime;
                const u32 move = actor->MovingState();
                const int side = (move & mcLStrafe) ? -1 : ((move & mcRStrafe) ? 1 : 0);
                const bool follow = springs && !mode;
                guide.response.Step(dt,follow ? guide.yawRate : 0.f,follow ? guide.pitchRate : 0.f,side);
                guide.moving = !m_prev_in_air && actor->AnyMove();
                const auto input = guide.reset ? romeoads::AimInput{} : mousePan.input;
                guide.mass = 3.5f;
                if (const auto* w = smart_cast<const CWeapon*>(item); g_immersion_weight_scale && w)
                {
                    const float m = w->Weight();
                    if (_valid(m) && m > 0.f)
                        guide.mass = m;
                }
                if (springs && guide.mode)
                {
                    PanSettings cfg{};
                    cfg.mass = ComputeMassFactor(item);
                    cfg.triggerPivot = scopeAxis && g_pip_trigger_pivot != 0;
                    cfg.turnStiffness = ReadImmersionFloat(g_pip_turn_stiffness,DefaultTurnStiffness,.5f,2.5f);
                    cfg.rollStiffness = ReadImmersionFloat(g_pip_roll_stiffness,DefaultRollStiffness,0.f,2.5f);
                    cfg.mouseX = input.horizontal;
                    cfg.mouseY = input.vertical;
                    const float speed = ReadImmersionFloat(g_pip_return_speed,1.35f,0.f,2.5f);
                    cfg.returnSpeed = speed > 0.f ? clampr(speed,.5f,2.5f) : 0.f;
                    cfg.rebound = ReadImmersionFloat(g_pip_rebound,.12f,0.f,.25f);
                    if (scopeAxis)
                        cfg.amplitude = k;
                    cfg.stiffness = ReadImmersionFloat(g_immersion_ads_stiffness,1.2f,.4f,2.5f);
                    cfg.damping = ReadImmersionFloat(g_immersion_ads_damping,.85f,.3f,1.2f);
                    cfg.scale = ReadImmersionFloat(g_immersion_ads_wpn_scale,.75f,0.f,2.f);
                    cfg.roll = ReadImmersionFloat(g_immersion_wpn_roll,1.f,0.f,2.5f);
                    cfg.push = ReadImmersionFloat(g_immersion_ads_push,1.f,0.f,3.f);
                    cfg.pitchPush = ReadImmersionFloat(g_immersion_ads_push_pitch,1.f,-3.f,3.f);
                    cfg.lead = g_immersion_ads_lead ? 1.f : -1.f;
                    if (scopeAxis)
                    {
                        if (!g_immersion_ads_wpn || k <= 1e-4f)
                            cfg.scale = 0.f;
                        guide.pan.Step(cdt,m_yaw_vel_ema,m_pitch_vel_ema,cfg);
                    }
                    else
                        guide.pan.Step(dt,guide.reset ? 0.f : m_yaw_vel_ema,guide.reset ? 0.f : m_pitch_vel_ema,cfg);
                }
                // Ograniczony zapis ciagly zawiera takze klatki przed hamowaniem
                // i drobne korekty. Pozycja myszy na pulpicie nie jest odczytywana.
                static float tracedTime = 0.f;
                static unsigned tracedFrames = 0;
                guide.trace = g_pip_aim_path_log || (tracedTime < 30.f && tracedFrames < 4800u);
                if (guide.trace)
                {
                    tracedTime += dt;
                    ++tracedFrames;
                    g_romeo_trace_frame.store(Device.dwFrame,std::memory_order_relaxed);
                }
                guide.dx = guide.reset ? 0 : mousePan.dx;
                guide.dy = guide.reset ? 0 : mousePan.dy;
                guide.events = guide.reset ? 0 : mousePan.events;
                // Wymuszenie tylko od faktycznej zmiany katow pod myszka.
                // Klatka bez zdarzen wyhamowuje ten sam uklad.
                const float my = mousePan.yaw*invTime, mp = mousePan.pitch*invTime;
                if (springs)
                    guide.brake.Step(dt,guide.mass,my,mp);
                const float threshold = ReadImmersionFloat(g_pip_move_threshold,.5f,0.f,5.f);
                const float impulse = guide.focusGate.Step(dt,guide.reset ? 0.f : mousePan.yaw,
                    guide.reset ? 0.f : mousePan.pitch,input,guide.moving,threshold);
                guide.blur.Step(dt,ReadImmersionFloat(g_pip_move_time,.16f,.03f,1.5f),impulse);
                guide.movement.Step(dt,.24f,std::hypot(my,mp)*12.f);
                mousePan = {};
                guide.sample = ReadActorArms(actor,hudView);
                guide.frame = Device.dwFrame;
            }
        }
        else if (slot == 0)
            m_guide = GuideState{};

        Fmatrix basis, invBasis, offset, placed, gesture;
        basis.identity();
        basis.i.set(Device.vCameraRight);
        basis.j.set(Device.vCameraTop);
        basis.k.set(Device.vCameraDirection);
        invBasis.invert(basis);
        offset.setHPB(pose.yaw*k, pose.pitch*k, pose.roll*k);
        offset.translate_over(Fvector{pose.x*k,pose.y*k,pose.z*k});
        placed.mul_43(basis,offset);
        gesture.mul_43(placed,invBasis);
        S.sway_world.set(gesture);
        S.sway_valid = true;
        item->PipMotion().ApplyHudGesture(trans,gesture,pipRest,slot == 0 && freeHands && m_guide.scopeAxis);

        if (slot == 0 && freeHands)
        {
            auto& guide = m_guide;
            const float bank = guide.response.Bank()*amount;
            guide.heading = deg2rad(.5f)*bank;
            guide.bank = -deg2rad(1.75f)*bank;
            Fmatrix sidePose, twist, unroll, moved, oldInverse, guideDelta;
            sidePose.rotateY(guide.heading);
            twist.rotateZ(guide.bank);
            sidePose.mulA_43(twist);
            sidePose.translate_over(Fvector{0.f,.0023f*bank,0.f});
            unroll.rotateZ(-hudRoll);
            Fvector shift;
            unroll.transform_dir(shift,Fvector{guide.response.X()*amount,guide.response.Y()*amount,0.f});
            sidePose.transform_tiny(guide.shift,shift);
            sidePose.translate_over(guide.shift);
            Fvector pivot{}, axis{};
            const Fmatrix beforeTurn = sidePose;
            const char* pivotSource = "off";
            if (guide.pan.enabled && guide.mode)
                pivotSource = ComposePipPan(item,guide.pan,guide.scopeAxis ? item->PipModelBlend() : amount,
                                            guide.scopeAxis,sidePose,pivot,axis);
            if (guide.trace)
            {
                const auto& a = guide.pan;
                Msg("[romeo_input] frame=%u ms=%u dt=%.6f item=%u mode=%d reset=%d scale=%.3f mouse=%d,%d events=%u view=%.5f,%.5f filtered=%.5f,%.5f",
                    Device.dwFrame,Device.dwTimeGlobal,cdt,unsigned(guide.id),guide.mode,int(guide.reset),amount,
                    guide.dx,guide.dy,guide.events,guide.yawRate,guide.pitchRate,m_yaw_vel_ema,m_pitch_vel_ema);
                Msg("[romeo_pan] frame=%u scopeAxis=%d angles=%.6f,%.6f,%.6f z=%.6f rates=%.5f,%.5f,%.5f pivot=%.4f,%.4f,%.4f axis=%.4f,%.4f moving=%d anchor=%s springs=%d correctionDeg=%.4f threshold=%.3f gate=%d",
                    Device.dwFrame,int(guide.scopeAxis),a.heading,a.elevation,a.roll,a.z,a.yaw.v,a.pitch.v,a.bank.v,
                    pivot.x,pivot.y,pivot.z,axis.x,axis.y,int(guide.moving),pivotSource,
                    int(a.enabled),guide.focusGate.degrees,guide.focusGate.setting,int(guide.focusGate.open));
            }
            oldInverse.invert(trans);
            moved.mul_43(trans,sidePose);
            // Roznica G*oko i G*kierunek z obrotem i bez niego. Pochylenie
            // podczas kroku w bok jest wspolne dla obu poz. Nie skaluj go.
            if (pipRest && guide.scopeAxis && guide.pan.enabled)
            {
                const float sensitivity = ReadImmersionFloat(g_pip_blackout,1.f,0.f,32.f);
                if (sensitivity != 1.f)
                {
                    Fmatrix neutral, inverseRest;
                    neutral.mul_43(trans,beforeTurn);
                    inverseRest.invert(*pipRest);
                    Fvector a0{}, a1{}, forward{};
                    neutral.transform_tiny(a0,inverseRest.c);
                    moved.transform_tiny(a1,inverseRest.c);
                    a0.sub(a1);
                    shader_exports.set_custom_params("s3ds_pip_turn_eye", Fvector4{a0.x,a0.y,a0.z,sensitivity});
                    inverseRest.transform_dir(forward,Device.vCameraDirection);
                    neutral.transform_dir(a0,forward);
                    moved.transform_dir(a1,forward);
                    a0.sub(a1);
                    shader_exports.set_custom_params("s3ds_pip_turn_dir", Fvector4{a0.x,a0.y,a0.z,0.f});
                }
            }
            guideDelta.mul_43(moved,oldInverse);
            S.sway_world.mulA_43(guideDelta);
            trans.set(moved);
        }
        S.last_item_id = u16(-1);
        S.last_frame = Device.dwFrame;
        return;
    }
    if (slot == 0)
    {
        m_hands = HandState{};
        m_guide = GuideState{};
    }

    // Detect the zoom factor (follow the same interpolated factor as the HUD for continuous transitions).
    float zoom_f = actor->IsZoomAimingMode() ? 1.f : 0.f;
    if (const auto* wpn = smart_cast<const CWeapon*>(item))
        zoom_f = wpn->GetZRotatingFactor();
    const float z = SmoothStep01(0.0f, 0.85f, zoom_f);
    const float ads_sc = g_immersion_ads_wpn ? ReadImmersionFloat(g_immersion_ads_wpn_scale, 0.75f, 0.f, 2.0f) : 0.f;

    // ADS factor for the sway amounts: lags the aim factor on the way in (~0.18 s) so the motion from before aiming
    // carries into the aim-in instead of being cut at the click; follows quickly on the way out. The pivots keep z.
    if (S.z_mult_frame != Device.dwFrame)
    {
        S.z_mult_frame = Device.dwFrame;
        S.z_mult += (z - S.z_mult) * EmaAlpha(cdt, z > S.z_mult ? 0.18f : 0.05f);
    }
    const float zm = clampr(S.z_mult, 0.f, 1.f);

    // Per-channel multipliers interpolate from hipfire to ADS. Every sight (iron sights and PiP scopes) uses the
    // same values; doubled in Dec 2026 together with the limits below (the eyepiece effects come from this motion).
    const float mult_roll = 1.f + (0.88f * ads_sc - 1.f) * zm;
    const float mult_rot = 1.f + (0.60f * ads_sc - 1.f) * zm;
    const float mult_xy = 1.f + (0.68f * ads_sc - 1.f) * zm;
    const float mult_z = 1.f + (0.76f * ads_sc - 1.f) * zm;

    // Step weapon springs strictly ONCE per render frame (S4: state is per HUD slot, so the
    // detector and the rifle no longer reset each other)
    if (Device.dwFrame != S.last_frame)
    {
        S.last_frame = Device.dwFrame;
        if (recordWeapon)
            ImmersionReplay::BeginWeaponSample(cdt, z);

        // Reset this slot cleanly when its item changes (draw/holster); the other slot is untouched
        const u16 wpn_id = item->object().ID();
        if (wpn_id != S.last_item_id)
        {
            S.last_item_id = wpn_id;
            S.has_aim_pivot = false;
            S.yaw.Reset();
            S.pitch.Reset();
            S.roll.Reset();
            S.x.Reset();
            S.y.Reset();
            S.z.Reset();
            S.ResetExtras();
        }

        // Cache exact optical/sight centerline in pre-aim space (-aim_hud_offset_pos) so ADS/PiP roll
        // never shifts the eyebox. Cached AFTER the reset above so the first zoomed frame already
        // has it (S4); rebuilt every frame so weapon switches mid-ADS re-target at once.
        if (const attachable_hud_item* hi = item->HudItemData())
        {
            const u8 off_idx = item->GetCurrentHudOffsetIdx();
            if (off_idx > 0 && off_idx < hud_item_measures::m_hands_offset_type_size)
            {
                const Fvector& aim_pos = hi->m_measures.m_hands_offset[hud_item_measures::m_hands_offset_pos][off_idx];
                const Fvector& aim_rot = hi->m_measures.m_hands_offset[hud_item_measures::m_hands_offset_rot][off_idx];
                S.aim_pivot.set(-aim_pos.x, -aim_pos.y, 0.30f);
                S.aim_rot = aim_rot;
                S.has_aim_pivot = true;
            }
        }

        const float mass = ComputeMassFactor(item);
        const float inv_sqrt_mass = 1.f / std::sqrt(mass);
        const float w_scale = ReadImmersionFloat(g_immersion_wpn_scale, 1.0f, 0.f, 2.5f) * m_ui_blend;
        const float w_stiff = ReadImmersionFloat(g_immersion_wpn_stiffness, 0.65f, 0.4f, 2.5f);
        const float w_damp = ReadImmersionFloat(g_immersion_wpn_damping, 1.3f, 0.5f, 1.8f);

        const float amp = w_scale * mass;
        const float roll_amp = amp * ReadImmersionFloat(g_immersion_wpn_roll, 1.0f, 0.f, 2.5f);

        // Movement-driven stride disruption ONLY while walking/strafing on ground in ADS (strictly 0.0 when standing still!)
        const float horiz_speed = std::sqrt(m_local_vel_ema.x * m_local_vel_ema.x + m_local_vel_ema.z * m_local_vel_ema.z);
        const float move_weight = m_prev_in_air ? 0.f : SmoothStep01(0.18f, 1.15f, horiz_speed);
        if (move_weight > 0.001f)
        {
            const float stride_omega = clampr(4.2f + horiz_speed * 2.15f, 4.5f, 10.5f);
            S.stride_phase += cdt * stride_omega;
            if (S.stride_phase > PI_MUL_2)
                S.stride_phase -= PI_MUL_2;
        }
        const float crouch_k = m_prev_crouch ? 0.62f : 1.0f;
        const float stride_ads = z * (ads_sc > 0.f ? 1.f : 0.f) * move_weight * crouch_k * amp;
        const float stride_roll = stride_ads * ReadImmersionFloat(g_immersion_wpn_roll, 1.0f, 0.f, 2.5f);

        const float st_yaw = std::cos(S.stride_phase) * deg2rad(1.35f) * stride_ads;
        const float st_pitch = std::sin(2.f * S.stride_phase - 0.5f) * deg2rad(1.55f) * stride_ads;
        const float st_roll = std::sin(S.stride_phase) * deg2rad(3.20f) * stride_roll;
        const float st_x = std::sin(S.stride_phase) * 0.0080f * stride_ads;
        const float st_y = std::cos(2.f * S.stride_phase) * 0.0075f * stride_ads;
        const float st_z = -std::fabs(std::sin(S.stride_phase)) * 0.0040f * stride_ads;

        const float max_roll = deg2rad(11.5f) * roll_amp;

        // Turn direction: the front of the weapon leads a turn (+1, g_immersion_ads_lead 1) or lags (-1, the PR #8 hip
        // behaviour), from the hip and aiming alike. From the hip the turn rotation is scaled by g_immersion_hip_turn.
        // While aiming the weapon turns about the hand on the trigger and the turn no longer slides it sideways/up
        // (turn_slide), so the eyepiece swings off the eye axis.
        // From the hip the lead is progressive: only g_immersion_hip_turn_soft of it on slow turns (a light sway),
        // the full amount on fast flicks (1.5 -> 6 rad/s); aiming keeps it linear (the eyepiece's sensitivity).
        const float lead_k = g_immersion_ads_lead ? 1.f : -1.f;
        const float turn_speed = std::sqrt(m_yaw_vel_ema * m_yaw_vel_ema + m_pitch_vel_ema * m_pitch_vel_ema);
        const float hip_soft = ReadImmersionFloat(g_immersion_hip_turn_soft, 0.35f, 0.f, 1.f);
        const float hip_turn = ReadImmersionFloat(g_immersion_hip_turn, 1.0f, 0.f, 4.f) * (hip_soft + (1.f - hip_soft) * SmoothStep01(1.5f, 6.0f, turn_speed));
        const float turn_gain = hip_turn + (1.f - hip_turn) * zm;
        const float turn_sign = lead_k * turn_gain;
        const float turn_slide = 1.f - zm;
        const float max_yaw = deg2rad(5.6f) * amp; // before turn_gain
        const float max_pitch = deg2rad(4.2f) * amp;

        // Aim-in approach error: when aiming starts the weapon is given an offset from its aim pose from the motion
        // of the last ~0.5 s (pipdlssg::AimApproachError) and settles from it on its own spring; it shows as the
        // weapon comes up (scaled by z below), so the image enters the eyepiece from where the motion put it.
        const auto* zoom_wpn = smart_cast<const CWeapon*>(item);
        const bool zoomed = zoom_wpn && zoom_wpn->IsZoomed();
        if (zoomed && !S.was_zoomed)
        {
            ++S.aim_count;
            float rnd[5];
            for (u32 i = 0; i < 5; ++i)
                rnd[i] = pipdlssg::HashUnit(S.aim_count, u32(slot) * 16u + i);
            const pipdlssg::AimApproach a =
                pipdlssg::AimApproachError(m_move_mem.x, m_move_mem.z, m_turn_mem_yaw, m_turn_mem_pitch, m_prev_crouch, lead_k, rnd);
            const float sc = ReadImmersionFloat(g_immersion_aim_settle, 1.0f, 0.f, 3.f) * (1.f - z); // a quick re-aim starts closer
            S.settle_x.x = a.x * sc;
            S.settle_y.x = a.y * sc;
            S.settle_z.x = a.z * sc;
            S.settle_yaw.x = a.yaw * sc;
            S.settle_pitch.x = a.pitch * sc;
            S.settle_x.v = S.settle_y.v = S.settle_z.v = S.settle_yaw.v = S.settle_pitch.v = 0.f;
            S.settle_omega = a.omega / ReadImmersionFloat(g_immersion_aim_settle_time, 1.0f, 0.3f, 3.f);

            // Aim-in mount: as the weapon leaves the hip it also goes forward on the arms, then comes back in one
            // smooth move until the stock beds at the shoulder -- from the motion, the turn and the stance of the
            // last ~0.5 s and from where the weapon already is (z: a quick re-aim with the stock still at the
            // shoulder gets almost none).
            float mrnd[3];
            for (u32 i = 0; i < 3; ++i)
                mrnd[i] = pipdlssg::HashUnit(S.aim_count, u32(slot) * 16u + 8u + i);
            // Hook for a per-weapon term (e.g. the mass factor): 1 = the same mount for every weapon (Dec 2026).
            constexpr float kMountWeight = 1.f;
            const pipdlssg::AimMount mp =
                pipdlssg::AimMountProfile(m_move_mem.x, m_move_mem.z, m_turn_mem_yaw, m_turn_mem_pitch, m_prev_crouch, z, kMountWeight, mrnd);
            const float msc = ReadImmersionFloat(g_immersion_aim_mount, 1.0f, 0.f, 3.f);
            const float mtime = ReadImmersionFloat(g_immersion_aim_mount_time, 1.0f, 0.3f, 3.f);
            S.mount_push = mp.push * msc;
            S.mount_side = mp.side * msc;
            S.mount_time = mp.time * mtime;
            S.mount_t = 0.f;
        }
        S.was_zoomed = zoomed;
        constexpr float kSettleZeta = 0.55f; // a small overshoot (~13%) before it settles
        S.settle_x.Step(0.f, S.settle_omega, kSettleZeta, cdt);
        S.settle_y.Step(0.f, S.settle_omega, kSettleZeta, cdt);
        S.settle_z.Step(0.f, S.settle_omega, kSettleZeta, cdt);
        S.settle_yaw.Step(0.f, S.settle_omega, kSettleZeta, cdt);
        S.settle_pitch.Step(0.f, S.settle_omega, kSettleZeta, cdt);
        // The mount: full at the click, then one smooth move back to the eye (pipdlssg::AimMountDecay); shown with
        // the aim factor (z below), so the forward part rises with the move from the hip. Leaving the aim drops it.
        S.mount_t += cdt;
        S.mount_k = zoomed ? pipdlssg::AimMountDecay(S.mount_t / _max(S.mount_time, 0.05f)) : 0.f;

        // Aiming on the arms (ADS only, x zm): the support hand pushes the front the way the weapon swings and a pitch
        // slides the stock along the shoulder (forward/back from the sway angles the springs hold now), and breathing.
        // So the eye distance lives as in the GAMMA reference and each correction leaves a different shadow.
        m_breath_phase += cdt * 0.25f * (1.f + 0.6f * pipdlssg::MotionLevel(m_move_mem.x, m_move_mem.z, m_turn_mem_yaw, m_turn_mem_pitch));
        if (m_breath_phase > 1000.f)
            m_breath_phase -= 1000.f;
        const pipdlssg::AdsBreath breath = pipdlssg::AdsBreathing(m_breath_phase, pipdlssg::MotionLevel(m_move_mem.x, m_move_mem.z, m_turn_mem_yaw, m_turn_mem_pitch),
                                                                  ReadImmersionFloat(g_immersion_ads_breath, 1.f, 0.f, 3.f));
        const float ads_push_z = zm * pipdlssg::AdsPushZ(S.yaw.x, S.pitch.x, ReadImmersionFloat(g_immersion_ads_push, 1.f, 0.f, 3.f), ReadImmersionFloat(g_immersion_ads_push_pitch, 1.f, -3.f, 3.f));

        const float tgt_yaw =
            turn_sign * SoftClamp(Channel::WpnYaw, m_yaw_vel_ema * 0.0360f * amp, max_yaw, recordWeapon)
            - SoftClamp(Channel::WpnYaw, m_local_vel_ema.x * deg2rad(0.36f) * amp, deg2rad(2.0f) * amp, recordWeapon) + st_yaw;

        const float tgt_pitch_base =
            turn_sign * SoftClamp(Channel::WpnPitch, m_pitch_vel_ema * 0.0300f * amp, max_pitch, recordWeapon)
            - SoftClamp(Channel::WpnPitch, m_local_accel_ema.z * deg2rad(0.13f) * amp, deg2rad(1.7f) * amp, recordWeapon) + st_pitch;

        // Metro-style axial pendulum roll (works both in hipfire and around optical axis in ADS):
        // Turning RIGHT (+yaw_vel) or strafing RIGHT (+local_vel.x) -> bottom lags LEFT (-roll) and catches up later.
        const float tgt_roll =
            -SoftClamp(Channel::WpnRoll, m_yaw_vel_ema * 0.0880f * roll_amp, max_roll, recordWeapon)
            - SoftClamp(Channel::WpnRoll, m_local_vel_ema.x * deg2rad(0.85f) * roll_amp, deg2rad(4.8f) * roll_amp, recordWeapon) + st_roll;

        const float tgt_x =
            -SoftClamp(Channel::WpnX, m_yaw_vel_ema * 0.0115f * amp, 0.028f * amp, recordWeapon) * turn_slide
            - SoftClamp(Channel::WpnX, m_local_vel_ema.x * 0.0052f * amp, 0.026f * amp, recordWeapon) + st_x;

        const float tgt_y =
            SoftClamp(Channel::WpnY, m_pitch_vel_ema * 0.0085f * amp, 0.022f * amp, recordWeapon) * turn_slide
            - SoftClamp(Channel::WpnY, m_local_vel_ema.y * 0.0040f * amp, 0.022f * amp, recordWeapon) + st_y + zm * breath.y;

        const float tgt_pitch = tgt_pitch_base + zm * breath.pitch;

        const float tgt_z =
            -SoftClamp(Channel::WpnZ, m_local_accel_ema.z * 0.0022f * amp, 0.024f * amp, recordWeapon)
            - SoftClamp(Channel::WpnZ, m_local_vel_ema.z * 0.0020f * w_scale, 0.015f * w_scale, recordWeapon) + st_z + ads_push_z + zm * breath.z;

        // Hip and aiming springs are set apart: from the hip the weapon uses g_immersion_wpn_stiffness/_damping, at
        // full aim only g_immersion_ads_stiffness (x the base stiffness) and g_immersion_ads_damping (the yaw/pitch
        // damping; roll and position keep their ratios), blended by the aim factor. A heavier hip therefore leaves the
        // aim as it is. The shot kick and the aim-in settle have springs of their own.
        const float spring_stiff = pipdlssg::BlendHipAds(w_stiff, ReadImmersionFloat(g_immersion_ads_stiffness, 1.2f, 0.4f, 2.5f), zm);
        const float spring_damp = pipdlssg::BlendHipAds(w_damp, ReadImmersionFloat(g_immersion_ads_damping, 0.85f, 0.3f, 1.2f) / 0.62f, zm);

        const float omega_rot = 16.5f * spring_stiff * inv_sqrt_mass;
        const float omega_roll = 10.8f * spring_stiff * inv_sqrt_mass;
        const float omega_pos = 15.0f * spring_stiff * inv_sqrt_mass;
        const float zeta_rot = clampr(0.62f * spring_damp, 0.30f, 1.35f);
        const float zeta_roll = clampr(0.58f * spring_damp, 0.30f, 1.35f);
        const float zeta_pos = clampr(0.68f * spring_damp, 0.30f, 1.35f);

        S.yaw.Step(tgt_yaw, omega_rot, zeta_rot, cdt);
        S.pitch.Step(tgt_pitch, omega_rot, zeta_rot, cdt);
        S.roll.Step(tgt_roll, omega_roll, zeta_roll, cdt);
        S.x.Step(tgt_x, omega_pos, zeta_pos, cdt);
        S.y.Step(tgt_y, omega_pos, zeta_pos, cdt);
        S.z.Step(tgt_z, omega_pos, zeta_pos, cdt);

        if (recordWeapon)
        {
            ImmersionReplay::LogSpring(Channel::WpnYaw, tgt_yaw, S.yaw.x, S.yaw.v);
            ImmersionReplay::LogSpring(Channel::WpnPitch, tgt_pitch, S.pitch.x, S.pitch.v);
            ImmersionReplay::LogSpring(Channel::WpnRoll, tgt_roll, S.roll.x, S.roll.v);
            ImmersionReplay::LogSpring(Channel::WpnX, tgt_x, S.x.x, S.x.v);
            ImmersionReplay::LogSpring(Channel::WpnY, tgt_y, S.y.x, S.y.v);
            ImmersionReplay::LogSpring(Channel::WpnZ, tgt_z, S.z.x, S.z.v);
        }
    }

    if ((mult_roll <= 1e-4f && mult_rot <= 1e-4f && mult_xy <= 1e-4f && mult_z <= 1e-4f) || ReadImmersionFloat(g_immersion_wpn_scale, 1.0f, 0.f, 2.5f) <= 1e-4f)
    {
        // Fully faded (ADS with g_immersion_ads_wpn 0, or zero user scale): trans stays unswayed.
        S.sway_valid = false;
        return;
    }

    // Smoothly interpolated safety clamps. ADS: the same for every sight, doubled in Dec 2026 (5.2 deg yaw, 24 mm
    // sideways). Hip: PR #8 (8 / 6.5 deg), growing with g_immersion_hip_turn above 1 (12 / 9.75 deg at 2).
    const float hip_lim = (std::max)(ReadImmersionFloat(g_immersion_hip_turn, 1.0f, 0.f, 4.f), 1.f) - 1.f;
    const float lim_yaw = deg2rad((8.0f + 4.0f * hip_lim) + (5.2f - (8.0f + 4.0f * hip_lim)) * zm);
    const float lim_pitch = deg2rad((6.5f + 3.25f * hip_lim) + (4.8f - (6.5f + 3.25f * hip_lim)) * zm);
    const float lim_roll = deg2rad(15.0f + (13.6f - 15.0f) * zm);
    const float lim_x = 0.044f + (0.024f - 0.044f) * zm;
    const float lim_y_dn = 0.045f + (0.024f - 0.045f) * zm;
    const float lim_y_up = 0.032f + (0.020f - 0.032f) * zm;
    const float lim_z_dn = 0.038f + (0.028f - 0.038f) * zm;
    const float lim_z_up = 0.032f + (0.024f - 0.032f) * zm;

    // Clamped sway plus the aim-in approach error and mount (outside the clamps, shown as the weapon comes up: z)
    const float out_yaw = clampr(S.yaw.x * mult_rot, -lim_yaw, lim_yaw) + S.settle_yaw.x * z;
    const float out_pitch = clampr(S.pitch.x * mult_rot, -lim_pitch, lim_pitch) + S.settle_pitch.x * z;
    const float out_roll = clampr(S.roll.x * mult_roll, -lim_roll, lim_roll);
    const float out_x = clampr(S.x.x * mult_xy, -lim_x, lim_x) + (S.settle_x.x + S.mount_side * S.mount_k) * z;
    const float out_y = clampr(S.y.x * mult_xy, -lim_y_dn, lim_y_up) + S.settle_y.x * z;
    const float out_z = clampr(S.z.x * mult_z, -lim_z_dn, lim_z_up) + (S.settle_z.x + S.mount_push * S.mount_k) * z;

    if (recordWeapon)
    {
        ImmersionReplay::LogOutput(Channel::WpnYaw, S.yaw.x * mult_rot, out_yaw);
        ImmersionReplay::LogOutput(Channel::WpnPitch, S.pitch.x * mult_rot, out_pitch);
        ImmersionReplay::LogOutput(Channel::WpnRoll, S.roll.x * mult_roll, out_roll);
        ImmersionReplay::LogOutput(Channel::WpnX, S.x.x * mult_xy, out_x);
        ImmersionReplay::LogOutput(Channel::WpnY, S.y.x * mult_xy, out_y);
        ImmersionReplay::LogOutput(Channel::WpnZ, S.z.x * mult_z, out_z);
    }

    // S5: blend pivots from hipfire bore/grip to ADS optical centerline (zero PiP ocular drift).
    // The tuned ADS pivot is exact for a zero aim rotation; with a non-zero aim_hud_offset_rot it is
    // additionally counter-rotated by the inverse TARGET aim rotation (same Rx*Ry*Rz chain as
    // CHudItem::UpdateHudAdditional), so the eyepiece rolls in place instead of orbiting.
    // Approximation: targets, not the interpolated current_difference (private to CHudItem, and its
    // header is outside this fix) -- exact once the zoom transition settles, with a small transient
    // residual while current lags target.
    Fmatrix Rinv;
    Rinv.identity();
    if (S.has_aim_pivot && z > 1e-4f)
    {
        Fmatrix R;
        R.rotateX(S.aim_rot.x);
        Fmatrix tmp;
        tmp.rotateY(S.aim_rot.y);
        R.mulA_43(tmp);
        tmp.rotateZ(S.aim_rot.z);
        R.mulA_43(tmp);
        Rinv.invert(R);
    }
    auto ConjPivot = [&Rinv](const Fvector& p) {
        Fvector r{};
        Rinv.transform_dir(r, p);
        return r;
    };

    // S4: slot 1 is the left hand -- mirror the right-hand hip pivots on X, otherwise a detector
    // swings in an arc around the right-hand bore. Per-item ADS pivots already carry their own side.
    const float mirror_x = (slot == 1) ? -1.f : 1.f;
    Fvector ads_sep_piv = S.has_aim_pivot ? ConjPivot(Fvector{S.aim_pivot.x, S.aim_pivot.y, 0.24f}) : Fvector{0.08f * mirror_x, -0.02f, 0.24f};
    Fvector ads_roll_piv = S.has_aim_pivot ? ConjPivot(Fvector{S.aim_pivot.x, S.aim_pivot.y, 0.32f}) : Fvector{0.08f * mirror_x, -0.02f, 0.32f};

    // Weapon hinge while aiming: turn about the hand on the trigger, roll about the bore. Both points come from the
    // models, in the frame M acts in (trans * M; player_hud::item_frame_in_trans): the wrist of the hand on the
    // trigger and the fire point, which lies on the bore. Without the hand bone or a fire point the previous ADS
    // pivots stay.
    S.hinge_hand_ok = false;
    S.hinge_bore_ok = false;
    if (const attachable_hud_item* hi = item->HudItemData(); hi && g_player_hud)
    {
        Fmatrix item_local;
        Fvector hand{};
        bool hand_found = false;
        if (g_player_hud->item_frame_in_trans(hi->m_attach_place_idx, item_local, hand, hand_found))
        {
            if (hand_found && _valid(hand))
            {
                ads_sep_piv = hand;
                S.hinge_hand = hand;
                S.hinge_hand_ok = true;
            }
            if (hi->m_model && hi->m_measures.m_prop_flags.test(hud_item_measures::e_fire_point))
            {
                Fvector fp_item{}, bore{};
                // the muzzle, as attachable_hud_item::setup_firedeps takes it (vLastFP)
                hi->m_model->LL_GetTransform(hi->m_measures.m_fire_bone).transform_tiny(fp_item, hi->m_measures.m_fire_point_offset);
                item_local.transform_tiny(bore, fp_item);
                if (_valid(bore))
                {
                    ads_roll_piv.set(bore.x, bore.y, ads_roll_piv.z); // the roll axis runs along Z through the bore
                    S.hinge_bore = bore;
                    S.hinge_bore_ok = true;
                }
            }
            // g_immersion_aim_pivot: the turn pivot slides from the trigger hand (0) along the bore towards the muzzle
            // (1); the default 0.2 is about the magazine, so the barrel leads and the eyepiece and stock swing behind it
            if (S.hinge_hand_ok && S.hinge_bore_ok)
            {
                const float pf = ReadImmersionFloat(g_immersion_aim_pivot, 0.3f, 0.f, 1.f);
                ads_sep_piv.lerp(S.hinge_hand, S.hinge_bore, pf);
            }
        }
    }

    Fvector sep_pivot{}, roll_pivot{};
    sep_pivot.lerp(Fvector{0.06f * mirror_x, -0.08f, 0.24f}, ads_sep_piv, z);
    roll_pivot.lerp(Fvector{0.095f * mirror_x, -0.055f, 0.36f}, ads_roll_piv, z);

    // Shoulder pivot of the shot kick: the eye-relative setting as a camera-relative vector (trans is camera-relative,
    // see below: the eye is the origin, the camera axes are its axes) and, for g_immersion_hinge_info, in the frame
    // of the unswayed trans. The kick itself takes it into the swayed frame (it is fixed to the body, not the gun).
    Fvector shoulder_w{};
    {
        const Fvector& sh = g_immersion_kick_shoulder;
        shoulder_w.mad(Device.vCameraRight, sh.x).mad(Device.vCameraTop, sh.y).mad(Device.vCameraDirection, sh.z);
        Fmatrix inv;
        inv.invert(trans);
        inv.transform_tiny(S.kick_shoulder, shoulder_w);
    }

    // g_immersion_hinge_info arms the printout; it comes at the next full aim (opening the console ends the aim)
    if (g_immersion_hinge_info_req && slot == 0 && z >= 0.999f)
    {
        g_immersion_hinge_info_req = false;
        // Points relative to the eye, in camera axes (cm): right, up, forward. The HUD trans is camera-relative
        // (Actor.cpp: trans.c -= vCameraPosition before player_hud::update), so the eye is its origin.
        auto eye_cm = [&trans](const Fvector& p) {
            Fvector d{};
            trans.transform_tiny(d, p);
            return Fvector{d.dotproduct(Device.vCameraRight) * 100.f, d.dotproduct(Device.vCameraTop) * 100.f, d.dotproduct(Device.vCameraDirection) * 100.f};
        };
        const Fvector h = eye_cm(S.hinge_hand), b = eye_cm(S.hinge_bore), p = eye_cm(sep_pivot), k = eye_cm(S.kick_shoulder);
        Msg("~ [hinge] aim %.2f lead %d | hand %s (%.1f, %.1f, %.1f) cm | bore %s (%.1f, %.1f, %.1f) cm | turn pivot now (%.1f, %.1f, %.1f) cm | kick shoulder (%.1f, %.1f, %.1f) cm [right, up, forward from the eye]",
            z, g_immersion_ads_lead, S.hinge_hand_ok ? "ok" : "MISSING", h.x, h.y, h.z, S.hinge_bore_ok ? "ok" : "MISSING", b.x, b.y, b.z, p.x, p.y, p.z, k.x, k.y, k.z);
    }

    // 1. Yaw + Pitch + XYZ separation
    Fmatrix M_sep, tmp;
    M_sep.rotateX(out_pitch);
    tmp.rotateY(out_yaw);
    M_sep.mulA_43(tmp);
    Fvector rP{};
    M_sep.transform_dir(rP, sep_pivot);
    M_sep.c.set(sep_pivot).add(Fvector{out_x, out_y, out_z}).sub(rP);

    // 2. Metro-style axial roll around the bore (hip fire: fixed point; aiming: the weapon's fire point)
    Fmatrix M_roll;
    M_roll.rotateZ(out_roll);
    Fvector rR{};
    M_roll.transform_dir(rR, roll_pivot);
    M_roll.c.set(roll_pivot).sub(rR);

    // B1: compose the trans-frame sway M = M_sep * M_roll, then convert to a world-space sway
    // W = trans * M * trans^-1 and cache it. setup_firedeps() recovers the clean item transform as
    // W^-1 * swayed for the ballistic ray (vShotPoint/vShotFD), while the visible HUD keeps the sway
    // so the model, particles, sounds, laser origin and detector UI stay coherent. `trans` here is the
    // post-vanilla, pre-collision HUD root -- the same application point as before.
    Fmatrix M;
    M.mul(M_sep, M_roll);
    Fmatrix invT;
    invT.invert(trans);
    Fmatrix TM;
    TM.mul(trans, M);
    S.sway_world.mul(TM, invT);
    S.sway_valid = true;

    trans.mulB_43(M_sep);
    trans.mulB_43(M_roll);

    // Shot kick: after sway_world, so it stays out of the shot ray and the scope-axis arc (OnShotKick). Muzzle rise
    // and sideways jump about the shoulder, roll about the bore (roll_pivot), then the push towards the eye.
    if (S.kick_frame != Device.dwFrame)
    {
        S.kick_frame = Device.dwFrame;
        S.kick_z.Step(0.f, KickOmega(0), KickZeta(0), cdt);
        S.kick_y.Step(0.f, KickOmega(1), KickZeta(1), cdt);
        S.kick_x.Step(0.f, KickOmega(2), KickZeta(2), cdt);
        S.kick_pitch.Step(0.f, KickOmega(3), KickZeta(3), cdt);
        S.kick_yaw.Step(0.f, KickOmega(4), KickZeta(4), cdt);
        S.kick_roll.Step(0.f, KickOmega(5), KickZeta(5), cdt);
    }
    if (_abs(S.kick_z.x) + _abs(S.kick_y.x) + _abs(S.kick_x.x) + _abs(S.kick_pitch.x) + _abs(S.kick_yaw.x) + _abs(S.kick_roll.x) > 1e-6f)
    {
        Fmatrix inv_swayed;
        inv_swayed.invert(trans);
        Fvector shoulder{};
        inv_swayed.transform_tiny(shoulder, shoulder_w);

        Fmatrix K, Ky;
        K.rotateX(-S.kick_pitch.x); // muzzle up (rotateX(+a) turns forward points down)
        Ky.rotateY(S.kick_yaw.x);
        K.mulA_43(Ky);
        Fvector rK{};
        K.transform_dir(rK, shoulder);
        K.c.set(shoulder).add(Fvector{S.kick_x.x, -S.kick_y.x, -S.kick_z.x}).sub(rK);
        trans.mulB_43(K);

        Fmatrix KR;
        KR.rotateZ(S.kick_roll.x);
        Fvector rR{};
        KR.transform_dir(rR, roll_pivot);
        KR.c.set(roll_pivot).sub(rR);
        trans.mulB_43(KR);
    }
}

Fvector4 CImmersionMotion::PipResponse(u16 id, const romeoads::Controller& state) const
{
    if (!state.ModelActive() || m_guide.id != id || m_guide.frame != Device.dwFrame)
        return Fvector4{0.f,0.f,0.f,0.f};

    const float amount = state.frame.size * state.frame.visible * m_ui_blend;
    const float move = m_guide.blur.value*ReadImmersionFloat(g_pip_move_blur,.55f,0.f,1.f);
    const float shot = state.shot.value*ReadImmersionFloat(g_pip_shot_blur,.80f,0.f,1.f);
    // Starsze pole ekranowe nie rozdziela ruchu od stalego bledu montazu.
    const float sensitivity = ReadImmersionFloat(g_pip_blackout,1.f,0.f,8.f);
    const float moving = m_guide.movement.value*amount;
    const float route = pipdlssg::AdsPupilRoute(m_guide.scopeAxis,state.frame.size,state.frame.visible,state.coverage);
    return Fvector4{romeoads::Mix(1.f,sensitivity,moving),move*amount,shot*amount,route};
}

bool CImmersionMotion::SolvePipHands(CHudItem* item, const Fmatrix& eye, const Fvector& right,
                                     const Fvector* left, const Fmatrix* undoWalk, Fmatrix& delta)
{
    using namespace romeohands;
    if (!item || !item->HasPipModelBlend() || !m_wpn[0].sway_valid || Device.Paused() ||
        m_guide.frame != Device.dwFrame || m_guide.id != item->object().ID())
        return false;

    const Fmatrix& view = eye;
    Fmatrix inv;
    inv.invert(view);
    const auto local = [&inv](const Fvector& point) -> Vec {
        Fvector v;
        inv.transform_tiny(v, point);
        return {v.x, v.y, v.z};
    };
    Grip grip{local(right), {}, false};
    if (left)
    {
        grip.left = local(*left);
        const float span = (grip.left-grip.right).Size();
        grip.paired = span > .04f && span < .95f;
    }

    auto& h = m_hands;
    const auto& state = item->PipMotion();
    const u16 id = item->object().ID();
    const float replayDt = ImmersionReplay::FixedDt();
    const float dt = replayDt > 0.f ? replayDt : clampr(Device.fTimeDelta, 0.f, .05f);
    // Bez sprezyn od myszy nie wprowadzaj obrotu ponownie przez nadgarstki.
    // Warstwy chodu oraz niezalezny impuls strzalu sa nadal aktywne.
    const bool support = m_guide.pan.enabled && g_pip_romeo_support != 0;
    const bool reset = h.id != id || h.paired != grip.paired || Device.dwFrame-h.frame > 1u ||
                       (m_guide.reset && h.frame != Device.dwFrame) || eye.k.dotproduct(h.direction) < .80f;
    const bool advance = reset || h.frame != Device.dwFrame;
    if (advance)
    {
        if (reset)
            h = HandState{};
        if (h.support != support)
        {
            h.rig = Rig{};
            h.shoulders = Shoulders{};
        }
        h.support = support;
        h.direction.set(eye.k);
        h.id = id;
        h.paired = grip.paired;
        h.frame = Device.dwFrame;
        h.layers.Step(dt,m_guide.moving,undoWalk != nullptr);

        Drive drive{};
        drive.mass = m_guide.mass;
        drive.momentum = !m_guide.base366 && !m_guide.mode && support && g_pip_romeo_momentum != 0;
        if (support)
        {
            const bool settled = state.aiming && state.elapsed >= state.duration;
            // W miejscu nie wprowadzaj obrotu kamery drugi raz przez barki
            // mierzone w ukladzie oka. Warstwa kroku ma wlasna obwiednie.
            const bool body = settled && (!m_guide.mode || m_guide.moving);
            h.shoulders.Step(dt,body ? m_guide.sample : ArmMount{});
            drive.right = h.shoulders.right;
            drive.left = h.shoulders.left;
            drive.yawRate = m_guide.yawRate;
            drive.pitchRate = m_guide.pitchRate;
            drive.turnShare = PanLeadShare(m_guide.mode);
        }
        const auto& e = state.reaction;
        drive.pulse = {e.x,e.y,e.z};
        drive.twist = {-e.pitch,-e.yaw,-e.roll};
        h.rig.Step(dt,grip,drive);
    }

    const float scale = ReadImmersionFloat(g_immersion_wpn_scale, 1.f, 0.f, 2.5f)*m_ui_blend*state.frame.size;
    Pose result = h.rig.Result(grip,scale);
    if (m_guide.base366 && support)
    {
        const float gain = ReadImmersionFloat(g_pip_brake,1.f,0.f,2.f)*scale;
        result.travel = result.travel+m_guide.brake.Shift()*gain;
        result.angle = result.angle+m_guide.brake.Turn()*gain;
    }
    Pose noStep = result;
    noStep.angle = noStep.angle+h.layers.idleRotation*scale;
    result.travel = result.travel+h.layers.travel*scale;
    result.angle = result.angle+h.layers.rotation*scale;
    if (advance && m_guide.trace)
    {
        const Vec q = h.rig.carry.Shift()*scale;
        Msg("[romeo_hands_step] frame=%u delta=%.6f,%.6f,%.6f angles=%.6f,%.6f,%.6f legacy=%.6f,%.6f,%.6f",
            Device.dwFrame,result.travel.x,result.travel.y,result.travel.z,
            result.angle.x,result.angle.y,result.angle.z,q.x,q.y,q.z);
    }
    if (advance && g_pip_aim_path_log)
    {
        const Vec a = h.shoulders.right, b = h.shoulders.left;
        Msg("[romeo_root] frame=%u dt=%.6f support=%d actor=%d pair=%d mass=%.3f scale=%.3f rate=%.5f,%.5f walk=%.3f shift=%.6f,%.6f bend=%.6f,%.6f,%.6f",
            Device.dwFrame,dt,int(support),m_guide.sample.source,int(grip.paired),m_guide.mass,scale,
            m_guide.yawRate,m_guide.pitchRate,h.layers.walk,m_guide.shift.x,m_guide.shift.y,
            result.angle.x,result.angle.y,result.angle.z);
        Msg("[romeo_contacts] frame=%u pivot=%.5f,%.5f,%.5f right=%.6f,%.6f,%.6f left=%.6f,%.6f,%.6f travel=%.6f,%.6f,%.6f",
            Device.dwFrame,result.pivot.x,result.pivot.y,result.pivot.z,a.x,a.y,a.z,b.x,b.y,b.z,
            result.travel.x,result.travel.y,result.travel.z);
    }
    const auto fv = [](Vec v) { return Fvector{v.x,v.y,v.z}; };
    const auto handTransform = [&fv](const Pose& pose) {
        Fmatrix t;
        t.identity();
        t.i.set(fv(Rotate(pose.angle,{1.f,0.f,0.f})));
        t.j.set(fv(Rotate(pose.angle,{0.f,1.f,0.f})));
        t.k.set(fv(Rotate(pose.angle,{0.f,0.f,1.f})));
        t.c.set(fv(pose.Place({})));
        return t;
    };
    Fmatrix transform = handTransform(result), placed;
    placed.mul_43(view,transform);
    delta.mul_43(placed,inv);
    if (!_valid(delta))
    {
        h = HandState{};
        return false;
    }
    // Okular zostanie rozpoznany dopiero w rendererze. Przekaz przeksztalcenie
    // z widocznej pozy do tej samej bez kroku. Nie cofaj myszy, oddechu ani strzalu.
    const float walkGain = ReadImmersionFloat(g_pip_walk_optics,1.f,0.f,2.f);
    if (m_guide.scopeAxis && walkGain > 0.f && (undoWalk || h.layers.walk > 0.f))
    {
        Fmatrix neutral, inverseDelta, toRest;
        placed.mul_43(view,handTransform(noStep));
        neutral.mul_43(placed,inv);
        if (undoWalk)
            neutral.mulB_43(*undoWalk);
        inverseDelta.invert(delta);
        toRest.mul_43(neutral,inverseDelta);
        if (_valid(toRest))
        {
            const auto axis4 = [](const Fvector& v) { return Fvector4{v.x,v.y,v.z,0.f}; };
            shader_exports.set_custom_params("s3ds_pip_walk_i",axis4(toRest.i));
            shader_exports.set_custom_params("s3ds_pip_walk_j",axis4(toRest.j));
            shader_exports.set_custom_params("s3ds_pip_walk_k",axis4(toRest.k));
            shader_exports.set_custom_params("s3ds_pip_walk",Fvector4{toRest.c.x,toRest.c.y,toRest.c.z,walkGain});
        }
    }
    m_wpn[0].sway_world.mulA_43(delta);

    if (advance && ImmersionReplay::Recording())
    {
        ImmersionReplay::BeginWeaponSample(dt,state.frame.size);
        const auto& g = state.frame.pose;
        ImmersionReplay::LogOutput(Channel::WpnX,g.x,g.x+m_guide.shift.x+transform.c.x);
        ImmersionReplay::LogOutput(Channel::WpnY,g.y,g.y+m_guide.shift.y+transform.c.y);
        ImmersionReplay::LogOutput(Channel::WpnZ,g.z,g.z+m_guide.shift.z+transform.c.z+m_guide.pan.z*scale);
        ImmersionReplay::LogOutput(Channel::WpnYaw,g.yaw,g.yaw+m_guide.heading+m_guide.pan.heading*scale-result.angle.y);
        ImmersionReplay::LogOutput(Channel::WpnPitch,g.pitch,g.pitch+m_guide.pan.elevation*scale-result.angle.x);
        ImmersionReplay::LogOutput(Channel::WpnRoll,g.roll,g.roll+m_guide.bank+m_guide.pan.roll*scale-result.angle.z);
    }
    return true;
}

void CImmersionMotion::OnShotKick(const CHudItem* item, float amp)
{
    const int slot = SlotForItem(item);
    if (slot < 0 || !(amp > 0.f))
        return;
    SWeaponSlot& S = m_wpn[slot];
    if (item && item->HasPipModelBlend())
        return; // PiP otrzymuje zdarzenie bezposrednio z OnShot, takze przy zerowej skali modelu.
    // Every shot differs (pipdlssg::ShotKickPeaks: muzzle 1.5 deg up +-30%, sideways, roll about the bore, push
    // towards the eye), more spread on the move, less crouched; the variation comes from the shot count, so
    // replays repeat it. It adds onto whatever the weapon is already doing.
    ++S.shot_count;
    float rnd[6];
    for (u32 i = 0; i < 6; ++i)
        rnd[i] = pipdlssg::HashUnit(S.shot_count, 0x100u + u32(slot) * 16u + i);
    const float level = pipdlssg::MotionLevel(m_move_mem.x, m_move_mem.z, m_turn_mem_yaw, m_turn_mem_pitch);
    const pipdlssg::ShotKick k = pipdlssg::ShotKickPeaks(amp, level, m_prev_crouch, rnd);
    S.kick_pitch.Impulse(pipdlssg::SpringImpulseForPeak(k.pitch, KickOmega(3), KickZeta(3)));
    S.kick_yaw.Impulse(pipdlssg::SpringImpulseForPeak(k.yaw, KickOmega(4), KickZeta(4)));
    S.kick_roll.Impulse(pipdlssg::SpringImpulseForPeak(k.roll, KickOmega(5), KickZeta(5)));
    S.kick_z.Impulse(pipdlssg::SpringImpulseForPeak(k.z, KickOmega(0), KickZeta(0)));
    S.kick_y.Impulse(pipdlssg::SpringImpulseForPeak(k.y, KickOmega(1), KickZeta(1)));
    S.kick_x.Impulse(pipdlssg::SpringImpulseForPeak(k.x, KickOmega(2), KickZeta(2)));
}

void CImmersionMotion::ClearWeapon(const CHudItem* item)
{
    const int slot = SlotForItem(item);
    if (slot >= 0)
        m_wpn[slot].sway_valid = false;
}

bool CImmersionMotion::GetSwayWorld(const CHudItem* item, Fmatrix& out) const
{
    if (!IsEnabled() || !item)
        return false;
    const int slot = SlotForItem(item);
    // A non-finite W (only possible via out-of-scope NaN console values) must never reach invert().
    if (slot < 0 || !m_wpn[slot].sway_valid || !_valid(m_wpn[slot].sway_world))
        return false;
    out.set(m_wpn[slot].sway_world);
    return true;
}

Fvector ImmersionShotAxisTurn(const Fvector& camDir, const Fvector& clean, const Fvector& visible)
{
    const pipdlssg::Vec3f r = pipdlssg::RotateByArc(pipdlssg::Vec3f{camDir.x, camDir.y, camDir.z}, pipdlssg::Vec3f{clean.x, clean.y, clean.z},
                                                    pipdlssg::Vec3f{visible.x, visible.y, visible.z});
    Fvector out{r.x, r.y, r.z};
    if (!_valid(out) || out.square_magnitude() < EPS_S)
        return camDir;
    out.normalize_safe();
    return out;
}
