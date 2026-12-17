#include "stdafx.h"
#include "Actor.h"
#include "../xr_3da/camerabase.h"
#ifdef DEBUG
#include "PHDebug.h"
#endif
#include "hit.h"
#include "PHDestroyable.h"
#include "Car.h"

#include "Weapon.h"
#include "Inventory.h"

#include "SleepEffector.h"
#include "ActorEffector.h"
#include "level.h"
#include "../xrCDB/cl_intersect.h"
#include "../xr_3da/gamemtllib.h"
#include "elevatorstate.h"
#include "actorcameracollision.h"
#include "CharacterPhysicsSupport.h"
#include "EffectorShot.h"
#include "phcollidevalidator.h"
#include "PHShell.h"
#include "ImmersionMotion.h"
#include "ActorCondition.h"
#include "../Include/pip_dlssg_math.h"

ENGINE_API extern float psHUD_FOV; //--#SM+#--
ENGINE_API extern float psHUD_FOV_def; //--#SM+#--

// Aiming after the Bodycam mods' Classic rig (bodycam_camera_rig.cpp, bodycam_simulation.cpp of
// xray-monolith-bodycam / stalker-dlss-fg-bodycam-pip), own code. The weapon hangs on the aim; the view
// trails it (g_ads_follow 1: deadzone, 2: continuous follow) and the eye shifts with the trail and with
// walking; the hands roll the weapon with the mouse (g_ads_arms, player_hud.cpp) and a shot kicks it
// (g_ads_kick). Weighted by the weapon's aim factor: from the hip ImmersionMotion moves the weapon.
int g_ads_follow{1};
float g_ads_follow_shift{1.f};
int g_ads_arms{1};
int g_ads_kick{1};
// Applied this frame, for the PiP aim log (SkeletonX.cpp): weight, aim ahead of the view (deg) and eye shift (mm),
// right/up; the weapon's roll from the hands (deg) and the kick back (mm).
float g_ads_follow_w{};
float g_ads_follow_lag[2]{};
float g_ads_follow_eye[2]{};
float g_ads_log_roll{};
float g_ads_log_kick{};
// The HUD weapon's direction (Actor.cpp, each frame while g_ads_follow is on): the render's scope axis.
Fvector g_ads_aim_dir{0.f, 0.f, 1.f};
u32 g_ads_aim_frame{u32(-1)};
SAdsMotion g_ads_motion;

