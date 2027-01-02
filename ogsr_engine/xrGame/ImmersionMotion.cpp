#include "stdafx.h"
#include "ImmersionMotion.h"
#include "PipAds.h"
#include "../Include/pip_ads_classic.h"
#include "../Include/pip_ads_camera.h"
#include "ActorCondition.h"
#include "ImmersionReplay.h"
#include "../Include/pip_dlssg_math.h"

#include "Actor.h"
#include "ActorEffector.h"
#include "Weapon.h"
#include "WeaponKnife.h"
#include "WeaponBinoculars.h"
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
#include "../xr_3da/xr_input.h"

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


int g_iron_ads_classic{1};
int g_hip_classic{1};
int g_unarmed_classic{1};
float g_unarmed_sens{1.f};
float g_head_shake{1.f};
float g_safe_height{0.f};
int g_safe_turn_cushion{pipads::Carry::defaultTurnCushion};
pipads::HipSettings g_hip_spring{};
int g_safe_remember{1};
int g_safe_on_draw{0};
int g_canted_dot{1};
int g_pip_ads_mode{2};
int g_pip_ads_classic{1};
int g_pip_ads_blackout{2};
int g_pip_ads_log{0};
int g_pip_ads_ik{1};
int g_pip_ads_stock{1};
int g_pip_ads_body{1};
int g_pip_ads_optics{1};
float g_pip_ads_eye{1.f};
float g_pip_ads_inertia{1.f};
float g_pip_ads_weight{1.f};
float g_pip_ads_walk_image{1.f};
int r__scope_transmission{100};
float r__scope_distortion{1.f};
float r__scope_fisheye{.2f};
float r__scope_edge_warp{.2f};
float r__scope_edge_radius{0.f};
float r__scope_edge_falloff{8.f};
pipads::FocusSettings g_pip_focus{};
float g_pip_tunnel_time{1.4f};
float g_pip_ads_aim_smoothing{25.f};
float g_iron_center_speed{1.5f};
float g_pip_ads_raise_scale{1.35f};
float g_pip_ads_lower_scale{1.10f};
extern int ps_r_3dss_pip;
extern float g_3dss_pip_fov;

namespace pipads
{
struct Runtime
{
    Rig rig{};
    ClassicRig classic{};
    HipFilter hipYaw{}, hipPitch{};
    HipTurn turn{};
    FocusState focus{};
    Input input{};
    u32 frame{u32(-1)}, tick{};
    Fvector control{0.f,0.f,1.f};
    u16 id{u16(-1)};
    const CHudItem* owner{};
    int mode{};
    float yaw{}, pitch{};
    float lastHeight{}, lastRoll{}, heightRate{}, leanRate{}, lastX{}, lastY{};
    u32 lastContact{};
    float dx{}, dy{};
    int rawX{}, rawY{}, events{};
    Fvector position{}, velocity{}, acceleration{};
    Pose output{};
    Sample sample{};
    Fmatrix shotView{};
    bool scope{}, wasOptical{};
    StockGeometry geometry{};
    u32 geometryFrame{u32(-1)};
};
static Runtime runtime;

// The camera belongs to the viewer. Changing the HUD item only resets the
// weapon rig, never the filter, accumulated input or torso direction.
struct ViewHistory
{
    const CActor* owner{};
    const CInventoryItem* tool{};
    u32 frame{u32(-1)}, tick{}, cameraTick{};
    Fvector position{};
    FollowView eye{};
    CameraFollow camera{};
    Carry body{};
    LookMix sensitivity{};
    float yaw{}, pitch{};
    const CWeapon* displayed{};
    Fvector offset{}, residual{};
    bool presented{};

