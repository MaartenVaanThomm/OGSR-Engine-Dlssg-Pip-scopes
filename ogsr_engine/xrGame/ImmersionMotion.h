#pragma once

class CActor;
class CCameraBase;
class CHudItem;

// Console variables (registered in console_commands.cpp, persisted in user_ogsr.ltx)
extern int g_immersion_motion;
extern int g_immersion_weight_scale;
extern float g_immersion_cam_scale;
extern float g_immersion_wpn_scale;
extern float g_immersion_wpn_roll;
extern float g_immersion_wpn_stiffness;
extern float g_immersion_wpn_damping;
extern float g_immersion_cam_stiffness;
extern float g_immersion_ads_keep;
extern int g_immersion_ads_wpn;
extern float g_immersion_ads_wpn_scale;

struct SImmersionSpring
{
    float x{0.f};
    float v{0.f};

    void Reset()
    {
        x = 0.f;
        v = 0.f;
    }

    void Impulse(float dv) { v += dv; }

    // Exact analytical 2nd-order damped harmonic oscillator (FPS-independent, DLSS-G safe)
    float Step(float target, float omega, float zeta, float dt);
};

class CImmersionMotion
{
public:
    static CImmersionMotion& Get();
    static bool IsEnabled() { return g_immersion_motion != 0; }

    void Reset();

    // Called from CActor::cam_Update() strictly BEFORE C->Update(point, dangle) and Device.OnCameraUpdated(true)
    void UpdateAndApplyCamera(CActor* actor, CCameraBase* cam, float dt, Fvector& point, Fvector& dangle);

    // Called from CHudItem::UpdateHudAdditional() once per frame (need_update_collision == true)
    void UpdateAndApplyWeapon(CHudItem* item, const CActor* actor, Fmatrix& trans);

private:
    CImmersionMotion() = default;

    // Frame / continuity tracking
    bool m_initialized{false};
    u32 m_last_cam_frame{0};
    u32 m_last_wpn_frame{0};
    u16 m_last_actor_id{u16(-1)};
    u16 m_last_wpn_id{u16(-1)};

    // Previous kinematic state
    float m_prev_yaw{0.f};
    float m_prev_pitch{0.f};
    Fvector m_prev_pos{0.f, 0.f, 0.f};
    Fvector m_prev_local_vel{0.f, 0.f, 0.f};
    bool m_prev_in_air{false};
    bool m_prev_crouch{false};
    bool m_prev_landing{false};
    float m_peak_air_down_speed{0.f};

    // Low-pass filtered kinematic inputs (removes micro-jitter for DLSS-G Optical Flow)
    float m_yaw_vel_ema{0.f};
    float m_pitch_vel_ema{0.f};
    Fvector m_local_vel_ema{0.f, 0.f, 0.f};
    Fvector m_local_accel_ema{0.f, 0.f, 0.f};
    float m_ads_blend{0.f};
    float m_ui_blend{1.f};

    // Camera 2nd-order springs (roll, pitch, vertical mass dip, forward/back braking surge)
    SImmersionSpring m_cam_roll;
    SImmersionSpring m_cam_pitch;
    SImmersionSpring m_cam_y;
    SImmersionSpring m_cam_surge;

    // Weapon hipfire separation 2nd-order springs (yaw, pitch, roll, local XYZ)
    SImmersionSpring m_wpn_yaw;
    SImmersionSpring m_wpn_pitch;
    SImmersionSpring m_wpn_roll;
    SImmersionSpring m_wpn_x;
    SImmersionSpring m_wpn_y;
    SImmersionSpring m_wpn_z;
};