namespace
{
using namespace pipdlssg;

// The mods' aiming defaults (bodycam_camera_rig.h AdsCameraModeDefaults, CameraDecouplingSettings; bodycam_camera_rig.cpp).
constexpr float kDeadzoneYawDeg = 0.8f, kDeadzonePitchDeg = 0.55f;
constexpr float kSoftzoneYawDeg = 1.8f, kSoftzonePitchDeg = 1.2f;
constexpr float kMaxYawDeg = 3.f, kMaxPitchDeg = 2.f;
constexpr float kFollowRate = 14.f * 1.f; // follow_speed x follow_damping
constexpr float kLookPosM = 0.006f; // eye shift at the full trail
constexpr float kMovePosM = 0.020f, kMoveAdsScale = 0.35f, kMoveForwardShare = 0.65f, kPitchShiftShare = 0.55f;
constexpr float kPosRate = 14.f * 0.8f * 1.f; // follow_speed x position rate share x damping
// Input signals (bodycam_simulation.h InputSignalSettings, bodycam_simulation.cpp).
constexpr float kMouseFilter = 18.f, kMoveFilter = 8.f, kCrouchIntent = 0.45f, kSprintIntent = 1.35f;
// Arm IK controller (bodycam_simulation.h ArmIkSettings, bodycam_simulation.cpp UpdateArmIk).
constexpr float kArmStrength = 1.5f, kArmAdsScale = 0.2f, kMouseSensitivity = 1.5f;
constexpr float kYawThrowDegS = 420.f, kPitchThrowDegS = 320.f;
constexpr float kMouseRollDeg = 28.f, kMousePitchDeg = 18.f, kMaxRollDeg = 15.5f, kMaxPitchFollowDeg = 18.f;
constexpr float kWristSettle = .94f, kWristRefSettle = .387f, kWristRefHz = 20.f * .12f;
constexpr float kFollowSettle = .928f, kFollowRefSettle = .928f, kFollowRefHz = 1.f;
constexpr float kArmFadeIn = .16f, kArmFadeOut = .30f;
constexpr float kAdsTension = 1.5f, kSprintTension = .7f, kFatigueTension = .6f, kRefMassKg = 3.5f, kWeightInfluence = .5f;
// Fire impulse (bodycam_simulation.h FireImpulseSettings).
constexpr float kKickAds = 1.35f, kKickAdsScale = .18f, kKickRate = 9.f * .78f, kKickDecay = 8.f;
constexpr float kKickPosCap = .08f, kKickRotCap = 8.f;
constexpr float kKickDrop = .0015f, kKickBack = .0040f, kKickPitch = .32f, kKickRoll = .10f;

struct SAdsSim
{
    bool aim_valid{};
    float aim_h{}, aim_p{}; // the look the mouse speed is measured on
    float speed_h{}, speed_p{}; // rad/s
    Fvector move{}; // movement intent: x right, z forward
    PipDeadzone dz;
    PipFollowState follow;
    PipLookAxis look_x, look_y;
    Fvector pos{}; // eye shift spring, view axes (m)
    float arm_weight{};
    float wrist[3]{}, wrist_v[3]{}; // degrees
    float pitch{}, pitch_v{}; // arm follow, degrees
    Fvector kick_impulse_pos{}, kick_impulse_rot{}, kick_pos{}, kick_rot{};
} s_sim;

CWeapon* ads_weapon(CActor* actor)
{
    auto* w = smart_cast<CWeapon*>(actor->inventory().ActiveItem());
    return (w && w->GetHUDmode() && !w->UseScopeTexture()) ? w : nullptr;
}

float ads_follow_weight(CWeapon* w)
{
    return (g_ads_follow && w) ? clampr(w->GetZRotatingFactor(), 0.f, 1.f) : 0.f;
}

float smooth(float current, float target, float rate, float dt) { return current + (target - current) * PipBlendRate(rate, dt); }

void ads_signals(CActor* actor, float h, float p, float dt)
{
    SAdsSim& S = s_sim;
    if (!S.aim_valid || !(dt > 1e-6f))
    {
        S.aim_h = h, S.aim_p = p, S.speed_h = S.speed_p = 0.f, S.aim_valid = true;
    }
    else
    {
        const float ph = S.aim_h, pp = S.aim_p;
        if (g_ads_follow == 2)
            S.aim_h = h, S.aim_p = p;
        else
        {
            S.aim_h = PipWrapRad(ph + PipWrapRad(h - ph) * PipBlendRate(kMouseFilter, dt));
            S.aim_p = PipWrapRad(pp + PipWrapRad(p - pp) * PipBlendRate(kMouseFilter, dt));
        }
        S.speed_h = PipWrapRad(S.aim_h - ph) / dt;
        S.speed_p = PipWrapRad(S.aim_p - pp) / dt;
    }
    const u32 ms = actor->MovingState();
    Fvector move{(ms & mcRStrafe ? 1.f : 0.f) - (ms & mcLStrafe ? 1.f : 0.f), 0.f, (ms & mcFwd ? 1.f : 0.f) - (ms & mcBack ? 1.f : 0.f)};
    if (move.magnitude() > 1.f)
        move.normalize_safe();
    if (ms & mcCrouch)
        move.mul(kCrouchIntent);
    if (ms & mcSprint)
        move.mul(kSprintIntent);
    S.move.x = smooth(S.move.x, move.x, kMoveFilter, dt);
    S.move.z = smooth(S.move.z, move.z, kMoveFilter, dt);
}

void ads_arms(CActor* actor, CWeapon* wpn, float w, float dt)
{
    SAdsSim& S = s_sim;
    const float target = (g_ads_arms && wpn) ? 1.f : 0.f;
    S.arm_weight = smooth(S.arm_weight, target, 3.f / (target > S.arm_weight ? kArmFadeIn : kArmFadeOut), dt);
    const float mw = S.arm_weight * kArmStrength * (1.f + (kArmAdsScale - 1.f) * w);
    const float yaw_throw = wpn ? PipSoftLimit(S.speed_h / deg2rad(kYawThrowDegS) * kMouseSensitivity) : 0.f;
    const float pitch_throw = wpn ? PipSoftLimit(S.speed_p / deg2rad(kPitchThrowDegS) * kMouseSensitivity) : 0.f;
    const float roll_target = clampr(-yaw_throw * kMouseRollDeg * mw, -kMaxRollDeg, kMaxRollDeg);
    const float pitch_target = clampr(pitch_throw * kMousePitchDeg * mw, -kMaxPitchFollowDeg, kMaxPitchFollowDeg);

    float tension = 1.f + (kAdsTension - 1.f) * w;
    if (actor->MovingState() & mcSprint)
        tension *= kSprintTension;
    tension *= kFatigueTension + (1.f - kFatigueTension) * clampr(actor->conditions().GetPower(), 0.f, 1.f);
    if (wpn && wpn->Weight() > 1e-3f)
        tension *= clampr(std::pow(kRefMassKg / wpn->Weight(), .5f * kWeightInfluence), .6f, 1.4f);
    const float wrist_omega = 2.f * PI * kWristRefHz * (kWristRefSettle / kWristSettle) * tension;
    const float follow_omega = 2.f * PI * kFollowRefHz * (kFollowRefSettle / kFollowSettle) * tension;
    PipCriticalSpring(S.wrist[0], S.wrist_v[0], 0.f, wrist_omega, dt); // the mods' yaw share is 0
    PipCriticalSpring(S.wrist[1], S.wrist_v[1], 0.f, wrist_omega, dt);
    PipCriticalSpring(S.wrist[2], S.wrist_v[2], roll_target, wrist_omega, dt);
    PipCriticalSpring(S.pitch, S.pitch_v, pitch_target, follow_omega, dt);
}

void ads_kick(float dt, float w)
{
    SAdsSim& S = s_sim;
    const float keep = 1.f - PipBlendRate(kKickDecay, dt);
    S.kick_impulse_pos.mul(keep);
    S.kick_impulse_rot.mul(keep);
    const float scale = 1.f + (kKickAdsScale - 1.f) * w;
    const float a = PipBlendRate(kKickRate, dt);
    Fvector t;
    t.mul(S.kick_impulse_pos, scale);
    S.kick_pos.lerp(S.kick_pos, t, a);
    t.mul(S.kick_impulse_rot, scale);
    S.kick_rot.lerp(S.kick_rot, t, a);
}

// After ApplyDevice: the device view (and the HUD, which is drawn camera-relative) turns from the aim to the
// trailing view and the eye shifts; the camera manager keeps the aim, so shots and Cameras().Direction() are unchanged.
void ads_motion_apply(CActor* actor, CCameraBase* C, CCameraManager& cams, float dt)
{
    SAdsSim& S = s_sim;
    float h, p;
    C->vDirection.getHP(h, p);
    CWeapon* wpn = ads_weapon(actor);
    const float w = ads_follow_weight(wpn);
    ads_signals(actor, h, p, dt);

    // The view's trail: the deadzone always runs (its eye spring carries the walking shift), the follow on top.
    PipDeadzoneStep(S.dz, h, p, dt, deg2rad(kDeadzoneYawDeg), deg2rad(kDeadzonePitchDeg), deg2rad(kSoftzoneYawDeg), deg2rad(kSoftzonePitchDeg),
                    deg2rad(kMaxYawDeg), deg2rad(kMaxPitchDeg), kFollowRate);
    PipFollowStep(S.follow, h, p, dt);
    const bool follow = g_ads_follow == 2 && S.follow.valid;
    const float view_h = follow ? S.follow.viewH : S.dz.h, view_p = follow ? S.follow.viewP : S.dz.p;
    const float look_pos = follow ? 0.f : kLookPosM;
    const float yaw_norm = clampr(PipWrapRad(h - S.dz.h) / deg2rad(kMaxYawDeg), -1.f, 1.f);
    const float pitch_norm = clampr(PipWrapRad(p - S.dz.p) / deg2rad(kMaxPitchDeg), -1.f, 1.f);
    const Fvector pos_target{-yaw_norm * look_pos - S.move.x * kMovePosM * kMoveAdsScale, pitch_norm * look_pos * kPitchShiftShare,
                             -S.move.z * kMovePosM * kMoveForwardShare * kMoveAdsScale};
    S.pos.lerp(S.pos, pos_target, PipBlendRate(kPosRate, dt));
    const float pos_cap = look_pos + kMovePosM;
    S.pos.set(clampr(S.pos.x, -pos_cap, pos_cap), clampr(S.pos.y, -pos_cap, pos_cap), clampr(S.pos.z, -pos_cap, pos_cap));
    const float alpha = (dt > 0.f && dt <= 0.4f) ? PipBlendRate(kPosRate, dt) : 0.f;
    const float lx = PipLookAxisStep(S.look_x, rad2deg(PipWrapRad(h - S.follow.viewH)), kMaxYawDeg, alpha);
    const float ly = PipLookAxisStep(S.look_y, rad2deg(PipWrapRad(p - S.follow.viewP)), kMaxPitchDeg, alpha);

    ads_arms(actor, wpn, w, dt);
    ads_kick(dt, w);
    // The weapon motion the HUD applies this frame (player_hud.cpp), weighted by the aim factor.
    const float wa = g_ads_arms ? w : 0.f, wk = g_ads_kick ? w : 0.f;
    g_ads_motion.frame = Device.dwFrame;
    for (int i = 0; i < 3; ++i)
        g_ads_motion.wrist[i] = deg2rad(S.wrist[i]) * wa;
    g_ads_motion.arm_follow[0] = g_ads_motion.arm_follow[2] = 0.f;
    g_ads_motion.arm_follow[1] = deg2rad(S.pitch) * wa;
    g_ads_motion.kick_pos[0] = S.kick_pos.x * wk, g_ads_motion.kick_pos[1] = S.kick_pos.y * wk, g_ads_motion.kick_pos[2] = S.kick_pos.z * wk;
    g_ads_motion.kick_rot[0] = S.kick_rot.x * wk, g_ads_motion.kick_rot[1] = S.kick_rot.y * wk, g_ads_motion.kick_rot[2] = S.kick_rot.z * wk;
    g_ads_log_roll = S.wrist[2] * wa;
    g_ads_log_kick = -S.kick_pos.z * wk * 1000.f;

    g_ads_follow_w = w;
    g_ads_follow_lag[0] = g_ads_follow_lag[1] = g_ads_follow_eye[0] = g_ads_follow_eye[1] = 0.f;
    if (!(w > 0.f) || !S.dz.valid)
        return;

    const float vh = h + w * PipWrapRad(view_h - h);
    const float vp = p + w * PipWrapRad(view_p - p);
    const float amount = w * clampr(g_ads_follow_shift, 0.f, 3.f);
    const float sx = (S.pos.x + (follow ? -lx * kLookPosM : 0.f)) * amount;
    const float sy = (S.pos.y + (follow ? ly * kLookPosM * kPitchShiftShare : 0.f)) * amount;
    const float sz = S.pos.z * amount;

    Fvector rd, ru, rr, vd, vu, vr;
    rd.setHP(h, p);
    Fvector::generate_orthonormal_basis_normalized(rd, ru, rr);
    vd.setHP(vh, vp);
    Fvector::generate_orthonormal_basis_normalized(vd, vu, vr);
    Fmatrix raw, vis, raw_inv, delta, eff, view;
    raw.set(rr, ru, rd, Fvector{});
    vis.set(vr, vu, vd, Fvector{});
    raw_inv.invert(raw);
    delta.mul(raw_inv, vis);
    eff.set(cams.Right(), cams.Up(), cams.Direction(), cams.Position());
    view.mul(eff, delta);

    Fvector pos = cams.Position();
    pos.mad(view.i, sx).mad(view.j, sy).mad(view.k, sz);
    Device.mView.build_camera_dir(pos, view.k, view.j);
    Device.vCameraPosition.set(pos);
    Device.vCameraDirection.set(view.k);
    Device.vCameraTop.set(view.j);
    Device.vCameraRight.set(view.i);

    g_ads_follow_lag[0] = rad2deg(PipWrapRad(vh - h)); // the aim ahead of the view: right (heading falls to the right), up
    g_ads_follow_lag[1] = rad2deg(PipWrapRad(p - vp));
    g_ads_follow_eye[0] = sx * 1000.f;
    g_ads_follow_eye[1] = sy * 1000.f;
}
} // namespace

