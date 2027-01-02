#pragma once
#include "../Include/pip_ads_rig.h"
#include "../Include/pip_ads_follow.h"
#include "../Include/classic_handling.h"

class CActor;
class CHudItem;
class CWeapon;
extern int g_iron_ads_classic;
extern int g_hip_classic;
extern int g_unarmed_classic;
extern float g_unarmed_sens;
extern float g_head_shake;
extern float g_safe_height;
extern int g_safe_turn_cushion;
extern pipads::HipSettings g_hip_spring;
extern int g_safe_remember;
extern int g_safe_on_draw;
extern int g_canted_dot;
extern int g_pip_ads_mode;
extern int g_pip_ads_classic;
extern int g_pip_ads_blackout;
extern int g_pip_ads_log;
extern int g_pip_ads_ik;
extern int g_pip_ads_stock;
extern int g_pip_ads_body;
extern int g_pip_ads_optics;
extern float g_pip_ads_eye;
extern float g_pip_ads_inertia;
extern float g_pip_ads_weight;
extern float g_pip_ads_walk_image;
extern int r__scope_transmission;
extern float r__scope_distortion;
extern float r__scope_fisheye;
extern float r__scope_edge_warp;
extern float r__scope_edge_radius;
extern float r__scope_edge_falloff;
extern pipads::FocusSettings g_pip_focus;
extern float g_pip_tunnel_time;
extern float g_pip_ads_aim_smoothing;
extern float g_iron_center_speed;
extern float g_pip_ads_raise_scale;
extern float g_pip_ads_lower_scale;

namespace pipads
{
int Blackout(const CWeapon* weapon);
void LimitTravel(const Fvector& origin, Fvector& travel);
void SetWeaponBlackout(int level);
bool Enabled(const CWeapon* weapon);
bool Firearm(const CWeapon* weapon);
bool UnarmedLook(CActor* actor);
float LookWeight(CActor* actor);
const Carry* ToolCarry(const CHudItem* item);
const Carry& SafeCarry(const Carry& fallback);
float SafeHeight(const CWeapon* weapon);
void SetWeaponSafeHeight(const char* args);
bool IronEnabled(const CWeapon* weapon);
const Fmatrix* ShotView(const CHudItem* item);
void Mouse(int dx, int dy, float horizontal, float vertical);
void PresentEye(CActor* actor, bool betweenUpdates = false);
void FocusShot(const CWeapon* weapon);
void RecordSupport(const CHudItem* item, const StockGeometry& geometry);
float PoseAmount(float progress);
struct Sample
{
    Pose pose{};
    Handling handling{};
    float rollScale{1.f};
    float focusRadius{};
    PupilTravel pupilExtra{};
    Fvector eyeOffset{};
    Fvector turnEye{}; // angular excursion alone, without gait or carry blending
    Fvector firePos{}, fireDir{}; // actor camera before visual motion, same frame as the pose
    float walkX{}, walkY{};       // screen directions in units of glass radius
    pipdlssg::StockPoint follow{};
    Fvector4 aim{};
    float opticalPower{}; // actual PiP / main projection scale
    u32 session{};
    float quietMs{-1.f};
    bool trace{}, classic{};
    float headRoll{};
    float hipYawHold{}, hipPitchHold{};
    float turnYaw{}, turnPitch{}, turnRoll{};
    Fvector common{}; // shared head and arm translation in HUD space
};
bool Read(const CHudItem* item, Sample& out);
} // namespace pipads