    void MatchTravel(const CWeapon* gun, Fvector& travel)
    {
        // A newly attached rig has no previous stride. Fade just the difference
        // in world translation, never the actual control direction or recoil.
        if (presented && displayed != gun) residual.sub(offset,travel);
        if (residual.square_magnitude() > .0000000001f)
        {
            travel.add(residual);
            LimitTravel(Device.vCameraPosition,travel);
        }
        presented = true;
        displayed = gun;
        offset = travel;
    }
};
static ViewHistory viewer;

static bool UseClassic()
{
    return g_pip_ads_mode == 2 && g_pip_ads_classic && g_pip_ads_optics;
}

void LimitTravel(const Fvector& origin, Fvector& travel)
{
    const float d = travel.magnitude();
    if (!(d > .001f) || !g_pGameLevel) return;
    Fvector n;
    n.set(travel).div(d);
    // Keep the near plane on the player's side of intervening geometry.
    const float margin = VIEWPORT_NEAR+.01f;
    collide::rq_result hit{nullptr,d+margin,-1};
    const collide::ray_defs ray{origin,n,hit.range,CDB::OPT_CULL,collide::rqtBoth};
    collide::rq_results results;
    Level().ObjectSpace.RayQuery(results,ray,
        [](collide::rq_result& result, LPVOID data) {
            *static_cast<collide::rq_result*>(data) = result;
            return FALSE;
        }, &hit,nullptr,Level().CurrentEntity());
    if (hit.range < d+margin) travel.mul(clampr((hit.range-margin)/d,0.f,1.f));
}

bool Enabled(const CWeapon* weapon)
{
    return g_pip_ads_mode && ps_r_3dss_pip && g_immersion_motion && g_immersion_ads_wpn &&
        g_immersion_ads_wpn_scale > 0.f && g_immersion_wpn_scale > 0.f && weapon &&
        weapon->IsScopeAttached() && weapon->Is3dssEnabled() && !weapon->IsGrenadeMode();
}

bool Firearm(const CWeapon* weapon)
{
    return weapon && !weapon->IsGrenadeMode() && !smart_cast<const CWeaponKnife*>(weapon) &&
        !smart_cast<const CWeaponBinoculars*>(weapon);
}

static bool HandTool(CActor* actor)
{
    const auto* item = actor->inventory().ActiveItem();
    if (!item) return false;
    // A standalone detector is a placeholder for the port. An off-hand
    // detector must not override a pistol or change its aiming sensitivity.
    const auto slot = item->BaseSlot();
    if (slot == BOLT_SLOT || slot == GRENADE_SLOT || slot == DETECTOR_SLOT) return true;
    const auto* weapon = smart_cast<const CWeapon*>(item);
    return weapon && (smart_cast<const CWeaponKnife*>(weapon) || smart_cast<const CWeaponBinoculars*>(weapon));
}

// Empty hands count as unarmed with g_unarmed_classic 0 too: the earlier camera path uses this for
// its own turn response. Callers that belong to the Classic look check the setting themselves.
bool UnarmedLook(CActor* actor)
{
    const auto* item = actor->inventory().ActiveItem();
    if (!item) return true;
    if (!g_unarmed_classic) return false;
    if (HandTool(actor)) return true;
    const auto* weapon = smart_cast<const CWeapon*>(item);
    return weapon && (weapon->lowReady.requested || weapon->lowReady.stowing) &&
        !weapon->IsZoomed() && !weapon->IsCanted();
}

float LookWeight(CActor* actor)
{
    if (viewer.owner == actor && viewer.sensitivity.ready && Device.dwTimeGlobal-viewer.tick <= 100u)
        return viewer.sensitivity.Weight();
    return g_unarmed_classic && UnarmedLook(actor) ? 1.f : 0.f;
}

const Carry& SafeCarry(const Carry& fallback)
{
    return g_unarmed_classic && viewer.frame == Device.dwFrame && viewer.body.following ? viewer.body : fallback;
}

const Carry* ToolCarry(const CHudItem* item)
{
    return item && viewer.frame == Device.dwFrame && viewer.tool == &item->item() ? &viewer.body : nullptr;
}

bool IronEnabled(const CWeapon* weapon)
{
    return g_iron_ads_classic && g_immersion_motion && g_immersion_ads_wpn && g_immersion_ads_wpn_scale > 0.f &&
        g_immersion_wpn_scale > 0.f && Firearm(weapon) && weapon->IsZoomEnabled() && !weapon->IsScopeAttached();
}

static bool HipEnabled(const CWeapon* weapon)
{
    return g_hip_classic && g_immersion_motion && g_immersion_wpn_scale > 0.f && Firearm(weapon);
}

// Use the very same hip fraction for the old strafe spring and the new
// presentation layer, including a direct transition from ADS to cant.
struct ViewMix
{
    bool scope, iron, hip;
    float progress, loose;
    Handling handling;