// A shot of the actor's weapon (bodycam_simulation.cpp NotifyFireImpulseOfShot): the weapon drops, comes back,
// pitches up and rolls away from the mouse's way; the caps hold over a burst.
void AdsMotion_OnShot(bool aimed)
{
    SAdsSim& S = s_sim;
    const float pw = aimed ? kKickAds : 5.f;
    const float side = S.speed_h >= 0.f ? -1.f : 1.f;
    S.kick_impulse_pos.add(Fvector{0.f, -kKickDrop * pw, -kKickBack * pw});
    S.kick_impulse_rot.add(Fvector{0.f, kKickPitch * pw, kKickRoll * side * pw});
    S.kick_impulse_pos.set(clampr(S.kick_impulse_pos.x, -kKickPosCap, kKickPosCap), clampr(S.kick_impulse_pos.y, -kKickPosCap, kKickPosCap),
                           clampr(S.kick_impulse_pos.z, -kKickPosCap, kKickPosCap));
    S.kick_impulse_rot.set(clampr(S.kick_impulse_rot.x, -kKickRotCap, kKickRotCap), clampr(S.kick_impulse_rot.y, -kKickRotCap, kKickRotCap),
                           clampr(S.kick_impulse_rot.z, -kKickRotCap, kKickRotCap));
}

