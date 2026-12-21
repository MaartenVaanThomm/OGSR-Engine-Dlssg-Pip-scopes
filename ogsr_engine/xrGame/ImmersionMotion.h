#pragma once

#include "../Include/romeo_ads.h"
#include "../Include/romeo_hands.h"
#include "../Include/romeo_guidance.h"
#include "../Include/romeo_pan.h"

class CActor;
class CCameraBase;
class CHudItem;

// Console variables (registered in console_commands.cpp, persisted in user_ogsr.ltx)
extern int g_immersion_motion;
extern int g_immersion_weight_scale;
extern float g_immersion_cam_scale;
extern float g_immersion_wpn_scale;
extern float g_immersion_wpn_roll;
// Weapon springs from the hip (stiffness and damping multipliers; aiming has its own, g_immersion_ads_*)
extern float g_immersion_wpn_stiffness;
extern float g_immersion_wpn_damping;
extern float g_immersion_cam_stiffness;
extern float g_immersion_ads_keep;
extern int g_immersion_ads_wpn;
extern float g_immersion_ads_wpn_scale;
// Weapon hinge while aiming (any sight): the weapon turns about the wrist of the hand on the trigger and rolls
// about the bore. Turn direction, from the hip and aiming: 1 = the front of the weapon leads a turn, 0 = it lags
// behind (the PR #8 hip behaviour).
extern int g_immersion_ads_lead;
// Hip fire: scale of the turn-driven weapon rotation (1 = the PR #8 amount) and the share of it on slow turns
// (progressive: the full amount on fast flicks)
extern float g_immersion_hip_turn;
extern float g_immersion_hip_turn_soft;
// Aiming: weapon spring stiffness (x the hip value) and yaw/pitch damping at full aim
extern float g_immersion_ads_stiffness;
extern float g_immersion_ads_damping;
// Aim-in: scale of the approach error (where the weapon arrives from, from the motion before aiming; 0 = off)
// and of its settle time (1 = ~0.4 s still, ~1 s after moving)
extern float g_immersion_aim_settle;
extern float g_immersion_aim_settle_time;
// Aim-in mount (any sight): the weapon goes forward on the arms while the stock is brought to the shoulder, then
// back to the eye in one smooth move (pipdlssg::AimMountProfile). Scale of the push (0 = off) and of its time (1 = 0.5 s still)
extern float g_immersion_aim_mount;
// Turn pivot while aiming, from the trigger hand (0) along the bore to the muzzle (1); 0.2 = about the magazine
extern float g_immersion_aim_pivot;
// Aiming on the arms: forward/back from the weapon's swing (push, and the pitch part, sign adjustable) and breathing
extern float g_immersion_ads_push;
extern float g_immersion_ads_push_pitch;
extern float g_immersion_ads_breath;
// 1 = each shot-kick axis springs back at its own rate (organic, curving return); 0 = one spring for all
extern int g_pip_kick_axes;
extern float g_immersion_aim_mount_time;
// 1 = one log line per frame for 1.2 s from the aim click: the path of the weapon to the eye (HudItem.cpp)
extern int g_pip_aim_path_log;
extern int g_pip_romeo_motion;
extern int g_pip_romeo_support;
extern int g_pip_romeo_momentum;
extern int g_pip_romeo_pan;
extern int g_pip_scope_axis;
extern int g_pip_trigger_pivot;
extern int g_pip_springs;
extern float g_pip_move_threshold;
extern float g_pip_turn_stiffness;
extern float g_pip_roll_stiffness;
extern float g_pip_return_speed;
extern float g_pip_rebound;
extern int g_pip_romeo_366;
extern float g_pip_brake;
extern float g_pip_blackout;
extern float g_pip_walk_optics;
extern float g_pip_move_blur;
extern float g_pip_move_time;
extern float g_pip_shot_blur;
extern float g_pip_shot_time;
void RecordPipMouse(int dx, int dy, float yawDelta, float pitchDelta);
bool TracePipFrame(u32 frame);
extern int g_pip_romeo_glass;
extern int g_pip_romeo_field;
// Shot kick while aiming: the shoulder pivot of the muzzle rise, metres from the eye (right, up, forward)
extern Fvector g_immersion_kick_shoulder;
// Armed by g_immersion_hinge_info: the next full aim prints the hinge points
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
    // pipRest: pozycja odniesienia okularu obliczona w tej samej klatce przez HUD.
    void UpdateWeapon(CHudItem* item, CActor* actor, Fmatrix& trans, const Fmatrix& hudView, float hudRoll, Fmatrix* pipRest = nullptr);

    // Marks the slot holding `item` sway-free for this frame (per-item opt-outs: allow_inertion /
    // zoom_inertion_allow, CPda / CMissile -- S8). Springs are kept, so re-allowing is snap-free.
    void ClearWeapon(const CHudItem* item);
    Fvector4 PipResponse(u16 id, const romeoads::Controller& state) const;

    // A shot through a PiP scope: starts a short visual kick of the weapon in the slot holding `item`
    // (towards the eye, eyepiece down, muzzle up), `amp` = 1 for a medium rifle. Applied in UpdateWeapon
    // AFTER sway_world is cached, so setup_firedeps' clean transform keeps it and the scope-axis arc
    // (clean -> visible) does not: bullets, recoil and the PiP image are unchanged.
    void OnShotKick(const CHudItem* item, float amp);

    // Returns the cached world-space sway for the slot holding `item` (B1 ballistic ray:
    // setup_firedeps recovers the clean item transform as sway_world^-1 * swayed).
    // Returns false when the slot has no valid sway (including ADS with weapon sway disabled or zero user scale).
    bool GetSwayWorld(const CHudItem* item, Fmatrix& out) const;
    // Dopiero po CalculateBones i warstwach animacji znamy aktualne punkty obu dloni.
    bool SolvePipHands(CHudItem* item, const Fmatrix& view, const Fvector& right, const Fvector* left,
                       const Fmatrix* undoWalk, Fmatrix& delta);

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
        // Shot kick while aiming (underdamped: peaks ~40 ms after the shot, then bounces; OnShotKick)
        SImmersionSpring kick_z;
        SImmersionSpring kick_y;
        SImmersionSpring kick_x;
        SImmersionSpring kick_pitch;
        SImmersionSpring kick_yaw;
        SImmersionSpring kick_roll;
        u32 kick_frame{u32(-1)};
        u32 shot_count{0};
        Fvector kick_shoulder{}; // shoulder pivot in the frame of trans, last frame
        // Aim-in approach error (pipdlssg::AimApproachError): set when aiming starts, settles to 0
        SImmersionSpring settle_x;
        SImmersionSpring settle_y;
        SImmersionSpring settle_z;
        SImmersionSpring settle_yaw;
        SImmersionSpring settle_pitch;
        float settle_omega{10.f};
        u32 aim_count{0};
        bool was_zoomed{false};
        // Aim-in mount (pipdlssg::AimMountProfile): forward push and side offset at the click, brought back to the
        // eye over mount_time by pipdlssg::AimMountDecay
        float mount_push{0.f};
        float mount_side{0.f};
        float mount_time{0.5f};
        float mount_t{0.f};
        float mount_k{0.f}; // share of the push left this frame
        // ADS factor for the sway amounts (multipliers, limits, damping): follows the aim factor with a lag on the
        // way in, so the motion from before aiming carries into the aim-in
        float z_mult{0.f};
        u32 z_mult_frame{u32(-1)};

        void ResetExtras()
        {
            kick_z.Reset();
            kick_y.Reset();
            kick_x.Reset();
            kick_pitch.Reset();
            kick_yaw.Reset();
            kick_roll.Reset();
            settle_x.Reset();
            settle_y.Reset();
            settle_z.Reset();
            settle_yaw.Reset();
            settle_pitch.Reset();
            mount_push = mount_side = mount_t = mount_k = 0.f;
            was_zoomed = false;
            z_mult = 0.f;
        }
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

    struct GuideState
    {
        romeohands::Guidance response{};
        romeohands::PanMotion pan{};
        romeohands::Brake brake{};
        romeoads::Defocus blur{}, movement{};
        romeoads::AimFocusGate focusGate{};
        bool base366{}, scopeAxis{};
        int mode{-1};
        int dx{}, dy{};
        unsigned events{};
        bool trace{};
        romeohands::ArmMount sample{};
        bool moving{}, reset{};
        float yaw{}, pitch{}, yawRate{}, pitchRate{};
        float mass{3.5f};
        u16 id{u16(-1)};
        u32 frame{u32(-1)};
        Fvector shift{};
        float heading{}, bank{};
    } m_guide;

    struct HandState
    {
        romeohands::Rig rig{};
        romeohands::Shoulders shoulders{};
        romeohands::Layers layers{};
        bool support{};
        Fvector direction{0.f,0.f,1.f};
        u32 frame{u32(-1)};
        u16 id{u16(-1)};
        bool paired{};
    } m_hands;
    // Low-pass filtered kinematic inputs (removes micro-jitter for DLSS-G Optical Flow)
    float m_yaw_vel_ema{0.f};
    float m_breath_phase{0.f}; // [Dec 2026] breathing cycle while aiming [cycles]
    float m_pitch_vel_ema{0.f};
    Fvector m_local_vel_ema{0.f, 0.f, 0.f};
    // Motion of the last ~0.5 s (aim-in approach error, shot kick spread): local velocity, camera turn speed
    Fvector m_move_mem{0.f, 0.f, 0.f};
    float m_turn_mem_yaw{0.f};
    float m_turn_mem_pitch{0.f};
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