    explicit ViewMix(const CWeapon* weapon)
        : scope(Enabled(weapon)), iron(IronEnabled(weapon)), hip(HipEnabled(weapon)),
          progress(!weapon ? 0.f : (scope || iron) ? weapon->PipVisual().size : weapon->GetZRotatingFactor()),
          loose(0.f)
    {
        const float cant = weapon && g_immersion_motion && g_immersion_wpn_scale > 0.f ? weapon->cant.Blend() : 0.f;
        handling = BlendHandling(hip,iron,scope,progress,cant);
        if (g_camera_mode.active && hip)
            loose = LooseCameraWeight(handling.hip,progress,cant,weapon->IsZoomed(),weapon->IsCanted());
    }
};

const Fmatrix* ShotView(const CHudItem* item)
{
    return item && runtime.owner == item && runtime.frame == Device.dwFrame &&
        runtime.sample.handling.Ordinary() > 0.f ? &runtime.shotView : nullptr;
}

void Mouse(int dx, int dy, float horizontal, float vertical)
{
    if (viewer.owner)
    {
        viewer.yaw += horizontal;
        viewer.pitch += vertical;
    }
    if (!runtime.owner) return;
    runtime.rawX += dx;
    runtime.rawY += dy;
    runtime.dx += horizontal;
    runtime.dy += vertical;
    ++runtime.events;
}

void FocusShot(const CWeapon* weapon)
{
    if (weapon && runtime.scope && runtime.owner == weapon && runtime.id == weapon->ID() &&
        weapon->IsZoomed() && g_pip_ads_optics && g_pip_focus.shotStrength > 0.f)
        runtime.focus.OnShot();
}

bool Read(const CHudItem* item, Sample& out)
{
    if (!item || runtime.owner != item || runtime.mode != g_pip_ads_mode ||
        Device.dwTimeGlobal-runtime.tick > 100u || runtime.frame == u32(-1) || Device.Paused())
        return false;
    if ((runtime.sample.handling.scope > 0.f && runtime.sample.classic != UseClassic()) ||
        (runtime.sample.classic && runtime.frame != Device.dwFrame)) return false;
    out = runtime.sample;
    if (!runtime.scope || out.handling.scope <= 0.f) return true;
    out.focusRadius = runtime.focus.Radius(g_pip_focus);
    // The local actor selects the current scope FOV after the camera callback.
    // Wait until HUD publication to project the control ray into both images.
    const auto& c = runtime.control;
    const auto screen = Project(c.x,c.y,c.z,Device.mProject._11,Device.mProject._22);
    const float sy = g_3dss_pip_fov > 1.f ? 1.f/std::tan(.5f*deg2rad(clampr(g_3dss_pip_fov,1.f,150.f))) : 0.f;
    const auto capture = Project(c.x,c.y,c.z,sy*Device.fASPECT,sy);
    out.aim.set(screen.x,screen.y,out.classic ? 0.f : capture.x,out.classic ? 0.f : capture.y);
    // A native fixed scope can export a digital zoom of 1 while the capture
    // is already magnified. Measure the two vertical projection scales.
    out.opticalPower = sy > 0.f && Device.mProject._22 > .001f ? sy/Device.mProject._22 : 0.f;
    return true;
}

float PoseAmount(float progress)
{
    return Ease(progress)*g_pip_ads_weight*clampr(g_immersion_ads_wpn_scale*g_immersion_wpn_scale,0.f,1.5f);
}

// Presentation precedes skeleton evaluation. Only the neutral bone lengths
// and locations are reused, never an old direction, angle or camera position.
void RecordSupport(const CHudItem* item, const StockGeometry& geometry)
{
    if (!item || runtime.owner != item) return;
    runtime.geometry = geometry;
    runtime.geometryFrame = Device.dwFrame;
}

static Fmatrix FollowRotation(const Fmatrix& basis, const FollowView& eye, float heading, float elevation, float k)
{
    Fmatrix clean, inv, tracked, change, view;
    clean.setHPB(heading,elevation,0.f);
    inv.invert(clean);
    tracked.setHPB(heading+k*std::remainder(eye.heading-heading,float(PI_MUL_2)),
                   elevation+k*(eye.pitch-elevation),k*eye.roll);
    change.mul_43(tracked,inv);
    view.mul_43(change,basis);
    return view;
}

// View only, as in SlopRay: the gun stays on the control direction.
static void ShakeView(Fmatrix& view, const HeadShake& shake, float k)
{
    if (shake.yaw == 0.f && shake.pitch == 0.f && shake.roll == 0.f) return;
    const float gain = k*ReadImmersionFloat(g_head_shake,1.f,0.f,2.f);
    if (!(gain > 0.f)) return;
    Fmatrix turn;
    turn.setHPB(gain*shake.yaw,gain*shake.pitch,gain*shake.roll);
    view.mulB_43(turn);
}

static Locomotion ReadLocomotion(CActor* actor, float aiming)
{
    Locomotion gait;
    const u32 flags = actor->MovingState();
    gait.strafe = (flags & mcRStrafe ? 1.f : 0.f)-(flags & mcLStrafe ? 1.f : 0.f);
    gait.peek = (flags & (mcLLookout|mcRLookout)) != 0;
    auto* support = actor->character_physics_support();
    if (auto* movement = support ? support->movement() : nullptr)
    {
        Fvector velocity{};
        movement->GetCharacterVelocity(velocity);
        const float speed = std::sqrt(velocity.x*velocity.x+velocity.z*velocity.z);
        gait.speed = HeadSpeed(speed,actor->GaitSpeed(false),actor->GaitSpeed(true),(flags & mcCrouch) != 0,aiming > .5f);
    }
    return gait;
}

static bool AdvanceView(CActor* actor, bool betweenUpdates, float heading, float elevation, float aiming, float loose)
{
    auto& state = viewer;
    const auto now = Device.dwTimeGlobal;
    const auto position = actor->XFORM().c;
    if (state.owner != actor || now-state.tick > 100u || position.distance_to_sqr(state.position) > 6.25f)
    {
        state = ViewHistory{};
        state.owner = actor;
    }
    if (!betweenUpdates) state.cameraTick = now;
    if (state.frame == Device.dwFrame) return true;
    const float fixed = ImmersionReplay::FixedDt();
    const float dt = fixed > 0.f ? fixed : Device.fTimeDelta;
    if (!(dt > .00001f && dt <= .1f)) { state = ViewHistory{}; return false; }
    state.tick = now;
    state.frame = Device.dwFrame;
    state.position = position;
    if (!betweenUpdates)
    {
        state.camera.CarryCamera(heading,elevation,-state.yaw,-state.pitch);
        state.yaw = state.pitch = 0.f;
    }
    const auto gait = loose > 0.f ? ReadLocomotion(actor,aiming) : Locomotion{};
    state.eye = state.camera.Update(heading,elevation,dt,ReadImmersionFloat(g_pip_ads_aim_smoothing,25.f,1.f,60.f),
                                    aiming,g_iron_center_speed,gait,loose);
    state.body.Follow(state.eye.heading,state.eye.pitch,dt,g_safe_turn_cushion);
    state.sensitivity.Step(g_unarmed_classic && UnarmedLook(actor),dt);
    state.residual.mul(std::exp(-dt/.050f));
    return true;
}

static void PresentUnarmed(float heading, float elevation)
{
    auto& state = viewer;
    Fmatrix basis;
    basis.set(Device.vCameraRight,Device.vCameraTop,Device.vCameraDirection,Fvector{});
    auto view = FollowRotation(basis,state.eye,heading,elevation,1.f);
    if (g_camera_mode.active) ShakeView(view,state.camera.shake,1.f);
    Fvector travel;
    travel.mul(view.i,state.eye.hipX).mad(view.j,state.eye.hipY);
    LimitTravel(Device.vCameraPosition,travel);
    state.MatchTravel(nullptr,travel);
    Device.vCameraPosition.add(travel);
    Device.vCameraDirection.set(view.k);
    Device.vCameraRight.set(view.i);
    Device.vCameraTop.set(view.j);
    Device.mView.build_camera_dir(Device.vCameraPosition,view.k,view.j);
}

void PresentEye(CActor* actor, bool betweenUpdates)
{
    auto& r = runtime;
    if (betweenUpdates)
    {
        if (viewer.owner != actor || viewer.frame == Device.dwFrame || Device.Paused() ||
            Device.dwTimeGlobal-viewer.cameraTick > 100u || Device.dwPrecacheFrame) return;
        // Restore the clean manager pose on every intermediate frame. Starting at
        // the eye presented last frame would integrate the same offset repeatedly.
        Fmatrix clean;
        actor->Cameras().camera_Matrix(clean);
        Device.vCameraPosition.set(clean.c);
        Device.vCameraDirection.set(clean.k);
        Device.vCameraRight.set(clean.i);
        Device.vCameraTop.set(clean.j);
        Device.mView.build_camera_dir(clean.c,clean.k,clean.j);
    }
    auto* active = actor->inventory().ActiveItem();
    auto* weapon = smart_cast<CWeapon*>(active);
    const bool blocked = !actor->g_Alive() || actor->Holder() || actor->IsTalking() || !g_player_hud ||
        g_player_hud->script_anim_part != u8(-1) || g_player_hud->script_anim_item_model ||
        (g_hud && HUD().GetUI() && HUD().GetUI()->MainInputReceiver() && !IsWeaponInspectMenuOpen());
    const auto [scope,iron,hip,progress,loose,handling] = ViewMix(weapon);
    const bool optical = scope && (weapon->IsZoomed() || progress > 0.f);
    const bool classic = !optical || UseClassic();
    const bool attached = !blocked && weapon && weapon->HudItemData() &&
        g_player_hud->attached_item(0) == weapon->HudItemData();
    const bool hands = !blocked && g_immersion_motion && g_unarmed_classic &&
        g_player_hud->script_anim_offset_factor <= .001f &&
        ((!hip && UnarmedLook(actor)) || (hip && !attached));
    const bool armed = attached && (!classic || g_player_hud->script_anim_offset_factor <= .001f) &&
        (handling.Total() > 0.f || optical || (iron && weapon->IsZoomed()));
    if (!hands && !armed)
    {
        if (r.owner) r = Runtime{};
        if (viewer.owner) viewer = ViewHistory{};
        return;
    }
    const Fvector aim = Device.vCameraDirection;
    float heading{}, elevation{};
    aim.getHP(heading,elevation);
    const float aiming = hands || !classic ? 0.f : hip ? Ease(progress)+handling.canted : 1.f;
    if (Device.Paused() || Device.dwPrecacheFrame ||
        !AdvanceView(actor,betweenUpdates,heading,elevation,aiming,hands && g_camera_mode.active ? 1.f : loose)) return;
    viewer.tool = hands && HandTool(actor) ? active : nullptr;
    if (hands)
    {
        if (r.owner) r = Runtime{};
        PresentUnarmed(heading,elevation);
        return;
    }

    auto* camera = actor->cam_FirstEye();
    const float replay = ImmersionReplay::FixedDt();
    const u32 now = Device.dwTimeGlobal;
    const u32 elapsed = now-r.tick;
    const auto position = actor->XFORM().c;
    const bool reset = r.owner != weapon || r.id != weapon->ID() || r.mode != g_pip_ads_mode ||
        r.scope != scope || elapsed > 100u || position.distance_to_sqr(r.position) > 6.25f;
    const float dt = replay > 0.f ? replay :
        (reset || r.frame+1u == Device.dwFrame ? Device.fTimeDelta : float(elapsed)*.001f);
    if (reset)
    {
        r = Runtime{};
        r.owner = weapon;
        r.id = weapon->ID();
        r.mode = g_pip_ads_mode;
        r.scope = scope;
        r.yaw = camera->yaw;
        r.pitch = camera->pitch;
        r.position = position;
        r.lastHeight = actor->CurrentHeight;
        r.lastRoll = actor->Orientation().roll;
        r.lastContact = actor->StepSerial();
    }
    else if (r.sample.classic != classic)
    {
        r.classic = {};
        r.rig = {};
        r.sample = {};
        r.geometryFrame = u32(-1);
        r.focus = {};
        r.frame = u32(-1);
    }
    if (reset || (optical && !r.wasOptical) || !r.sample.session)
    {
        static u32 session{};
        session = session % 0x00ffffffu + 1u; // exactly representable in the shader packet
        r.sample.session = session;
    }
    r.wasOptical = optical;
    r.sample.classic = classic;
    r.sample.handling = handling;
    r.shotView = Device.mView;
    r.classic.eye = viewer.eye;
    // A second scheduler invocation may publish again, but never charges another step.
    if (r.frame != Device.dwFrame && dt > .00001f && dt <= .1f && !Device.Paused())
    {
        r.frame = Device.dwFrame;
        r.tick = now;
        auto& in = r.input;
        const float u = std::remainder(camera->yaw-r.yaw,float(PI_MUL_2));
        const float v = std::remainder(camera->pitch-r.pitch,float(PI_MUL_2));
        r.yaw = camera->yaw;
        r.pitch = camera->pitch;
        // Mouse deltas already include the game's PiP sensitivity. Never filter control.
        in.horizontal = clampr((r.events ? r.dx : u)/dt,-12.f,12.f);
        in.vertical = clampr((r.events ? r.dy : v)/dt,-10.f,10.f);
        if (classic && handling.hip > 0.f && weapon->lowReady.phase < 1.f)
        {
            const float mass = ComputeMassFactor(weapon);
            const float strength = g_hip_spring.strength*std::sqrt(mass)*ReadImmersionFloat(g_immersion_wpn_scale,1.f,0.f,2.5f);
            const float bank = ReadImmersionFloat(g_immersion_wpn_roll,1.f,0.f,2.5f);
            r.turn.Step(r.dx,r.dy,dt,mass,ReadImmersionFloat(g_immersion_wpn_stiffness,1.f,.4f,2.5f),
                ReadImmersionFloat(g_immersion_wpn_damping,1.f,.5f,1.8f),g_hip_spring);
            r.sample.turnYaw = clampr(strength*r.turn.yaw.x,-deg2rad(8.f),deg2rad(8.f));
            r.sample.turnPitch = clampr(strength*r.turn.pitch.x,-deg2rad(6.5f),deg2rad(6.5f));
            r.sample.turnRoll = clampr(strength*bank*r.turn.roll.x,-deg2rad(15.f),deg2rad(15.f));
        }
        else
        {
            r.turn = {};
            r.sample.turnYaw = r.sample.turnPitch = r.sample.turnRoll = 0.f;
        }
        if (classic && handling.hip > 0.f && !weapon->IsCanted() && !weapon->lowReady.Active())
        {
            r.sample.hipYawHold = r.hipYaw.Step(r.dx,dt);
            r.sample.hipPitchHold = r.hipPitch.Step(r.dy,dt);
        }
        else
        {
            r.hipYaw = r.hipPitch = {};
            r.sample.hipYawHold = r.sample.hipPitchHold = 0.f;
        }
        in.reference = r.mode == 2;
        in.inertia = ReadImmersionFloat(g_pip_ads_inertia,1.f,0.f,1.5f);
        in.guided = (classic || in.reference) && g_pip_ads_stock && in.inertia > 0.f;
        in.mouseDriven = r.events > 0;
        if (r.dx != 0.f || r.dy != 0.f) r.sample.quietMs = 0.f;
        else if (r.sample.quietMs >= 0.f) r.sample.quietMs += dt*1000.f;
        in.kg = g_immersion_weight_scale ? ReadImmersionFloat(weapon->Weight(),3.5f,1.4f,8.f) : 3.5f;
        in.stamina = Unit(actor->conditions().GetPower());
        const auto flags = actor->MovingState();
        auto* mv = actor->character_physics_support() ? actor->character_physics_support()->movement() : nullptr;
        in.body = g_pip_ads_body != 0;
        in.ladder = (flags & mcClimb) || (mv && mv->Environment() == CPHMovementControl::peAtWall);
        in.crouch = (flags & mcCrouch) != 0;
        in.grounded = in.body && mv ? !in.ladder && mv->Environment() == CPHMovementControl::peOnGround :
            !(flags & (mcFall | mcJump));
        // Sample actual travel before projecting into the rotating camera basis.
        Fvector vel{}, prev = r.velocity, acc;
        if (in.body && mv) mv->GetCharacterVelocity(vel);
        else vel.sub(position,r.position).div(dt);
        if (!_valid(vel)) vel.set(0.f,0.f,0.f);
        r.position = position;
        if (reset) prev = vel;
        in.speedY = clampr(vel.y,-20.f,20.f);
        in.contactSpeed = mv ? clampr(mv->GetContactSpeed(),0.f,12.f) : 0.f;
        in.footfall = actor->StepSerial() != r.lastContact ? actor->StepSide() : 0;
        r.lastContact = actor->StepSerial();
        const float height = actor->CurrentHeight, roll = actor->Orientation().roll;
        const float response = EmaAlpha(dt,.035f);
        r.heightRate += response*(clampr((height-r.lastHeight)/dt,-8.f,8.f)-r.heightRate);
        r.leanRate += response*(clampr((roll-r.lastRoll)/dt,-14.f,14.f)-r.leanRate);
        in.heightRate = r.heightRate;
        in.leanRate = r.leanRate;
        r.lastHeight = height;
        r.lastRoll = roll;
        r.velocity.lerp(prev,vel,EmaAlpha(dt,.045f));
        acc.sub(r.velocity,prev).div(dt);
        r.acceleration.lerp(r.acceleration,acc,EmaAlpha(dt,.055f));
        const float sy = std::sin(camera->yaw), cy = std::cos(camera->yaw);
        const Fvector right{cy,0.f,-sy}, ahead{sy,0.f,cy};
        in.right = clampr(right.dotproduct(r.velocity),-6.f,6.f);
        in.forward = clampr(ahead.dotproduct(r.velocity),-6.f,6.f);
        in.accelX = right.dotproduct(r.acceleration);
        in.accelZ = ahead.dotproduct(r.acceleration);
        in.mount = progress;
        if (r.sample.classic)
        {
            // The stride fit already filters speed. Use the clean horizontal
            // control basis even at a steep pitch and before the legacy EMA.
            const float s = std::sin(heading), c = std::cos(heading);
            in.right = c*vel.x+s*vel.z;
            in.forward = -s*vel.x+c*vel.z;
            // Use the same crouch distinction as the actor's collision box.
            const bool creep = in.crouch && !isActorAccelerated(flags,actor->IsZoomAimingMode());
            r.output = r.classic.UpdatePose(in,dt,heading,elevation,g_pip_ads_walk_image,creep);
            if (optical && g_pip_ads_log && XrLogMode())
            {
                const auto& eye = r.classic.eye;
                const auto& gait = r.classic.gait;
                Msg("[pip_classic] f=%u id=%u session=%u dt=%.6f quiet_ms=%.2f control=%.6f,%.6f eye=%.6f,%.6f,%.6f rate=%.3f xy_mm=%.3f,%.3f wrist=%.6f walk_mm=%.3f,%.3f,%.3f",
                    Device.dwFrame,unsigned(r.id),r.sample.session,dt,r.sample.quietMs,heading,elevation,
                    eye.heading,eye.pitch,eye.roll,eye.speed,1000.f*eye.x,1000.f*eye.y,r.output.stockRoll,
                    1000.f*gait.sharedX,1000.f*gait.sharedY,1000.f*gait.sharedZ);
            }
        }
        else
        {
            r.output = r.rig.Update(in,dt);
        }
        if (optical && g_pip_ads_log && XrLogMode())
            Msg("[pip_input] f=%u id=%u mode=%d dt=%.6f mouse=%d,%d n=%d rate=%.5f,%.5f mass=%.2f velocity=%.5f,%.5f,%.5f",
                Device.dwFrame,unsigned(r.id),r.mode,dt,r.rawX,r.rawY,r.events,in.horizontal,in.vertical,in.kg,
                r.sample.classic ? r.classic.armSide.v : r.rig.lateral.v,
                r.sample.classic ? r.classic.wrist.v : r.rig.bank.v,
                r.sample.classic ? 0.f : r.rig.depth.v);
        if (optical && g_pip_ads_log && XrLogMode())
            Msg("[pip_body] f=%u id=%u session=%u gap=%d ads=%.4f enabled=%d ground=%d low=%d step=%d beats=%d landings=%d speed=%.3f,%.3f,%.3f heightRate=%.3f leanRate=%.3f hand_mm=%.2f,%.2f,%.2f eye_mm=%.2f,%.2f",
                Device.dwFrame,unsigned(r.id),r.sample.session,int(betweenUpdates),in.mount,int(in.body),int(in.grounded),
                int(in.crouch),in.footfall,r.sample.classic ? -1 : r.rig.body.beats,
                r.sample.classic ? r.classic.body.landings : r.rig.body.landings,in.right,in.speedY,in.forward,
                in.heightRate,in.leanRate,1000.f*r.output.x,1000.f*r.output.y,1000.f*r.output.z,
                1000.f*r.output.eyeX,1000.f*r.output.eyeY);
        if (optical && g_pip_ads_log && XrLogMode() && !r.sample.classic)
            Msg("[pip_carry] f=%u id=%u session=%u quiet_ms=%.2f gain=%.3f rate=%.5f,%.5f travel_mm=%.3f,%.3f velocity_mm_s=%.3f,%.3f",
                Device.dwFrame,unsigned(r.id),r.sample.session,r.sample.quietMs,in.inertia,
                in.guided ? r.rig.guide.rateX : r.rig.momentum.rateX,in.guided ? r.rig.guide.rateY : r.rig.momentum.rateY,
                1000.f*r.output.carryX,1000.f*r.output.carryY,
                1000.f*(r.output.carryX-r.lastX)/dt,1000.f*(r.output.carryY-r.lastY)/dt);
        if (optical && g_pip_ads_optics && weapon->IsZoomed())
        {
            const bool strafe = (flags & (mcLStrafe|mcRStrafe)) != 0;
            const bool jumping = (flags & mcJump) && !in.grounded && !in.ladder;
            const float lift = in.heightRate+(jumping ? in.speedY : 0.f);
            r.focus.Step(g_pip_focus,dt,in.mouseDriven ? in.horizontal : 0.f,
                in.mouseDriven ? in.vertical : 0.f,strafe,in.right,lift,in.leanRate);
        }
        else
            r.focus = {};
        r.lastX = r.output.carryX;
        r.lastY = r.output.carryY;
        r.dx = r.dy = 0.f;
        r.events = r.rawX = r.rawY = 0;
    }
    // Do not publish zero-initialised heading on a paused or stalled
    // first frame, nor reuse a pose rejected by the HUD on that frame.
    if (r.sample.classic && (r.frame != Device.dwFrame || Device.Paused())) return;
    auto& sample = r.sample;
    sample.pose = r.output;
    sample.trace = optical && g_pip_ads_log && XrLogMode();
    sample.rollScale = ReadImmersionFloat(g_immersion_wpn_roll,1.f,0.f,2.5f);
    const float gain = ReadImmersionFloat(g_pip_ads_eye,1.f,0.f,1.5f);
    const float lens = handling.scope*gain;
    const float k = lens + (classic ? handling.Ordinary() : 0.f);
    // ApplyDevice has just restored the unmodified aim. Keep that direction in the
    // camera manager for picking, firing and the HUD; adjust the presented eye only.
    const auto& p = sample.pose;
    Fmatrix basis, yaw, pitch, view;
    basis.set(Device.vCameraRight,Device.vCameraTop,aim,Fvector{});
    if (sample.classic)
    {
        const auto& eye = r.classic.eye;
        sample.headRoll = k*eye.roll;
        view = FollowRotation(basis,eye,heading,elevation,k);
    }
    else
    {
        yaw.rotateY(k*p.eyeYaw);
        pitch.rotateX(k*p.eyePitch);
        view.mul_43(basis,yaw);
        view.mulB_43(pitch);
        if (handling.hip > 0.f)
            view = FollowRotation(view,r.classic.eye,heading,elevation,handling.hip);
    }
    if (loose > 0.f) ShakeView(view,viewer.camera.shake,loose);
    const auto& c = weapon->PipVisual().camera;
    const float cam = ReadImmersionFloat(g_immersion_cam_scale,1.f,0.f,2.5f);
    Fmatrix mount;
    mount.setHPB(c.yaw*cam,c.pitch*cam,c.roll*cam);
    view.mulB_43(mount);
    if (sample.classic)
    {
        const auto& gait = r.classic.gait;
        const float walk = handling.Total()*r.classic.walk;
        // g_fireParams uses the camera manager in full ADS. Snapshot the exact
        // origin as well as the direction before presenting the displaced eye.
        sample.firePos = actor->Cameras().Position();
        sample.fireDir = actor->Cameras().Direction();
        sample.walkX = handling.scope*r.classic.walk*gait.fieldX;
        sample.walkY = handling.scope*r.classic.walk*gait.fieldY;
        const auto& pupil = r.classic.eye.extra;
        sample.pupilExtra = {lens*pupil.x, lens*pupil.y, lens*pupil.closing};
        basis.transform_dir(sample.common,Fvector{walk*gait.sharedX,walk*gait.sharedY,walk*gait.sharedZ});
        LimitTravel(Device.vCameraPosition,sample.common);
        basis.transform_dir(sample.eyeOffset,Fvector{lens*p.eyeX,lens*p.eyeY,lens*r.classic.walk*(gait.eyeZ-gait.sharedZ)});
        sample.eyeOffset.add(sample.common);
        const auto& eye = r.classic.eye;
        sample.turnEye.mul(view.i,lens*eye.x).mad(view.j,lens*eye.y);
        const float standard = lens+handling.canted;
        sample.eyeOffset.mad(view.i,standard*eye.x+handling.iron*eye.ironX)
                        .mad(view.j,standard*eye.y+handling.iron*eye.ironY);
    }
    else
    {
        const bool recent = r.geometryFrame != u32(-1) && Device.dwFrame-r.geometryFrame <= 1u;
        const auto& geometry = recent ? r.geometry : StockGeometry{};
        sample.follow = EyeFromStock(p,geometry,PoseAmount(progress),sample.rollScale)*gain;
        basis.transform_dir(sample.eyeOffset,Fvector{k*p.eyeX+sample.follow.x,k*p.eyeY+sample.follow.y,sample.follow.z});
    }
    if (handling.hip > 0.f)
    {
        Fvector travel;
        travel.mul(view.i,handling.hip*r.classic.eye.hipX).mad(view.j,handling.hip*r.classic.eye.hipY);
        Fvector origin;
        origin.add(Device.vCameraPosition,sample.eyeOffset);
        LimitTravel(origin,travel);
        sample.eyeOffset.add(travel);
    }
    if (k > 0.f || handling.hip > 0.f || ((sample.classic || cam > 0.f) && progress > 0.f))
    {
        viewer.MatchTravel(weapon,sample.eyeOffset);
        Device.vCameraPosition.add(sample.eyeOffset);
        Device.vCameraDirection.set(view.k);
        Device.vCameraRight.set(view.i);
        Device.vCameraTop.set(view.j);
        Device.mView.build_camera_dir(Device.vCameraPosition,view.k,view.j);
    }
    r.control.set(aim.dotproduct(view.i),aim.dotproduct(view.j),aim.dotproduct(view.k));
}
} // namespace pipads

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
    pipads::runtime = pipads::Runtime{};
    pipads::viewer = pipads::ViewHistory{};
    m_initialized = false;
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
        const bool is_unarmed = pipads::UnarmedLook(actor);
        const float turn_boost = is_unarmed ? 1.45f : 1.0f;
        const auto* firearm = smart_cast<const CWeapon*>(actor->inventory().ActiveItem());
        const bool follow = is_unarmed ? g_unarmed_classic != 0 : firearm &&
            ((pipads::HipEnabled(firearm) && (!firearm->IsZoomed() || pipads::Enabled(firearm))) ||
                (firearm->IsZoomed() && pipads::IronEnabled(firearm)) ||
                (firearm->IsCanted() && g_immersion_wpn_scale > 0.f));
        float roll_from_strafe = -SoftClamp(Channel::CamRoll, m_local_vel_ema.x * deg2rad(0.36f), deg2rad(2.00f));
        if (g_camera_mode.active && follow)
            roll_from_strafe *= is_unarmed ? 0.f : 1.f-pipads::ViewMix(firearm).loose;
        const float roll_from_turn = follow ? 0.f : -SoftClamp(Channel::CamRoll, m_yaw_vel_ema * deg2rad(0.72f) * turn_boost, deg2rad(2.25f) * (is_unarmed ? 1.32f : 1.0f));
        const float tgt_cam_roll = (roll_from_strafe + roll_from_turn) * cam_scale;
        const float tgt_cam_lat = follow ? 0.f : SoftClamp(Channel::CamLat, m_yaw_vel_ema * 0.0052f * turn_boost, 0.013f * turn_boost) * cam_scale;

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