void CActor::cam_Set(EActorCameras style)
{
    CCameraBase* old_cam = cam_Active();
    cam_active = style;
    old_cam->OnDeactivate();
    cam_Active()->OnActivate(old_cam);
}
float CActor::f_Ladder_cam_limit = 1.f;
void CActor::cam_SetLadder()
{
    CCameraBase* C = cameras[eacFirstEye];
    g_LadderOrient();
    float yaw = (-XFORM().k.getH());
    float& cam_yaw = C->yaw;
    float delta_yaw = angle_difference_signed(yaw, cam_yaw);

    if (-f_Ladder_cam_limit < delta_yaw && f_Ladder_cam_limit > delta_yaw)
    {
        yaw = cam_yaw + delta_yaw;
        float lo = (yaw - f_Ladder_cam_limit);
        float hi = (yaw + f_Ladder_cam_limit);
        C->lim_yaw[0] = lo;
        C->lim_yaw[1] = hi;
        C->bClampYaw = true;
    }
}
void CActor::camUpdateLadder(float dt)
{
    if (!character_physics_support()->movement()->ElevatorState())
        return;
    if (cameras[eacFirstEye]->bClampYaw)
        return;
    float yaw = (-XFORM().k.getH());

    float& cam_yaw = cameras[eacFirstEye]->yaw;
    float delta = angle_difference_signed(yaw, cam_yaw);

    if (-0.05f < delta && 0.05f > delta)
    {
        yaw = cam_yaw + delta;
        float lo = (yaw - f_Ladder_cam_limit);
        float hi = (yaw + f_Ladder_cam_limit);
        cameras[eacFirstEye]->lim_yaw[0] = lo;
        cameras[eacFirstEye]->lim_yaw[1] = hi;
        cameras[eacFirstEye]->bClampYaw = true;
    }
    else
    {
        cam_yaw += delta * _min(dt * 10.f, 1.f);
    }

    CElevatorState* es = character_physics_support()->movement()->ElevatorState();
    if (es && es->State() == CElevatorState::clbClimbingDown)
    {
        float& cam_pitch = cameras[eacFirstEye]->pitch;
        const float ldown_pitch = cameras[eacFirstEye]->lim_pitch.y;
        float delta = angle_difference_signed(ldown_pitch, cam_pitch);
        if (delta > 0.f)
            cam_pitch += delta * _min(dt * 10.f, 1.f);
    }
}

