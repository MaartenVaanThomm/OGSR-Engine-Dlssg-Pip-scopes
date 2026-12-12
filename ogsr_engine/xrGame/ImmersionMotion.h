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
// Weapon hinge while aiming (any sight): the weapon turns about the hand on the trigger (the hands' anchor bone)
// instead of a point just behind the eye, and rolls about the bore. 1 = the front of the weapon (hand on the
// handguard) leads a turn, 0 = it lags behind. Hip fire is unchanged.
extern int g_immersion_ads_lead;
// One-shot: the next weapon update prints the hinge points (g_immersion_hinge_info)
extern bool g_immersion_hinge_info_req;
// Scope axis: 1 = shots (hip fire and aiming) and the PiP scope image follow the visible weapon, its sway
// included; 0 = rule B1 (shots ignore the sway). Used in Actor_Weapon.cpp (g_fireParams) and Actor.cpp
// (PipScope_UpdateAxis).
extern int g_immersion_shot_axis;
// PiP scopes. Aim-in: sideways/up-down position and rotation converge this many times faster than the
// distance (1 = vanilla), so the scope reaches the eye axis first (HudItem.cpp). Kick: strength of the
// visual kick when firing through a PiP scope (0 = off); it moves only the visible weapon, never the
// shot ray or the PiP image (applied after the cached sway, see CImmersionMotion::OnShotKick).
extern float g_pip_aim_align;
extern float g_pip_kick;

// camDir turned by the arc from the clean (unswayed) barrel direction to the visible one, normalized.
// Returns camDir when the arc is undefined (see pipdlssg::RotateByArc).
Fvector ImmersionShotAxisTurn(const Fvector& camDir, const Fvector& clean, const Fvector& visible);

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

    // A shot through a PiP scope: starts a short visual kick of the weapon in the slot holding `item`
    // (towards the eye, eyepiece down, muzzle up), `amp` = 1 for a medium rifle. Applied in UpdateWeapon
    // AFTER sway_world is cached, so setup_firedeps' clean transform keeps it and the scope-axis arc
    // (clean -> visible) does not: bullets, recoil and the PiP image are unchanged.
    void OnShotKick(const CHudItem* item, float amp);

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
        Fmatrix sway_world;
        bool sway_valid{false};
        // PiP shot kick (critically damped, peaks ~40 ms after the shot)
        SImmersionSpring kick_z;
        SImmersionSpring kick_y;
        SImmersionSpring kick_pitch;
        u32 kick_frame{u32(-1)};
        // Weapon hinge points of the last frame, in the frame of trans (for g_immersion_hinge_info)
        Fvector hinge_hand{};
        Fvector hinge_bore{};
        bool hinge_hand_ok{false};
        bool hinge_bore_ok{false};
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