void CImmersionMotion::UpdateWeapon(CHudItem* item, CActor* actor, Fmatrix& trans)
{
    const int slot = SlotForItem(item);
    if (slot < 0)
        return;
    SWeaponSlot& S = m_wpn[slot];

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

    // Detect zoom factor and whether an active 3D True PiP scope is mounted.
    float zoom_f = actor->IsZoomAimingMode() ? 1.f : 0.f;
    bool is_pip_scope = false;
    const auto* wpn = smart_cast<const CWeapon*>(item);
    if (wpn)
    {
        // Follow the same interpolated zoom factor as the HUD for continuous transitions.
        zoom_f = wpn->HasPipVisual() ? wpn->PipVisual().size : wpn->GetZRotatingFactor();
        is_pip_scope = wpn->IsScopeAttached() && wpn->Is3dssEnabled();
    }
    const float z = SmoothStep01(0.0f, 0.85f, zoom_f);
    const float ads_sc = g_immersion_ads_wpn ? ReadImmersionFloat(g_immersion_ads_wpn_scale, 1.0f, 0.f, 2.0f) : 0.f;

    // Per-channel multipliers interpolate from hipfire to ADS.
    const float mult_roll = 1.f + ((is_pip_scope ? 0.34f : 0.44f) * ads_sc - 1.f) * z;
    const float mult_rot = 1.f + ((is_pip_scope ? 0.16f : 0.30f) * ads_sc - 1.f) * z;
    const float mult_xy = 1.f + ((is_pip_scope ? 0.15f : 0.34f) * ads_sc - 1.f) * z;
    const float mult_z = 1.f + ((is_pip_scope ? 0.22f : 0.38f) * ads_sc - 1.f) * z;

    // Step weapon springs strictly ONCE per render frame (S4: state is per HUD slot, so the
    // detector and the rifle no longer reset each other)
    pipads::Sample ads{};
    const bool present = slot == 0 && pipads::Read(item,ads);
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
        const float w_stiff = ReadImmersionFloat(g_immersion_wpn_stiffness, 1.0f, 0.4f, 2.5f);
        const float w_damp = ReadImmersionFloat(g_immersion_wpn_damping, 1.0f, 0.5f, 1.8f);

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

        const float max_yaw = deg2rad(5.6f) * amp;
        const float max_pitch = deg2rad(4.2f) * amp;
        const float max_roll = deg2rad(11.5f) * roll_amp;

        const float tgt_yaw =
            -SoftClamp(Channel::WpnYaw, m_yaw_vel_ema * 0.0360f * amp, max_yaw, recordWeapon)
            - SoftClamp(Channel::WpnYaw, m_local_vel_ema.x * deg2rad(0.36f) * amp, deg2rad(2.0f) * amp, recordWeapon) + st_yaw;

        const float tgt_pitch =
            -SoftClamp(Channel::WpnPitch, m_pitch_vel_ema * 0.0300f * amp, max_pitch, recordWeapon)
            - SoftClamp(Channel::WpnPitch, m_local_accel_ema.z * deg2rad(0.13f) * amp, deg2rad(1.7f) * amp, recordWeapon) + st_pitch;

        // Metro-style axial pendulum roll (works both in hipfire and around optical axis in ADS):
        // Turning RIGHT (+yaw_vel) or strafing RIGHT (+local_vel.x) -> bottom lags LEFT (-roll) and catches up later.
        const float tgt_roll =
            -SoftClamp(Channel::WpnRoll, m_yaw_vel_ema * 0.0880f * roll_amp, max_roll, recordWeapon)
            - SoftClamp(Channel::WpnRoll, m_local_vel_ema.x * deg2rad(0.85f) * roll_amp, deg2rad(4.8f) * roll_amp, recordWeapon) + st_roll;

        const float tgt_x =
            -SoftClamp(Channel::WpnX, m_yaw_vel_ema * 0.0115f * amp, 0.028f * amp, recordWeapon)
            - SoftClamp(Channel::WpnX, m_local_vel_ema.x * 0.0052f * amp, 0.026f * amp, recordWeapon) + st_x;

        const float tgt_y =
            SoftClamp(Channel::WpnY, m_pitch_vel_ema * 0.0085f * amp, 0.022f * amp, recordWeapon)
            - SoftClamp(Channel::WpnY, m_local_vel_ema.y * 0.0040f * amp, 0.022f * amp, recordWeapon) + st_y;

        const float tgt_z =
            -SoftClamp(Channel::WpnZ, m_local_accel_ema.z * 0.0022f * amp, 0.024f * amp, recordWeapon)
            - SoftClamp(Channel::WpnZ, m_local_vel_ema.z * 0.0020f * w_scale, 0.015f * w_scale, recordWeapon) + st_z;

        // Slightly tighter, better-damped settle in ADS so sight picture recovers crisply after movement stops
        const float ads_stiff_boost = 1.f + 0.14f * z;
        const float ads_damp_boost = 1.f + 0.12f * z;

        const float omega_rot = 16.5f * w_stiff * ads_stiff_boost * inv_sqrt_mass;
        const float omega_roll = 10.8f * w_stiff * ads_stiff_boost * inv_sqrt_mass;
        const float omega_pos = 15.0f * w_stiff * ads_stiff_boost * inv_sqrt_mass;
        const float zeta_rot = clampr(0.62f * w_damp * ads_damp_boost, 0.42f, 1.35f);
        const float zeta_roll = clampr(0.58f * w_damp * ads_damp_boost, 0.40f, 1.35f);
        const float zeta_pos = clampr(0.68f * w_damp * ads_damp_boost, 0.45f, 1.35f);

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

    // Smoothly interpolated safety clamps (strict PiP eyebox guard in full zoom even at high ADS scale)
    const float lim_yaw = deg2rad(8.0f + ((is_pip_scope ? 1.4f : 2.6f) - 8.0f) * z);
    const float lim_pitch = deg2rad(6.5f + ((is_pip_scope ? 1.3f : 2.4f) - 6.5f) * z);
    const float lim_roll = deg2rad(15.0f + ((is_pip_scope ? 5.2f : 6.8f) - 15.0f) * z);
    const float lim_x = 0.044f + ((is_pip_scope ? 0.0045f : 0.012f) - 0.044f) * z;
    const float lim_y_dn = 0.045f + ((is_pip_scope ? 0.0045f : 0.012f) - 0.045f) * z;
    const float lim_y_up = 0.032f + ((is_pip_scope ? 0.0040f : 0.010f) - 0.032f) * z;
    const float lim_z_dn = 0.038f + ((is_pip_scope ? 0.0075f : 0.014f) - 0.038f) * z;
    const float lim_z_up = 0.032f + ((is_pip_scope ? 0.0065f : 0.012f) - 0.032f) * z;

    const float legacy = pipads::ToolCarry(item) ? 0.f : present ?
        1.f-(ads.classic ? ads.handling.Total() : pipads::Ease(zoom_f)) : 1.f;
    const float out_yaw = legacy * clampr(S.yaw.x * mult_rot, -lim_yaw, lim_yaw);
    const float out_pitch = legacy * clampr(S.pitch.x * mult_rot, -lim_pitch, lim_pitch);
    const float out_roll = legacy * clampr(S.roll.x * mult_roll, -lim_roll, lim_roll);
    const float out_x = legacy * clampr(S.x.x * mult_xy, -lim_x, lim_x);
    const float out_y = legacy * clampr(S.y.x * mult_xy, -lim_y_dn, lim_y_up);
    const float out_z = legacy * clampr(S.z.x * mult_z, -lim_z_dn, lim_z_up);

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
    const Fvector ads_sep_piv = S.has_aim_pivot ? ConjPivot(Fvector{S.aim_pivot.x, S.aim_pivot.y, 0.24f}) : Fvector{0.08f * mirror_x, -0.02f, 0.24f};
    const Fvector ads_roll_piv = S.has_aim_pivot ? ConjPivot(Fvector{S.aim_pivot.x, S.aim_pivot.y, 0.32f}) : Fvector{0.08f * mirror_x, -0.02f, 0.32f};

    Fvector sep_pivot{}, roll_pivot{};
    sep_pivot.lerp(Fvector{0.06f * mirror_x, -0.08f, 0.24f}, ads_sep_piv, z);
    roll_pivot.lerp(Fvector{0.095f * mirror_x, -0.055f, 0.36f}, ads_roll_piv, z);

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