void CActor::cam_UnsetLadder()
{
    CCameraBase* C = cameras[eacFirstEye];
    C->lim_yaw[0] = 0;
    C->lim_yaw[1] = 0;
    C->bClampYaw = false;
}

float cammera_into_collision_shift = 0.05f;
float CActor::CameraHeight()
{
    Fvector R;
    character_physics_support()->movement()->Box().getsize(R);
    return m_fCamHeightFactor * (R.y - cammera_into_collision_shift);
}

IC float viewport_near(float& w, float& h)
{
    w = 2.f * VIEWPORT_NEAR * tan(deg2rad(Device.fFOV) / 2.f);
    h = w * Device.fASPECT;
    float c = _sqrt(w * w + h * h);
    return _max(_max(VIEWPORT_NEAR, _max(w, h)), c);
}

ICF void calc_point(Fvector& pt, float radius, float depth, float alpha)
{
    pt.x = radius * _sin(alpha);
    pt.y = radius + radius * _cos(alpha);
    pt.z = depth;
}
ICF void calc_gl_point(Fvector& pt, const Fmatrix& xform, float radius, float angle)
{
    calc_point(pt, radius, VIEWPORT_NEAR / 2, angle);
    xform.transform_tiny(pt);
}

ICF BOOL test_point(xrXRC& xrc, const Fmatrix& xform, const Fmatrix33& mat, const Fvector& ext, float radius, float angle)
{
    Fvector pt;
    calc_point(pt, radius, VIEWPORT_NEAR / 2, angle);
    xform.transform_tiny(pt);

    CDB::RESULT* it = xrc.r_begin();
    CDB::RESULT* end = xrc.r_end();
    for (; it != end; it++)
    {
        CDB::RESULT& O = *it;
        if (GMLib.GetMaterialByIdx(O.material)->Flags.is(SGameMtl::flPassable))
            continue;
        if (CDB::TestBBoxTri(mat, pt, ext, O.verts, FALSE))
            return TRUE;
    }
    return FALSE;
}

ICF BOOL test_point(const Fvector& pt, xrXRC& xrc, const Fmatrix33& mat, const Fvector& ext)
{
    CDB::RESULT* it = xrc.r_begin();
    CDB::RESULT* end = xrc.r_end();
    for (; it != end; it++)
    {
        CDB::RESULT& O = *it;
        if (GMLib.GetMaterialByIdx(O.material)->Flags.is(SGameMtl::flPassable))
            continue;
        if (CDB::TestBBoxTri(mat, pt, ext, O.verts, FALSE))
            return TRUE;
    }
    return FALSE;
}

IC bool test_point(const Fvector& pt, const Fmatrix33& mat, const Fvector& ext, CActor* actor)
{
    Fmatrix fmat = Fidentity;
    fmat.i.set(mat.i);
    fmat.j.set(mat.j);
    fmat.k.set(mat.k);
    fmat.c.set(pt);
    // IPhysicsShellHolder * ve = smart_cast<IPhysicsShellHolder*> ( Level().CurrentEntity() ) ;
    VERIFY(actor);
    return test_camera_box(ext, fmat, actor);
}

IC void get_box_mat(Fmatrix33& mat, float alpha, const SRotation& r_torso)
{
    float dZ = ((PI_DIV_2 - ((PI + alpha) / 2)));
    Fmatrix xformR;
    xformR.setXYZ(-r_torso.pitch, r_torso.yaw, -dZ);
    mat.i = xformR.i;
    mat.j = xformR.j;
    mat.k = xformR.k;
}
IC void get_q_box(Fbox& xf, float c, float alpha, float radius)
{
    Fvector src_pt, tgt_pt;
    calc_point(tgt_pt, radius, 0, alpha);
    src_pt.set(0, tgt_pt.y, 0);
    xf.invalidate();
    xf.modify(src_pt);
    xf.modify(tgt_pt);
    xf.grow(c);
}

