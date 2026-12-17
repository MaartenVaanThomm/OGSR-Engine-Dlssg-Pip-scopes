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
// Ported from branch scope-axis (b7e95ab): the hip turn (front leads, progressive on fast flicks)
extern int g_immersion_ads_lead;
extern float g_immersion_hip_turn;
extern float g_immersion_hip_turn_soft;
// Aiming after the Bodycam mods (ActorCameras.cpp, player_hud.cpp) and hip fire along the barrel (Actor_Weapon.cpp)
extern int g_ads_follow; // 0 off, 1 deadzone, 2 continuous follow
extern float g_ads_follow_shift;
extern int g_ads_arms;
extern int g_ads_kick;
extern int g_hip_fire_barrel;
// The weapon motion while aiming, worked out once per frame in CActor::cam_Update and applied by player_hud::update
// (already weighted by the aim factor; zero from the hip).
struct SAdsMotion
{
    u32 frame{u32(-1)};
    float wrist[3]{}; // the hands turn about the weapon anchor: heading, pitch, bank (radians, hands model)
    float arm_follow[3]{}; // the elbows turn about the anchor (radians)
    float kick_pos[3]{}; // fire impulse added to the hands offset (metres)
    float kick_rot[3]{}; // fire impulse added to the hands offset (degrees, heading, pitch, bank)
};
extern SAdsMotion g_ads_motion;
void AdsMotion_OnShot(bool aimed);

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

    // Steps the sway springs for the HUD slot holding `item` (called from CHudItem::UpdateHudAdditional
    // once per frame) and applies the sway to `trans`, so the model, particles, sounds, laser origin and
    // detector UI stay visually coherent. B1: the ballistic ray is kept clean separately -- setup_firedeps
    // recovers the pre-sway item transform as sway_world^-1 * swayed and stores it as vShotPoint/vShotFD.
    void UpdateWeapon(CHudItem* item, CActor* actor, Fmatrix& trans);

    // Marks the slot holding `item` sway-free for this frame (per-item opt-outs: allow_inertion /
    // zoom_inertion_allow, CPda / CMissile -- S8). Springs are kept, so re-allowing is snap-free.
    void ClearWeapon(const CHudItem* item);

    // Returns the cached world-space sway for the slot holding `item` (B1 ballistic ray:
    // setup_firedeps recovers the clean item transform as sway_world^-1 * swayed).
    // Returns false when the slot has no valid sway (including ADS with weapon sway disabled or zero user scale).
    bool GetSwayWorld(const CHudItem* item, Fmatrix& out) const;

private:
    CImmersionMotion() = default;

    // True HUD slot (0/1) currently holding `item`, or -1 when detached / player_hud unavailable
    int SlotForItem(const CHudItem* item) const;

    // Per-slot weapon sway state (S4: slots no longer share springs, pivots or stride phase)
    struct SWeaponSlot
    {
        SImmersionSpring yaw;
        SImmersionSpring pitch;
        SImmersionSpring roll;
        SImmersionSpring x;
        SImmersionSpring y;
        SImmersionSpring z;
        u32 last_frame{u32(-1)};
        u16 last_item_id{u16(-1)};
        Fvector aim_pivot{0.08f, -0.02f, 0.30f};
        Fvector aim_rot{};
        bool has_aim_pivot{false};
        float stride_phase{0.f};
        float z_mult{0.f}; // aim factor of the sway amounts, lagging on the way in (scope-axis)
        u32 z_mult_frame{u32(-1)};
        Fmatrix sway_world;
        bool sway_valid{false};
    };
    SWeaponSlot m_wpn[2];

    // Frame / continuity tracking
    bool m_initialized{false};
    u32 m_last_hook_time_ms{0}; // Device.dwTimeGlobal at the last camera-hook call (R7; u32 ms diffs are wrap-safe)
    const CActor* m_last_actor_ptr{nullptr};
    u16 m_last_actor_id{u16(-1)};

    // Previous kinematic state
    float m_prev_yaw{0.f};
    float m_prev_pitch{0.f};
    Fvector m_prev_pos{0.f, 0.f, 0.f};
    Fvector m_prev_local_vel{0.f, 0.f, 0.f};
    bool m_prev_in_air{false};
    bool m_prev_crouch{false};
    bool m_prev_landing{false};
    float m_peak_air_down_speed{0.f};
    bool m_landing_armed{false}; // S3: single landing edge, disarmed on first trigger

    // Low-pass filtered kinematic inputs (removes micro-jitter for DLSS-G Optical Flow)
    float m_yaw_vel_ema{0.f};
    float m_pitch_vel_ema{0.f};
    Fvector m_local_vel_ema{0.f, 0.f, 0.f};
    Fvector m_local_accel_ema{0.f, 0.f, 0.f};
    float m_ads_blend{0.f};
    float m_ui_blend{1.f};

    // Camera 2nd-order springs (roll, pitch, vertical mass dip, forward/back braking surge, lateral sway)
    SImmersionSpring m_cam_roll;
    SImmersionSpring m_cam_pitch;
    SImmersionSpring m_cam_y;
    SImmersionSpring m_cam_surge;
    SImmersionSpring m_cam_lat;
};