IC void get_cam_oob(Fvector& bc, Fvector& bd, Fmatrix33& mat, const Fmatrix& xform, const SRotation& r_torso, float alpha, float radius, float c)
{
    get_box_mat(mat, alpha, r_torso);
    Fbox xf;
    get_q_box(xf, c, alpha, radius);
    xf.xform(Fbox().set(xf), xform);
    // query
    xf.get_CD(bc, bd);
}
IC void get_cam_oob(Fvector& bd, Fmatrix& mat, const Fmatrix& xform, const SRotation& r_torso, float alpha, float radius, float c)
{
    Fmatrix33 mat3;
    Fvector bc;
    get_cam_oob(bc, bd, mat3, xform, r_torso, alpha, radius, c);
    mat.set(Fidentity);
    mat.i.set(mat3.i);
    mat.j.set(mat3.j);
    mat.k.set(mat3.k);
    mat.c.set(bc);
}
void CActor::cam_Lookout(const Fmatrix& xform, float camera_height)
{
    if (!fis_zero(r_torso_tgt_roll))
    {
        float w, h;
        float c = viewport_near(w, h);
        w /= 2.f;
        h /= 2.f;
        float alpha = r_torso_tgt_roll / 2.f;
        float radius = camera_height * 0.5f;
        // init valid angle
        float valid_angle = alpha;
        Fvector bc, bd;
        Fmatrix33 mat;
        get_cam_oob(bc, bd, mat, xform, r_torso, alpha, radius, c);

        Fvector ext = {w, h, VIEWPORT_NEAR / 2};
        Fvector pt;
        calc_gl_point(pt, xform, radius, alpha);
        if (test_point(pt, mat, ext, this))
        {
            float da = PI / 1000.f;
            if (!fis_zero(r_torso.roll))
                da *= r_torso.roll / _abs(r_torso.roll);
            valid_angle = 0.f;
            float min = 0.f, max = _abs(alpha);
            float min_diff = _abs(da);
            while (max - min > min_diff)
            {
                float angle = min + (max - min) / 2;
                if (da < 0)
                    angle = -angle;
                calc_gl_point(pt, xform, radius, angle);
                if (test_point(pt, mat, ext, this))
                {
                    max = _abs(angle);
                }
                else
                {
                    min = _abs(angle);
                    valid_angle = angle;
                }
            }
        }
        r_torso.roll = valid_angle * 2.f;
        r_torso_tgt_roll = r_torso.roll;
    }
    else
    {
        r_torso_tgt_roll = 0.f;
        r_torso.roll = 0.f;
    }
}

// Alex ADD: smooth crouch fix
float cam_HeightInterpolationSpeed = 8.f;

#include "physics.h"
#include "PHActivationShape.h"
#include "debug_renderer.h"

void CActor::cam_Update(float dt, float fFOV)
{
    /* перенесено ниже
        if(m_holder)
            return;
    */

    // HUD FOV Update --#SM+#--
    if (this == Level().CurrentControlEntity())
    {
        extern float g_3dss_pip_z_shift;
        g_3dss_pip_z_shift = 0.f;

        auto pItem = smart_cast<CHudItem*>(inventory().ActiveItem());
        auto pDet = smart_cast<CHudItem*>(inventory().ItemFromSlot(DETECTOR_SLOT));
        if (eacFirstEye == cam_active)
        {
            if (pItem)
                psHUD_FOV = pItem->GetHudFov();
            else if (pDet)
                psHUD_FOV = pDet->GetHudFov();
            else
                psHUD_FOV = psHUD_FOV_def;
        }
        else
            psHUD_FOV = psHUD_FOV_def;
    }
    //--#SM+#--

	bool on_ladder = false;
    if (mstate_real & mcClimb && cam_active != eacFreeLook)
    {
        on_ladder = true;
        camUpdateLadder(dt);
    }
    current_ik_cam_shift = 0;

    // Alex ADD: smooth crouch fix
    if (CurrentHeight != CameraHeight())
    {
        float smoothK = cam_HeightInterpolationSpeed * dt;
        if (smoothK > 1.0f)
            smoothK = 1.0f;

        CurrentHeight = (CurrentHeight * (1.0f - smoothK)) + (CameraHeight() * smoothK);
    }

    Fvector point = {0, CurrentHeight + current_ik_cam_shift, 0}, dangle = {0, 0, 0};

    Fmatrix xform, xformR;
    xform.setXYZ(0, r_torso.yaw, 0);
    xform.translate_over(XFORM().c);

    // lookout
    if (this == Level().CurrentControlEntity())
    {
        if (psActorFlags.test(AF_CAM_COLLISION_COP))
        {
            cam_Lookout(xform, point.y);
        }
        else
        {
            if (!fis_zero(r_torso_tgt_roll))
            {
                Fvector src_pt, tgt_pt;
                float radius = point.y * 0.5f;
                float alpha = r_torso_tgt_roll / 2.f;
                float dZ = ((PI_DIV_2 - ((PI + alpha) / 2)));
                calc_point(tgt_pt, radius, 0, alpha);
                src_pt.set(0, tgt_pt.y, 0);
                // init valid angle
                float valid_angle = alpha;
                // xform with roll
                xformR.setXYZ(-r_torso.pitch, r_torso.yaw, -dZ);
                Fmatrix33 mat;
                mat.i = xformR.i;
                mat.j = xformR.j;
                mat.k = xformR.k;
                // get viewport params
                float w, h;
                float c = viewport_near(w, h);
                w /= 2.f;
                h /= 2.f;
                // find tris
                Fbox box;
                box.invalidate();
                box.modify(src_pt);
                box.modify(tgt_pt);
                box.grow(c);

                // query
                Fvector bc, bd;
                Fbox xf;
                xf.xform(box, xform);
                xf.get_CD(bc, bd);

                xrXRC xrc;
                xrc.box_query(0, Level().ObjectSpace.GetStaticModel(), bc, bd);
                u32 tri_count = xrc.r_count();
                if (tri_count)
                {
                    float da = 0.f;
                    BOOL bIntersect = FALSE;
                    Fvector ext = {w, h, VIEWPORT_NEAR / 2};
                    if (test_point(xrc, xform, mat, ext, radius, alpha))
                    {
                        da = PI / 1000.f;
                        if (!fis_zero(r_torso.roll))
                            da *= r_torso.roll / _abs(r_torso.roll);
                        float angle = 0.f;
                        for (; _abs(angle) < _abs(alpha); angle += da)
                            if (test_point(xrc, xform, mat, ext, radius, angle))
                            {
                                bIntersect = TRUE;
                                break;
                            }
                        valid_angle = bIntersect ? angle : alpha;
                    }
                }
                r_torso.roll = valid_angle * 2.f;
                r_torso_tgt_roll = r_torso.roll;
            }
            else
            {
                r_torso_tgt_roll = 0.f;
                r_torso.roll = 0.f;
            }
        }
    }

    if (!fis_zero(r_torso.roll))
    {
        float radius = point.y * 0.5f;
        float valid_angle = r_torso.roll / 2.f;
        calc_point(point, radius, 0, valid_angle);
        dangle.z = (PI_DIV_2 - ((PI + valid_angle) / 2));
    }

    float flCurrentPlayerY = xform.c.y;

    // Smooth out stair step ups
    if ((character_physics_support()->movement()->Environment() == peOnGround) && (flCurrentPlayerY - fPrevCamPos > 0))
    {
        fPrevCamPos += dt * 1.5f;
        if (fPrevCamPos > flCurrentPlayerY)
            fPrevCamPos = flCurrentPlayerY;
        if (flCurrentPlayerY - fPrevCamPos > 0.2f)
            fPrevCamPos = flCurrentPlayerY - 0.2f;
        point.y += fPrevCamPos - flCurrentPlayerY;
    }
    else if (!m_holder)
    {
        fPrevCamPos = flCurrentPlayerY;
    }
    
    float _viewport_near = VIEWPORT_NEAR;

    // calc point
    xform.transform_tiny(point);

    CCameraBase* C = cam_Active();
    if (this == Level().CurrentControlEntity() && cam_active == eacFirstEye && !m_holder)
        CImmersionMotion::Get().UpdateAndApplyCamera(this, C, dt, point, dangle);
    C->Update(point, dangle);
    C->f_fov = fFOV;

    if (m_holder)
        return;

    if (eacFirstEye != cam_active)
    {
        cameras[eacFirstEye]->Update(point, dangle);
        cameras[eacFirstEye]->f_fov = fFOV;
    }

    if (Level().CurrentEntity() == this && cam_active == eacFirstEye && psActorFlags.test(AF_CAM_COLLISION))
    {
        if (psActorFlags.test(AF_CAM_COLLISION_COP))
        {
            collide_camera(*cameras[eacFirstEye], _viewport_near, this, on_ladder);
        }
        else
        {
            xrXRC xrc;
            xrc.box_query(0, Level().ObjectSpace.GetStaticModel(), point, Fvector().set(VIEWPORT_NEAR, VIEWPORT_NEAR, VIEWPORT_NEAR));
            u32 tri_count = xrc.r_count();
            if (tri_count)
            {
                // Msg("~~[%s.1] set VIEWPORT_NEAR to 0.01!", __FUNCTION__);
                _viewport_near = 0.01f;
            }
            else
            {
                xr_vector<ISpatial*> ISpatialResult;
                g_SpatialSpacePhysic->q_box(ISpatialResult, 0, STYPE_PHYSIC, point, Fvector().set(VIEWPORT_NEAR, VIEWPORT_NEAR, VIEWPORT_NEAR));
                for (u32 o_it = 0; o_it < ISpatialResult.size(); o_it++)
                {
                    CPHShell* pCPHS = smart_cast<CPHShell*>(ISpatialResult[o_it]);
                    if (pCPHS)
                    {
                        // Msg("~~[%s.2] set VIEWPORT_NEAR to 0.01!", __FUNCTION__);
                        _viewport_near = 0.01f;
                        break;
                    }
                }
            }
        }
    }

    float curr_inert = psCamInert;
    if (mstate_real & mcSprint)
        psCamInert = psSprintCamInert;

    // if (psActorFlags.test(AF_PSP)) // всегда true
    {
        Cameras().UpdateFromCamera(C);
    }
    // else
    //{
    //     Cameras().UpdateFromCamera(cameras[eacFirstEye]);
    // }

    fCurAVelocity = vPrevCamDir.sub(cameras[eacFirstEye]->vDirection).magnitude() / Device.fTimeDelta;
    vPrevCamDir = cameras[eacFirstEye]->vDirection;

    if (Level().CurrentEntity() == this)
    {
        Level().Cameras().UpdateFromCamera(C); // Level().Cameras() работает в режиме m_bAutoApply

        bool demo = !!Level().Cameras().GetCamEffector(cefDemo); // в режиме демо рекорда камер ГГ должна устанавливать только эффекты

        /* if (eacFirstEye == cam_active && !Level().Cameras().GetCamEffector(cefDemo)) */
        if (!demo || psActorFlags.test(AF_EFFECTS_ON_DEMORECORD))
        {
            Cameras().SetVPNear(_viewport_near);
            Cameras().ApplyDevice(demo);
            if (!demo && cam_active == eacFirstEye)
                ads_motion_apply(this, C, Cameras(), dt);
            else
                g_ads_follow_w = 0.f;
        }
    }

    psCamInert = curr_inert;
}

// shot effector stuff
void CActor::update_camera(CCameraShotEffector* effector)
{
    if (!effector)
        return;
    //	if (Level().CurrentViewEntity() != this) return;

    CCameraBase* pACam = cam_FirstEye();
    if (!pACam)
        return;

    if (pACam->bClampPitch)
    {
        while (pACam->pitch < pACam->lim_pitch[0])
            pACam->pitch += PI_MUL_2;
        while (pACam->pitch > pACam->lim_pitch[1])
            pACam->pitch -= PI_MUL_2;
    };

    effector->ApplyLastAngles(&(pACam->pitch), &(pACam->yaw));

    if (pACam->bClampYaw)
        clamp(pACam->yaw, pACam->lim_yaw[0], pACam->lim_yaw[1]);
    if (pACam->bClampPitch)
        clamp(pACam->pitch, pACam->lim_pitch[0], pACam->lim_pitch[1]);
}

#ifdef DEBUG
void dbg_draw_frustum(float FOV, float _FAR, float A, Fvector& P, Fvector& D, Fvector& U);
extern Flags32 dbg_net_Draw_Flags;

void CActor::OnRender()
{
    if (!bDebug)
        return;

    if ((dbg_net_Draw_Flags.is_any((1 << 5))))
        character_physics_support()->movement()->dbg_Draw();

    inherited::OnRender();
}
#endif

void CActor::LoadSleepEffector(LPCSTR section)
{
    if (!m_pSleepEffector)
        m_pSleepEffector = xr_new<SSleepEffector>();

    m_pSleepEffector->ppi.duality.h = pSettings->r_float(section, "duality_h");
    m_pSleepEffector->ppi.duality.v = pSettings->r_float(section, "duality_v");
    m_pSleepEffector->ppi.gray = pSettings->r_float(section, "gray");
    m_pSleepEffector->ppi.blur = pSettings->r_float(section, "blur");
    m_pSleepEffector->ppi.noise.intensity = pSettings->r_float(section, "noise_intensity");
    m_pSleepEffector->ppi.noise.grain = pSettings->r_float(section, "noise_grain");
    m_pSleepEffector->ppi.noise.fps = pSettings->r_float(section, "noise_fps");
    VERIFY(!fis_zero(m_pSleepEffector->ppi.noise.fps));

    sscanf(pSettings->r_string(section, "color_base"), "%f,%f,%f", &m_pSleepEffector->ppi.color_base.r, &m_pSleepEffector->ppi.color_base.g, &m_pSleepEffector->ppi.color_base.b);
    sscanf(pSettings->r_string(section, "color_gray"), "%f,%f,%f", &m_pSleepEffector->ppi.color_gray.r, &m_pSleepEffector->ppi.color_gray.g, &m_pSleepEffector->ppi.color_gray.b);
    sscanf(pSettings->r_string(section, "color_add"), "%f,%f,%f", &m_pSleepEffector->ppi.color_add.r, &m_pSleepEffector->ppi.color_add.g, &m_pSleepEffector->ppi.color_add.b);

    m_pSleepEffector->time = pSettings->r_float(section, "time");
    m_pSleepEffector->time_attack = pSettings->r_float(section, "time_attack");
    m_pSleepEffector->time_release = pSettings->r_float(section, "time_release");
}
