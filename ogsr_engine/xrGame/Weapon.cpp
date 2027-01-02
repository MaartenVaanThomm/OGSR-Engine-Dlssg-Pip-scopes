// Weapon.cpp: implementation of the CWeapon class.
//
//////////////////////////////////////////////////////////////////////
#include "stdafx.h"

#include "Weapon.h"
#include "PipAds.h"
#include "WeaponShotgun.h"
#include "WeaponRPG7.h"
#include "../Include/pip_ads_profile.h"
#include "../Include/pip_dlssg_math.h"
#include "ParticlesObject.h"
#include "entity_alive.h"
#include "player_hud.h"
#include "inventory_item_impl.h"

#include "inventory.h"
#include "xrserver_objects_alife_items.h"

#include "actor.h"
#include "CharacterPhysicsSupport.h" // GetVelocityActual (PiP HUD motion gate)
#include "actoreffector.h"
#include "level.h"

#include "xr_level_controller.h"
#include "game_cl_base.h"
#include "../Include/xrRender/Kinematics.h"
#include "ai_object_location.h"
#include "clsid_game.h"
#include "object_broker.h"
#include "../xr_3da/LightAnimLibrary.h"
#include "game_object_space.h"
#include "script_game_object.h"

#include "GamePersistent.h"
#include "../xr_3da/x_ray.h"

float PipScope_ZOffset(const CWeapon* w); // [PiP okular v3] config broni (na koncu pliku)

#define ROTATION_TIME 0.25f

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CWeapon::CWeapon(LPCSTR name)
{
    SetState(eHidden);
    SetNextState(eHidden);
    m_sub_state = eSubstateReloadBegin;
    m_idle_state = eIdle;
    m_bTriStateReload = false;
    SetDefaults();

    m_Offset.identity();
    m_StrapOffset.identity();

    iAmmoCurrent = -1;
    m_dwAmmoCurrentCalcFrame = 0;

    iAmmoElapsed = -1;
    iMagazineSize = -1;
    m_ammoType = 0;

    eHandDependence = hdNone;

    m_fZoomFactor = Core.Features.test(xrCore::Feature::ogse_wpn_zoom_system) ? 1.f : g_fov;

    m_fZoomRotationFactor = 0.f;

    m_pAmmo = nullptr;

    m_pFlameParticles2 = nullptr;
    m_sFlameParticles2 = nullptr;

    m_fCurrentCartirdgeDisp = 1.f;

    m_strap_bone0 = nullptr;
    m_strap_bone1 = nullptr;
    m_StrapOffset.identity();
    m_strapped_mode = false;
    m_can_be_strapped = false;
    m_ef_main_weapon_type = u32(-1);
    m_ef_weapon_type = u32(-1);
    m_UIScope = nullptr;
    m_set_next_ammoType_on_reload = u32(-1);
}

CWeapon::~CWeapon()
{
    xr_delete(m_UIScope);

    laser_light_render.destroy();
    flashlight_render.destroy();
    flashlight_omni.destroy();
}

void CWeapon::Hit(SHit* pHDS) { inherited::Hit(pHDS); }

void CWeapon::UpdateXForm()
{
    if (Device.dwFrame != dwXF_Frame)
    {
        dwXF_Frame = Device.dwFrame;

        // Get access to entity and its visual
        CEntityAlive* E = smart_cast<CEntityAlive*>(H_Parent());

        if (!E)
            return;

        const CInventoryOwner* parent = smart_cast<const CInventoryOwner*>(E);
        if (!parent || parent && parent->use_simplified_visual())
            return;

        if (parent->attached(this))
            return;

        IKinematics* V = smart_cast<IKinematics*>(E->Visual());
        VERIFY(V);

        // Get matrices
        int boneL{BI_NONE}, boneR{BI_NONE}, boneR2{BI_NONE};

        E->g_WeaponBones(boneL, boneR, boneR2);

        if ((HandDependence() == hd1Hand) || (GetState() == eReload) || (!E->g_Alive()))
            boneL = boneR2;

        // KRodin: видимо такое случается иногда у некоторых визуалов нпс. Например если создать нпс с визуалом монстра наверно.
        if (boneL == BI_NONE || boneR == BI_NONE)
            return;

        if (auto pActor = smart_cast<CActor*>(H_Parent()); pActor && pActor->cam_Active() != pActor->cam_FirstEye())
        {
            // https://www.gameru.net/forum/index.php?s=&showtopic=23443&view=findpost&p=1677678
            V->CalculateBones_Invalidate();
            V->CalculateBones(true);
        }
        else
        {
            V->CalculateBones();
        }

        const Fmatrix& mL = V->LL_GetTransform(u16(boneL));
        const Fmatrix& mR = V->LL_GetTransform(u16(boneR));
        // Calculate
        Fmatrix mRes;
        Fvector R, D, N;
        D.sub(mL.c, mR.c);

        if (fis_zero(D.magnitude()))
        {
            mRes.set(E->XFORM());
            mRes.c.set(mR.c);
        }
        else
        {
            D.normalize();
            R.crossproduct(mR.j, D);

            N.crossproduct(D, R);
            N.normalize();

            mRes.set(R, N, D, mR.c);
            mRes.mulA_43(E->XFORM());
        }

        UpdatePosition(mRes);
    }
}

void CWeapon::UpdateFireDependencies_internal()
{
    if (skip_updated_frame == Device.dwFrame || Device.dwFrame != dwFP_Frame)
    {
        dwFP_Frame = Device.dwFrame;

        UpdateXForm();

        if (GetHUDmode())
        {
            HudItemData()->setup_firedeps(m_current_firedeps);
            VERIFY(_valid(m_current_firedeps.m_FireParticlesXForm));
        }
        else
        {
            // 3rd person or no parent
            Fmatrix& parent = XFORM();
            Fvector& fp = vLoadedFirePoint;
            Fvector& fp2 = vLoadedFirePoint2;
            Fvector& sp = vLoadedShellPoint;

            parent.transform_tiny(m_current_firedeps.vLastFP, fp);
            parent.transform_tiny(m_current_firedeps.vLastFP2, fp2);
            parent.transform_tiny(m_current_firedeps.vLastSP, sp);
            parent.transform_tiny(m_current_firedeps.vLastShootPoint, fp);

            m_current_firedeps.vLastFD.set(0.f, 0.f, 1.f);
            parent.transform_dir(m_current_firedeps.vLastFD);

            // B1: no HUD sway in third person, so the clean pair equals the visible one
            m_current_firedeps.vShotPoint = m_current_firedeps.vLastShootPoint;
            m_current_firedeps.vShotFD = m_current_firedeps.vLastFD;
            m_current_firedeps.bShotClean = false;

            m_current_firedeps.m_FireParticlesXForm.set(parent);
            VERIFY(_valid(m_current_firedeps.m_FireParticlesXForm));
        }
    }
}

void CWeapon::ForceUpdateFireParticles()
{
    if (!GetHUDmode())
    { // update particlesXFORM real bullet direction

        if (!H_Parent())
            return;

        Fvector p, d;
        smart_cast<CEntity*>(H_Parent())->g_fireParams(this, p, d);

        Fmatrix _pxf;
        _pxf.k = d;
        _pxf.i.crossproduct(Fvector().set(0.0f, 1.0f, 0.0f), _pxf.k);
        _pxf.j.crossproduct(_pxf.k, _pxf.i);
        _pxf.c = XFORM().c;

        m_current_firedeps.m_FireParticlesXForm.set(_pxf);
    }
}

constexpr const char* wpn_scope_def_bone = "wpn_scope";
constexpr const char* wpn_silencer_def_bone = "wpn_silencer";
constexpr const char* wpn_launcher_def_bone_shoc = "wpn_launcher";
constexpr const char* wpn_launcher_def_bone_cop = "wpn_grenade_launcher";

void CWeapon::Load(LPCSTR section)
{
    inherited::Load(section);
    CShootingObject::Load(section);

    if (pSettings->line_exist(section, "flame_particles_2"))
        m_sFlameParticles2 = pSettings->r_string(section, "flame_particles_2");

    if (!m_bForcedParticlesHudMode)
        m_bParticlesHudMode = !!pSettings->line_exist(hud_sect, "item_visual");

#ifdef DEBUG
    {
        Fvector pos, ypr;
        pos = pSettings->r_fvector3(section, "position");
        ypr = pSettings->r_fvector3(section, "orientation");
        ypr.mul(PI / 180.f);

        m_Offset.setHPB(ypr.x, ypr.y, ypr.z);
        m_Offset.translate_over(pos);
    }

    m_StrapOffset = m_Offset;
    if (pSettings->line_exist(section, "strap_position") && pSettings->line_exist(section, "strap_orientation"))
    {
        Fvector pos, ypr;
        pos = pSettings->r_fvector3(section, "strap_position");
        ypr = pSettings->r_fvector3(section, "strap_orientation");
        ypr.mul(PI / 180.f);

        m_StrapOffset.setHPB(ypr.x, ypr.y, ypr.z);
        m_StrapOffset.translate_over(pos);
    }
#endif

    // load ammo classes
    m_ammoTypes.clear();
    LPCSTR S = pSettings->r_string(section, "ammo_class");
    if (S && S[0])
    {
        string128 _ammoItem;
        int count = _GetItemCount(S);
        for (int it = 0; it < count; ++it)
        {
            _GetItem(S, it, _ammoItem);
            m_ammoTypes.push_back(_ammoItem);
        }
    }

    iAmmoElapsed = pSettings->r_s32(section, "ammo_elapsed");
    iMagazineSize = pSettings->r_s32(section, "ammo_mag_size");

    ////////////////////////////////////////////////////
    // дисперсия стрельбы

    //подбрасывание камеры во время отдачи
    camMaxAngle = pSettings->r_float(section, "cam_max_angle");
    camMaxAngle = deg2rad(camMaxAngle);
    camRelaxSpeed = pSettings->r_float(section, "cam_relax_speed");
    camRelaxSpeed = deg2rad(camRelaxSpeed);
    if (pSettings->line_exist(section, "cam_relax_speed_ai"))
    {
        camRelaxSpeed_AI = pSettings->r_float(section, "cam_relax_speed_ai");
        camRelaxSpeed_AI = deg2rad(camRelaxSpeed_AI);
    }
    else
    {
        camRelaxSpeed_AI = camRelaxSpeed;
    }

    //	camDispersion		= pSettings->r_float		(section,"cam_dispersion"	);
    //	camDispersion		= deg2rad					(camDispersion);

    camMaxAngleHorz = pSettings->r_float(section, "cam_max_angle_horz");
    camMaxAngleHorz = deg2rad(camMaxAngleHorz);
    camStepAngleHorz = pSettings->r_float(section, "cam_step_angle_horz");
    camStepAngleHorz = deg2rad(camStepAngleHorz);
    camDispertionFrac = READ_IF_EXISTS(pSettings, r_float, section, "cam_dispertion_frac", 0.7f);
    //  [8/2/2005]
    // m_fParentDispersionModifier = READ_IF_EXISTS(pSettings, r_float, section, "parent_dispersion_modifier",1.0f);
    m_fPDM_disp_base = READ_IF_EXISTS(pSettings, r_float, section, "PDM_disp_base", 1.0f);
    m_fPDM_disp_vel_factor = READ_IF_EXISTS(pSettings, r_float, section, "PDM_disp_vel_factor", 1.0f);
    m_fPDM_disp_accel_factor = READ_IF_EXISTS(pSettings, r_float, section, "PDM_disp_accel_factor", 1.0f);
    m_fPDM_disp_crouch = READ_IF_EXISTS(pSettings, r_float, section, "PDM_disp_crouch", 1.0f);
    m_fPDM_disp_crouch_no_acc = READ_IF_EXISTS(pSettings, r_float, section, "PDM_disp_crouch_no_acc", 1.0f);
    //  [8/2/2005]

    fireDispersionConditionFactor = pSettings->r_float(section, "fire_dispersion_condition_factor");
    misfireProbability = pSettings->r_float(section, "misfire_probability");
    misfireConditionK = READ_IF_EXISTS(pSettings, r_float, section, "misfire_condition_k", 1.0f);
    conditionDecreasePerShot = pSettings->r_float(section, "condition_shot_dec");
    conditionDecreasePerShotOnHit = READ_IF_EXISTS(pSettings, r_float, section, "condition_shot_dec_on_hit", 0.f);
    conditionDecreasePerShotSilencer = READ_IF_EXISTS(pSettings, r_float, section, "condition_shot_dec_silencer", conditionDecreasePerShot);

    vLoadedFirePoint = pSettings->r_fvector3(section, "fire_point");

    if (pSettings->line_exist(section, "fire_point2"))
        vLoadedFirePoint2 = pSettings->r_fvector3(section, "fire_point2");
    else
        vLoadedFirePoint2 = vLoadedFirePoint;

    // hands
    eHandDependence = EHandDependence(pSettings->r_s32(section, "hand_dependence"));
    m_bIsSingleHanded = true;
    if (pSettings->line_exist(section, "single_handed"))
        m_bIsSingleHanded = !!pSettings->r_bool(section, "single_handed");
    //
    m_fMinRadius = pSettings->r_float(section, "min_radius");
    m_fMaxRadius = pSettings->r_float(section, "max_radius");

    // информация о возможных апгрейдах и их визуализации в инвентаре
    m_eScopeStatus = (ALife::EWeaponAddonStatus)pSettings->r_s32(section, "scope_status");
    m_eSilencerStatus = (ALife::EWeaponAddonStatus)pSettings->r_s32(section, "silencer_status");
    m_eGrenadeLauncherStatus = (ALife::EWeaponAddonStatus)pSettings->r_s32(section, "grenade_launcher_status");

    if (m_eSilencerStatus == ALife::eAddonPermanent)
        m_bLightShotEnabled = false;

    lowReadyTime = READ_IF_EXISTS(pSettings, r_float, section, "weapon_lower_speed",
        (BaseSlot() == FIRST_WEAPON_SLOT ? .2f : .3f));
    m_bZoomEnabled = !!pSettings->r_bool(section, "zoom_enabled");
    m_bUseScopeZoom = !!READ_IF_EXISTS(pSettings, r_bool, section, "use_scope_zoom", false);
    m_bUseScopeGrenadeZoom = !!READ_IF_EXISTS(pSettings, r_bool, section, "use_scope_grenade_zoom", false);
    m_bScopeShowIndicators = !!READ_IF_EXISTS(pSettings, r_bool, section, "scope_show_indicators", true);
    m_bIgnoreScopeTexture = !!READ_IF_EXISTS(pSettings, r_bool, section, "ignore_scope_texture", false);

    m_fZoomRotateTime = READ_IF_EXISTS(pSettings, r_float, hud_sect, "zoom_rotate_time", ROTATION_TIME);

    m_bScopeDynamicZoom = false;
    m_fScopeZoomFactor = 0;
    m_fRTZoomFactor = 0;

    m_fZoomFactor = CurrentZoomFactor();

    m_allScopeNames.clear();
    m_highlightAddons.clear();
    if (m_eScopeStatus == ALife::eAddonAttachable)
    {
        m_sScopeName = pSettings->r_string(section, "scope_name");
        m_iScopeX = pSettings->r_s32(section, "scope_x");
        m_iScopeY = pSettings->r_s32(section, "scope_y");

        m_allScopeNames.push_back(m_sScopeName);
        if (pSettings->line_exist(section, "scope_names"))
        {
            LPCSTR S = pSettings->r_string(section, "scope_names");
            if (S && S[0])
            {
                string128 _scopeItem;
                int count = _GetItemCount(S);
                for (int it = 0; it < count; ++it)
                {
                    _GetItem(S, it, _scopeItem);
                    m_allScopeNames.push_back(_scopeItem);
                    m_highlightAddons.push_back(_scopeItem);
                }
            }
        }
    }

    if (m_eSilencerStatus == ALife::eAddonAttachable)
    {
        m_sSilencerName = pSettings->r_string(section, "silencer_name");
        m_iSilencerX = pSettings->r_s32(section, "silencer_x");
        m_iSilencerY = pSettings->r_s32(section, "silencer_y");
    }

    if (m_eGrenadeLauncherStatus == ALife::eAddonAttachable)
    {
        m_sGrenadeLauncherName = pSettings->r_string(section, "grenade_launcher_name");
        m_iGrenadeLauncherX = pSettings->r_s32(section, "grenade_launcher_x");
        m_iGrenadeLauncherY = pSettings->r_s32(section, "grenade_launcher_y");
    }

    // Кости мировой модели оружия
    if (pSettings->line_exist(section, "scope_bone"))
    {
        const char* S = pSettings->r_string(section, "scope_bone");
        if (S && strlen(S))
        {
            const int count = _GetItemCount(S);
            string128 _scope_bone{};
            for (int it = 0; it < count; ++it)
            {
                _GetItem(S, it, _scope_bone);
                m_sWpn_scope_bones.push_back(_scope_bone);
            }
        }
        else
            m_sWpn_scope_bones.push_back(wpn_scope_def_bone);
    }
    else
        m_sWpn_scope_bones.push_back(wpn_scope_def_bone);
    m_sWpn_silencer_bone = READ_IF_EXISTS(pSettings, r_string, section, "silencer_bone", wpn_silencer_def_bone);
    m_sWpn_launcher_bone = READ_IF_EXISTS(pSettings, r_string, section, "launcher_bone", wpn_launcher_def_bone_shoc);
    m_sWpn_laser_bone = READ_IF_EXISTS(pSettings, r_string, section, "laser_ray_bones", "");
    m_sWpn_flashlight_bone = READ_IF_EXISTS(pSettings, r_string, section, "torch_cone_bones", "");

    if (pSettings->line_exist(section, "hidden_bones"))
    {
        const char* S = pSettings->r_string(section, "hidden_bones");
        if (S && strlen(S))
        {
            const int count = _GetItemCount(S);
            string128 _hidden_bone{};
            for (int it = 0; it < count; ++it)
            {
                _GetItem(S, it, _hidden_bone);
                hidden_bones.push_back(_hidden_bone);
            }
        }
    }

    // Кости худовой модели оружия - если не прописаны, используются имена из конфига мировой модели.
    if (pSettings->line_exist(hud_sect, "scope_bone"))
    {
        const char* S = pSettings->r_string(hud_sect, "scope_bone");
        if (S && strlen(S))
        {
            const int count = _GetItemCount(S);
            string128 _scope_bone{};
            for (int it = 0; it < count; ++it)
            {
                _GetItem(S, it, _scope_bone);
                m_sHud_wpn_scope_bones.push_back(_scope_bone);
            }
        }
        else
            m_sHud_wpn_scope_bones = m_sWpn_scope_bones;
    }
    else
        m_sHud_wpn_scope_bones = m_sWpn_scope_bones;
    m_sHud_wpn_silencer_bone = READ_IF_EXISTS(pSettings, r_string, hud_sect, "silencer_bone", m_sWpn_silencer_bone);
    m_sHud_wpn_launcher_bone = READ_IF_EXISTS(pSettings, r_string, hud_sect, "launcher_bone", m_sWpn_launcher_bone);
    m_sHud_wpn_laser_bone = READ_IF_EXISTS(pSettings, r_string, hud_sect, "laser_ray_bones", m_sWpn_laser_bone);
    m_sHud_wpn_flashlight_bone = READ_IF_EXISTS(pSettings, r_string, hud_sect, "torch_cone_bones", m_sWpn_flashlight_bone);

    if (pSettings->line_exist(hud_sect, "hidden_bones"))
    {
        const char* S = pSettings->r_string(hud_sect, "hidden_bones");
        if (S && strlen(S))
        {
            const int count = _GetItemCount(S);
            string128 _hidden_bone{};
            for (int it = 0; it < count; ++it)
            {
                _GetItem(S, it, _hidden_bone);
                hud_hidden_bones.push_back(_hidden_bone);
            }
        }
    }
    else
        hud_hidden_bones = hidden_bones;

    //Можно и из конфига прицела читать и наоборот! Пока так.
    m_fZoomHudFov = 0.0f;
    m_f3dssHudFov = 0.0f;
    m_fScopeInertionFactor = m_fControlInertionFactor;

    InitAddons();

    m_bHideCrosshairInZoom = true;
    if (pSettings->line_exist(hud_sect, "zoom_hide_crosshair"))
        m_bHideCrosshairInZoom = !!pSettings->r_bool(hud_sect, "zoom_hide_crosshair");

    m_bZoomInertionAllow =
        READ_IF_EXISTS(pSettings, r_bool, hud_sect, "allow_zoom_inertion", IS_OGSR_GA ? true : READ_IF_EXISTS(pSettings, r_bool, "features", "default_allow_zoom_inertion", true));
    m_bScopeZoomInertionAllow = READ_IF_EXISTS(pSettings, r_bool, hud_sect, "allow_scope_zoom_inertion",
                                               IS_OGSR_GA ? true : READ_IF_EXISTS(pSettings, r_bool, "features", "default_allow_scope_zoom_inertion", true));

    //////////////////////////////////////////////////////////

    m_bHasTracers = READ_IF_EXISTS(pSettings, r_bool, section, "tracers", true);
    m_u8TracerColorID = READ_IF_EXISTS(pSettings, r_u8, section, "tracers_color_ID", u8(-1));

    string256 temp;
    for (int i = egdNovice; i < egdCount; ++i)
    {
        strconcat(sizeof(temp), temp, "hit_probability_", get_token_name(difficulty_type_token, i));
        m_hit_probability[i] = READ_IF_EXISTS(pSettings, r_float, section, temp, 1.f);
    }

    if (pSettings->line_exist(section, "highlight_addons"))
    {
        LPCSTR S = pSettings->r_string(section, "highlight_addons");
        if (S && S[0])
        {
            string128 _addonItem;
            int count = _GetItemCount(S);
            for (int it = 0; it < count; ++it)
            {
                _GetItem(S, it, _addonItem);
                ASSERT_FMT(pSettings->section_exist(_addonItem), "Section [%s] not found!", _addonItem);
                m_highlightAddons.emplace_back(_addonItem);
            }
        }
    }

    if (!laser_light_render && pSettings->line_exist(section, "laser_light_section"))
    {
        has_laser = true;

        laserdot_attach_bone = READ_IF_EXISTS(pSettings, r_string, section, "laserdot_attach_bone", "");
        laserdot_attach_offset =
            Fvector{READ_IF_EXISTS(pSettings, r_float, section, "laserdot_attach_offset_x", 0.0f), READ_IF_EXISTS(pSettings, r_float, section, "laserdot_attach_offset_y", 0.0f),
                    READ_IF_EXISTS(pSettings, r_float, section, "laserdot_attach_offset_z", 0.0f)};
        laserdot_world_attach_offset = Fvector{READ_IF_EXISTS(pSettings, r_float, section, "laserdot_world_attach_offset_x", 0.0f),
                                               READ_IF_EXISTS(pSettings, r_float, section, "laserdot_world_attach_offset_y", 0.0f),
                                               READ_IF_EXISTS(pSettings, r_float, section, "laserdot_world_attach_offset_z", 0.0f)};

        constexpr bool b_r2 = true;

        const char* m_light_section = pSettings->r_string(section, "laser_light_section");

        laser_lanim = LALib.FindItem(READ_IF_EXISTS(pSettings, r_string, m_light_section, "color_animator", ""));

        laser_light_render = ::Render->light_create();
        laser_light_render->set_type(IRender_Light::SPOT);
        laser_light_render->set_shadow(false);
        laser_light_render->set_moveable(true);

        const Fcolor clr = READ_IF_EXISTS(pSettings, r_fcolor, m_light_section, b_r2 ? "color_r2" : "color", (Fcolor{1.0f, 0.0f, 0.0f, 1.0f}));
        laser_fBrightness = clr.intensity();
        laser_light_render->set_color(clr);
        const float range = READ_IF_EXISTS(pSettings, r_float, m_light_section, b_r2 ? "range_r2" : "range", 100.f);
        laser_light_render->set_range(range);
        laser_light_render->set_cone(deg2rad(READ_IF_EXISTS(pSettings, r_float, m_light_section, "spot_angle", 1.f)));
        laser_light_render->set_texture(READ_IF_EXISTS(pSettings, r_string, m_light_section, "spot_texture", nullptr));
    }

    if (!flashlight_render && pSettings->line_exist(section, "flashlight_section"))
    {
        has_flashlight = true;

        flashlight_attach_bone = pSettings->r_string(section, "torch_light_bone");
        flashlight_attach_offset = Fvector{pSettings->r_float(section, "torch_attach_offset_x"), pSettings->r_float(section, "torch_attach_offset_y"),
                                           pSettings->r_float(section, "torch_attach_offset_z")};
        flashlight_omni_attach_offset = Fvector{pSettings->r_float(section, "torch_omni_attach_offset_x"), pSettings->r_float(section, "torch_omni_attach_offset_y"),
                                                pSettings->r_float(section, "torch_omni_attach_offset_z")};
        flashlight_world_attach_offset = Fvector{pSettings->r_float(section, "torch_world_attach_offset_x"), pSettings->r_float(section, "torch_world_attach_offset_y"),
                                                 pSettings->r_float(section, "torch_world_attach_offset_z")};
        flashlight_omni_world_attach_offset =
            Fvector{pSettings->r_float(section, "torch_omni_world_attach_offset_x"), pSettings->r_float(section, "torch_omni_world_attach_offset_y"),
                    pSettings->r_float(section, "torch_omni_world_attach_offset_z")};

        constexpr bool b_r2 = true;

        const char* m_light_section = pSettings->r_string(section, "flashlight_section");

        flashlight_lanim = LALib.FindItem(READ_IF_EXISTS(pSettings, r_string, m_light_section, "color_animator", ""));

        flashlight_render = ::Render->light_create();
        flashlight_render->set_type(IRender_Light::SPOT);
        flashlight_render->set_shadow(ParentIsActor());
        flashlight_render->set_moveable(true);

        const Fcolor clr = READ_IF_EXISTS(pSettings, r_fcolor, m_light_section, b_r2 ? "color_r2" : "color", (Fcolor{0.6f, 0.55f, 0.55f, 1.0f}));

        bool useVolumetric = READ_IF_EXISTS(pSettings, r_bool, m_light_section, "volumetric_enabled", false);
        if (useVolumetric)
        {
            flashlight_render->set_volumetric(useVolumetric);

            float volIntensity = READ_IF_EXISTS(pSettings, r_float, m_light_section, "volumetric_intensity", 0.2f);
            volIntensity = std::clamp(volIntensity, 0.f, 1.f);
            flashlight_render->set_volumetric_intensity(volIntensity);

            float volDistance = READ_IF_EXISTS(pSettings, r_float, m_light_section, "volumetric_distance", 1.f);
            volDistance = std::clamp(volDistance, 0.f, 1.f);
            flashlight_render->set_volumetric_distance(volDistance);
        }

        flashlight_fBrightness = clr.intensity();
        flashlight_render->set_color(clr);
        const float range = READ_IF_EXISTS(pSettings, r_float, m_light_section, b_r2 ? "range_r2" : "range", 50.f);
        flashlight_render->set_range(range);
        flashlight_render->set_cone(deg2rad(READ_IF_EXISTS(pSettings, r_float, m_light_section, "spot_angle", 60.f)));
        flashlight_render->set_texture(READ_IF_EXISTS(pSettings, r_string, m_light_section, "spot_texture", nullptr));

        flashlight_omni = ::Render->light_create();
        flashlight_omni->set_type(
            (IRender_Light::LT)(READ_IF_EXISTS(pSettings, r_u8, m_light_section, "omni_type",
                                               2))); // KRodin: вообще omni это обычно поинт, но поинт светит во все стороны от себя, поэтому тут спот используется по умолчанию.
        flashlight_omni->set_shadow(false);
        flashlight_omni->set_moveable(true);

        const Fcolor oclr = READ_IF_EXISTS(pSettings, r_fcolor, m_light_section, b_r2 ? "omni_color_r2" : "omni_color", (Fcolor{1.0f, 1.0f, 1.0f, 0.0f}));
        flashlight_omni->set_color(oclr);
        const float orange = READ_IF_EXISTS(pSettings, r_float, m_light_section, b_r2 ? "omni_range_r2" : "omni_range", 0.25f);
        flashlight_omni->set_range(orange);
    }

    dof_transition_time = READ_IF_EXISTS(pSettings, r_float, section, "dof_transition_time", 0.6f);
    dof_params_zoom = (READ_IF_EXISTS(pSettings, r_fvector4, section, "dof_zoom_params", (Fvector4{0, 0, 0, 1.6}))); //(Fvector4{0.1, 0.4, 0, 1.6})
    dof_params_reload = (READ_IF_EXISTS(pSettings, r_fvector4, section, "dof_reload_params", (Fvector4{0, 0, 1, 0})));

    dont_interrupt_shot_anm = READ_IF_EXISTS(pSettings, r_bool, section, "dont_interrupt_shot_anm", false);
    is_gunslinger_weapon = READ_IF_EXISTS(pSettings, r_bool, section, "is_gunslinger_weapon", false);

    if (pSettings->line_exist(section, "bullet_textures_in_model"))
    {
        const char* str = pSettings->r_string(section, "bullet_textures_in_model");
        for (int i{}, count = _GetItemCount(str); i < count;)
        {
            xr_string bullet_tex;
            _GetItem(str, i++, bullet_tex);
            bullet_textures_in_model.emplace_back(std::move(bullet_tex));
        }
    }
    if (pSettings->line_exist(section, "bullet_textures_for_ammos"))
    {
        const char* str = pSettings->r_string(section, "bullet_textures_for_ammos");
        for (int i{}, count = _GetItemCount(str); i < count;)
        {
            xr_string ammo_section, bullet_tex;
            _GetItem(str, i++, ammo_section);
            ASSERT_FMT(i < count, "Incorrect [bullet_textures_for_ammos] in section [%s]", section);
            _GetItem(str, i++, bullet_tex);
            bullet_textures_for_ammos.emplace(std::move(ammo_section), std::move(bullet_tex));
        }
    }
}

void CWeapon::LoadFireParams(LPCSTR section, LPCSTR prefix)
{
    camDispersion = pSettings->r_float(section, "cam_dispersion");
    camDispersion = deg2rad(camDispersion);

    if (pSettings->line_exist(section, "cam_dispersion_inc"))
    {
        camDispersionInc = pSettings->r_float(section, "cam_dispersion_inc");
        camDispersionInc = deg2rad(camDispersionInc);
    }
    else
        camDispersionInc = 0;

    CShootingObject::LoadFireParams(section, prefix);
}

BOOL CWeapon::net_Spawn(CSE_Abstract* DC)
{
    BOOL bResult = inherited::net_Spawn(DC);

    auto E = smart_cast<CSE_ALifeItemWeapon*>(DC);

    // iAmmoCurrent					= E->a_current;
    iAmmoElapsed = E->a_elapsed;

    m_flagsAddOnState = E->m_addon_flags.get();
    m_ammoType = E->ammo_type;

    SetState(E->wpn_state);
    SetNextState(E->wpn_state);

    if (m_ammoType >= m_ammoTypes.size())
    {
        Msg("! [%s]: %s: wrong m_ammoType[%u/%u]", __FUNCTION__, cName().c_str(), m_ammoType, m_ammoTypes.size() - 1);
        m_ammoType = 0;
        auto se_obj = alife_object();
        if (se_obj)
        {
            auto W = smart_cast<CSE_ALifeItemWeapon*>(se_obj);
            W->ammo_type = m_ammoType;
        }
    }

    m_DefaultCartridge.Load(*m_ammoTypes[m_ammoType], u8(m_ammoType));
    if (iAmmoElapsed)
    {
        // нож автоматически заряжается двумя патронами, хотя
        // размер магазина у него 0. Что бы зря не ругаться, проверим
        // что в конфиге размер магазина не нулевой.
        if (iMagazineSize && iAmmoElapsed > (iMagazineSize + 1))
        {
            Msg("! [%s]: %s: wrong iAmmoElapsed[%u/%u]", __FUNCTION__, cName().c_str(), iAmmoElapsed, iMagazineSize);
            iAmmoElapsed = iMagazineSize;
            auto se_obj = alife_object();
            if (se_obj)
            {
                auto W = smart_cast<CSE_ALifeItemWeapon*>(se_obj);
                W->a_elapsed = iAmmoElapsed;
            }
        }
        m_fCurrentCartirdgeDisp = m_DefaultCartridge.m_kDisp;
        for (int i = 0; i < iAmmoElapsed; ++i)
            m_magazine.push_back(m_DefaultCartridge);
    }

    UpdateAddonsVisibility();
    InitAddons();

    VERIFY((u32)iAmmoElapsed == m_magazine.size());

    if (m_bLightShotEnabled)
        Light_Create();

    return bResult;
}

void CWeapon::net_Destroy()
{
    inherited::net_Destroy();

    //удалить объекты партиклов
    StopFlameParticles();
    StopFlameParticles2();
    StopLight();
    Light_Destroy();

    m_magazine.clear();
    m_magazine.shrink_to_fit();
}

BOOL CWeapon::IsUpdating()
{
    bool bIsActiveItem = m_pCurrentInventory && m_pCurrentInventory->ActiveItem() == this;
    return bIsActiveItem || bWorking || IsPending() || getVisible();
}

void CWeapon::net_Export(CSE_Abstract* E)
{
    inherited::net_Export(E);

    CSE_ALifeInventoryItem* itm = smart_cast<CSE_ALifeInventoryItem*>(E);
    itm->m_fCondition = m_fCondition;

    CSE_ALifeItemWeapon* wpn = smart_cast<CSE_ALifeItemWeapon*>(E);
    wpn->wpn_flags = IsUpdating() ? 1 : 0;
    wpn->a_elapsed = u16(iAmmoElapsed);
    wpn->m_addon_flags.flags = m_flagsAddOnState;
    wpn->ammo_type = (u8)m_ammoType;
    wpn->wpn_state = (u8)GetState();
    wpn->m_bZoom = (u8)m_bZoomMode;
}

void CWeapon::save(NET_Packet& output_packet)
{
    inherited::save(output_packet);
    save_data(iAmmoElapsed, output_packet);
    const u8 savedAddons = cant.PackAddons(m_flagsAddOnState);
    save_data(savedAddons, output_packet);
    save_data(m_ammoType, output_packet);
    save_data(m_bZoomMode, output_packet);
}

void CWeapon::load(IReader& input_packet)
{
    inherited::load(input_packet);
    load_data(iAmmoElapsed, input_packet);
    u8 savedAddons{};
    load_data(savedAddons, input_packet);
    m_flagsAddOnState = cant.RestoreAddons(savedAddons);
    UpdateAddonsVisibility();
    load_data(m_ammoType, input_packet);
    load_data(m_bZoomMode, input_packet);

    if (m_bZoomMode)
        OnZoomIn();
    else
        OnZoomOut();
}

void CWeapon::OnEvent(NET_Packet& P, u16 type)
{
    switch (type)
    {
    case GE_WPN_STATE_CHANGE: {
        u8 state;
        P.r_u8(state);
        P.r_u8(m_sub_state);
        u8 NextAmmo = P.r_u8();
        if (NextAmmo == u8(-1))
            m_set_next_ammoType_on_reload = u32(-1);
        else
            m_set_next_ammoType_on_reload = u8(NextAmmo);

        OnStateSwitch(u32(state), GetState());
    }
    break;
    default: {
        inherited::OnEvent(P, type);
    }
    break;
    }
};

void CWeapon::shedule_Update(u32 dT)
{
    // Inherited
    inherited::shedule_Update(dT);
}

namespace
{
// Stance of a gun on its way from the old object to the one that replaces it after a scope change.
// It is still the same gun to the player, so neither safe nor the preferred aim should be lost.
struct ReplacedGun
{
    std::string section;
    u16 owner{u16(-1)};
    u32 time{};
    bool safe{}, cant{}, inHands{};
} replacedGun;
}

void CWeapon::HandOverStance(const char* newSection)
{
    auto* actor = smart_cast<CActor*>(H_Parent());
    if (!actor)
        return;
    replacedGun = {newSection, actor->ID(), Device.dwTimeGlobal, lowReady.requested, cant.preferred, this == actor->inventory().ActiveItem()};
}

void CWeapon::OnH_B_Independent(bool just_before_destroy)
{
    lowReady = {};
    cant = {};
    m_replacedInHands = false;
    RemoveShotEffector();

    inherited::OnH_B_Independent(just_before_destroy);

    //завершить принудительно все процессы что шли
    FireEnd();
    SetPending(FALSE);
    SwitchState(eIdle);

    m_strapped_mode = false;
    OnZoomOut();
    m_fZoomRotationFactor = 0.f;
    UpdateXForm();
}

void CWeapon::OnH_A_Independent()
{
    inherited::OnH_A_Independent();
    Light_Destroy();
};

void CWeapon::OnH_A_Chield()
{
    inherited::OnH_A_Chield();

    if (replacedGun.owner == H_Parent()->ID() && replacedGun.section == cNameSect().c_str())
    {
        if (Device.dwTimeGlobal - replacedGun.time < 3000)
        {
            lowReady.requested = replacedGun.safe;
            cant.preferred = replacedGun.cant;
            m_replacedInHands = replacedGun.inHands;
        }
        replacedGun = {};
    }

    UpdateAddonsVisibility();
};

void CWeapon::OnActiveItem()
{
    // A scope change in the hands is not a draw: keep the stance as it was, whatever the draw settings say.
    const bool replaced = m_replacedInHands, safe = lowReady.requested;
    m_replacedInHands = false;
    HolsterHandling();
    inherited::OnActiveItem();
    if (replaced)
        lowReady.requested = safe;
    else
    {
        const bool quickDraw = m_pCurrentInventory && m_pCurrentInventory->DrawingSafePrimary() &&
            m_pCurrentInventory->ItemFromSlot(SECOND_WEAPON_SLOT) == this;
        lowReady.Draw(!IsZoomed() && smart_cast<CActor*>(H_Parent()) &&
            (quickDraw || (g_safe_on_draw && pipads::Firearm(this))));
    }
    //если мы занружаемся и оружие было в руках
    SetState(eIdle);
    SetNextState(eIdle);
}

bool CWeapon::CanLower() const
{
    const auto state = GetState();
    return !IsZoomed() && !IsCanted() && (!IsGrenadeMode() || lowReady.requested) &&
        (state == eSprintStart || state == eSprintEnd ||
            (state == eDeviceSwitch && lowReady.requested) ||
            ((lowReady.requested || !IsPending()) && (state == eIdle || state == eMagEmpty)));
}

void CWeapon::HolsterHandling()
{
    lowReady.Holster(g_safe_remember != 0);
    cant.Holster();
}

bool CWeapon::CanCant() const
{
    return BaseSlot() == SECOND_WEAPON_SLOT && IsZoomEnabled() && pipads::Firearm(this) &&
        !smart_cast<const CWeaponShotgun*>(this) && !smart_cast<const CWeaponRPG7*>(this);
}

// Some HUD sets move the grip in their aim clips. The iron offset is
// authored for that grip, not for the hip loop, even with an optic fitted.
bool CWeapon::CantedGrip() const
{
    if (!IsCanted() || !HudItemData() || IsGrenadeMode()) return false;
    const bool gl = IsGrenadeLauncherAttached();
    return AnimationExist(gl ? "anm_idle_aim_start_w_gl" : "anm_idle_aim_start") &&
           AnimationExist(gl ? "anm_idle_aim_w_gl" : "anm_idle_aim");
}

void CWeapon::ReleaseCant(bool alternate, bool toggle)
{
    const bool wasCanted = IsCanted();
    cant.Release(alternate,toggle);
    if (wasCanted && !IsCanted() && GetState() == eIdle && !IsPending() && !IsZoomed() && HudItemData() &&
        g_player_hud && g_player_hud->script_anim_part == u8(-1) && !g_player_hud->script_anim_item_model)
        PlayAnimIdle();
}

void CWeapon::OnHiddenItem()
{
    if (!lowReady.stowing) HolsterHandling();
    inherited::OnHiddenItem();
    if (!IsActorHidePending())
    {
        SetState(eHidden);
        SetNextState(eHidden);
    }
    m_set_next_ammoType_on_reload = u32(-1);
}

bool CWeapon::NeedBlendAnm()
{
    /*if (GetState() == eIdle && Actor()->is_safemode())
        return true;*/

    /*if (IsZoomed() && psDeviceFlags2.test(rsAimSway))
        return true;*/

    return inherited::NeedBlendAnm();
}

void CWeapon::OnH_B_Chield()
{
    inherited::OnH_B_Chield();

    OnZoomOut();
    m_set_next_ammoType_on_reload = u32(-1);
}

void CWeapon::OnBeforeDrop()
{
    if (auto io = smart_cast<CActor*>(H_Parent()); io && this == io->inventory().ActiveItem())
        shader_exports.set_dof_params(0.f, 0.f, 0.f, 0.f);

    inherited::OnBeforeDrop();
}

u8 CWeapon::idle_state()
{
    auto* actor = smart_cast<CActor*>(H_Parent());

    if (actor)
    {
        u32 st = actor->get_state();
        if (st & mcSprint)
            return eSubstateIdleSprint;
        else if (st & mcAnyAction && !(st & mcJump) && !(st & mcFall))
            return eSubstateIdleMoving;
    }

    return eIdle;
}

float CWeapon::dof_zoom_effect{}, CWeapon::dof_reload_effect{};

void CWeapon::UpdateCL()
{
    if (H_Parent() && !ParentIsActor() && (strapped_mode() || IsHidden()))
        return;

    inherited::UpdateCL();

    UpdateHUDAddonsVisibility();

    UpdateVisualBullets();

    //подсветка от выстрела
    UpdateLight();

    //нарисовать партиклы
    UpdateFlameParticles();
    UpdateFlameParticles2();

    VERIFY(smart_cast<IKinematics*>(Visual()));

    CInventoryItem* pActorItem{};
    auto pActor = smart_cast<CActor*>(H_Parent());
    if (pActor)
    {
        pActorItem = pActor->inventory().ActiveItem();
    }

    if (GetState() == eIdle)
    {
        auto state = idle_state();
        if (m_idle_state != state)
        {
            m_idle_state = state;
            if (GetNextState() != eMagEmpty && GetNextState() != eReload && GetNextState() != eHiding)
            {
                SwitchState(eIdle);
            }
        }

        if (pActor && pActorItem == this)
        {
            if (psActorFlags.test(AF_DOF_ZOOM) && m_bZoomMode && dof_zoom_effect < 1.f && !UseScopeTexture() && pActor->active_cam() == ACTOR_DEFS::eacFirstEye)
                UpdateDof(dof_zoom_effect, Is3dssEnabled() ? dof_params_reload : dof_params_zoom, false);
            else if (dof_zoom_effect > 0.f && (!m_bZoomMode || pActor->active_cam() != ACTOR_DEFS::eacFirstEye))
                UpdateDof(dof_zoom_effect, Is3dssEnabled() ? dof_params_reload : dof_params_zoom, true);

            if (dof_reload_effect > 0.f)
                UpdateDof(dof_reload_effect, dof_params_reload, true);
        }
    }
    else if (GetState() == eReload)
    {
        if (pActor && pActorItem == this)
        {
            if (psActorFlags.test(AF_DOF_RELOAD) && dof_reload_effect < 1.f && pActor->active_cam() == ACTOR_DEFS::eacFirstEye)
                UpdateDof(dof_reload_effect, dof_params_reload, false);
            else if (dof_reload_effect > 0.f && pActor->active_cam() != ACTOR_DEFS::eacFirstEye)
                UpdateDof(dof_reload_effect, dof_params_reload, true);
        }

        m_idle_state = eIdle;
    }
    else
    {
        if (pActor && pActorItem == this)
        {
            if (dof_reload_effect > 0.f)
                UpdateDof(dof_reload_effect, dof_params_reload, true);

            if (dof_zoom_effect > 0.f && (!m_bZoomMode || pActor->active_cam() != ACTOR_DEFS::eacFirstEye))
                UpdateDof(dof_zoom_effect, Is3dssEnabled() ? dof_params_reload : dof_params_zoom, true);
        }

        m_idle_state = eIdle;
    }

    UpdateLaser();
    UpdateFlashlight();
}

void CWeapon::UpdateDof(float& type, const Fvector4& params_type, const bool desire)
{
    if (desire)
        type -= Device.fTimeDelta / dof_transition_time;
    else
        type += Device.fTimeDelta / dof_transition_time;

    shader_exports.set_dof_params(params_type.x * type, params_type.y * type, params_type.z * type, params_type.w * type);
    clamp(type, 0.f, 1.f);
}

void CWeapon::UpdateLaser()
{
    if (laser_light_render)
    {
        auto io = smart_cast<CInventoryOwner*>(H_Parent());
        if (!laser_light_render->get_active() && IsLaserOn() && (!H_Parent() || (io && this == io->inventory().ActiveItem())))
        {
            laser_light_render->set_active(true);
            UpdateAddonsVisibility();
        }
        else if (laser_light_render->get_active() && (!IsLaserOn() || !(!H_Parent() || (io && this == io->inventory().ActiveItem()))))
        {
            laser_light_render->set_active(false);
            UpdateAddonsVisibility();
        }

        if (laser_light_render->get_active())
        {
            laser_pos = get_LastFP();
            // B1: the beam starts at the visible muzzle but points where the bullets go
            Fvector laser_dir = get_ShotFD();

            if (GetHUDmode())
            {
                if (laserdot_attach_bone.size())
                {
                    GetBoneOffsetPosDir(laserdot_attach_bone, laser_pos, laser_dir, laserdot_attach_offset);
                    CorrectDirFromWorldToHud(laser_dir);
                    // B1: when a clean ballistic ray exists, the beam points where the bullets go
                    // (origin stays at the visible bone). Otherwise the bone direction is the shot.
                    if (IsShotClean())
                        laser_dir = get_ShotFD();
                }
            }
            else
            {
                XFORM().transform_tiny(laser_pos, laserdot_world_attach_offset);
            }

            Fmatrix laserXForm;
            laserXForm.identity();
            laserXForm.k.set(laser_dir);
            Fvector::generate_orthonormal_basis_normalized(laserXForm.k, laserXForm.j, laserXForm.i);

            laser_light_render->set_position(laser_pos);
            laser_light_render->set_rotation(laserXForm.k, laserXForm.i);

            // calc color animator
            if (laser_lanim)
            {
                int frame;
                const u32 clr = laser_lanim->CalculateBGR(Device.fTimeGlobal, frame);

                Fcolor fclr{(float)color_get_B(clr), (float)color_get_G(clr), (float)color_get_R(clr), 1.f};
                fclr.mul_rgb(laser_fBrightness / 255.f);
                laser_light_render->set_color(fclr);
            }
        }
    }
}

void CWeapon::UpdateFlashlight()
{
    if (flashlight_render)
    {
        auto io = smart_cast<CInventoryOwner*>(H_Parent());
        if (!flashlight_render->get_active() && IsFlashlightOn() && (!H_Parent() || (io && this == io->inventory().ActiveItem())))
        {
            flashlight_render->set_active(true);
            flashlight_omni->set_active(true);
            UpdateAddonsVisibility();
        }
        else if (flashlight_render->get_active() && (!IsFlashlightOn() || !(!H_Parent() || (io && this == io->inventory().ActiveItem()))))
        {
            flashlight_render->set_active(false);
            flashlight_omni->set_active(false);
            UpdateAddonsVisibility();
        }

        if (flashlight_render->get_active())
        {
            Fvector flashlight_pos_omni, flashlight_dir, flashlight_dir_omni;

            if (GetHUDmode())
            {
                GetBoneOffsetPosDir(flashlight_attach_bone, flashlight_pos, flashlight_dir, flashlight_attach_offset);
                CorrectDirFromWorldToHud(flashlight_dir);

                GetBoneOffsetPosDir(flashlight_attach_bone, flashlight_pos_omni, flashlight_dir_omni, flashlight_omni_attach_offset);
                CorrectDirFromWorldToHud(flashlight_dir_omni);
            }
            else
            {
                flashlight_dir = get_LastFD();
                XFORM().transform_tiny(flashlight_pos, flashlight_world_attach_offset);

                flashlight_dir_omni = get_LastFD();
                XFORM().transform_tiny(flashlight_pos_omni, flashlight_omni_world_attach_offset);
            }

            Fmatrix flashlightXForm;
            flashlightXForm.identity();
            flashlightXForm.k.set(flashlight_dir);
            Fvector::generate_orthonormal_basis_normalized(flashlightXForm.k, flashlightXForm.j, flashlightXForm.i);
            flashlight_render->set_position(flashlight_pos);
            flashlight_render->set_rotation(flashlightXForm.k, flashlightXForm.i);

            Fmatrix flashlightomniXForm;
            flashlightomniXForm.identity();
            flashlightomniXForm.k.set(flashlight_dir_omni);
            Fvector::generate_orthonormal_basis_normalized(flashlightomniXForm.k, flashlightomniXForm.j, flashlightomniXForm.i);
            flashlight_omni->set_position(flashlight_pos_omni);
            flashlight_omni->set_rotation(flashlightomniXForm.k, flashlightomniXForm.i);

            // calc color animator
            if (flashlight_lanim)
            {
                int frame;
                const u32 clr = flashlight_lanim->CalculateBGR(Device.fTimeGlobal, frame);

                Fcolor fclr{(float)color_get_B(clr), (float)color_get_G(clr), (float)color_get_R(clr), 1.f};
                fclr.mul_rgb(flashlight_fBrightness / 255.f);
                flashlight_render->set_color(fclr);
                flashlight_omni->set_color(fclr);
            }
        }
    }
}

void CWeapon::renderable_Render(u32 context_id, IRenderable* root)
{
    UpdateXForm();

    //нарисовать подсветку
    RenderLight();

    inherited::renderable_Render(context_id, root);
}

void CWeapon::render_hud_mode(u32 context_id, IRenderable* root)
{
    RenderLight();

    inherited::render_hud_mode(context_id, root);
}

bool CWeapon::need_renderable() { return !(IsZoomed() && UseScopeTexture() && !IsRotatingToZoom()); }

void CWeapon::signal_HideComplete()
{
    if (lowReady.stowing) lowReady.Holster(g_safe_remember != 0);
    if (H_Parent())
        setVisible(FALSE);
    SetPending(FALSE);
}

void CWeapon::SetDefaults()
{
    bWorking2 = false;
    SetPending(FALSE);

    m_flags.set(FUsingCondition, TRUE);
    m_flagsAddOnState = 0;
    m_bZoomMode = false;
}

void CWeapon::UpdatePosition(const Fmatrix& trans)
{
    Position().set(trans.c);
    XFORM().mul(trans, m_strapped_mode ? m_StrapOffset : m_Offset);
    VERIFY(!fis_zero(DET(renderable.xform)));
}

bool CWeapon::Action(s32 cmd, u32 flags)
{
    if (inherited::Action(cmd, flags))
        return true;

    switch (cmd)
    {
    case kWPN_FIRE: {
        //если оружие чем-то занято, то ничего не делать
        {
            if (flags & CMD_START)
            {
                if (IsPending())
                    return false;
                FireStart();
            }
            else
                FireEnd();
        };
    }
        return true;
    case kWPN_NEXT: {
        if (IsPending())
        {
            return false;
        }

        if (psActorFlags.test(AF_LOCK_RELOAD) && ParentIsActor() && g_actor->get_state() & mcSprint)
            return true;

        if (flags & CMD_START)
        {
            u32 l_newType = m_ammoType;
            bool b1, b2;
            do
            {
                l_newType = (l_newType + 1) % m_ammoTypes.size();
                b1 = l_newType != m_ammoType;
                b2 = unlimited_ammo() ? false : (!m_pCurrentInventory->GetAmmo(*m_ammoTypes[l_newType], ParentIsActor()));
            } while (b1 && b2);

            if (l_newType != m_ammoType)
            {
                m_set_next_ammoType_on_reload = l_newType;

                Reload();
            }
        }
    }
        return true;

    case kCANTED_AIM:
    case kWPN_ZOOM: {
        const bool start = (flags & CMD_START) != 0;
        const bool toggle = psActorFlags.is(AF_WPN_AIM_TOGGLE);
        const bool alternate = cmd == kCANTED_AIM;
        if (!start && (alternate || cant.active))
        {
            ReleaseCant(alternate,toggle);
            return true;
        }
        if (start && !alternate && cant.active)
        {
            if (toggle)
                ReleaseCant();
            return true;
        }
        const u32 state = GetState();
        if (start && (alternate || (cant.preferred && !IsZoomed())))
        {
            auto* actor = smart_cast<CActor*>(H_Parent());
            if (CanCant() && actor && actor->cam_Active() == actor->cam_FirstEye() &&
                HudItemData() && g_player_hud && g_player_hud->script_anim_part == u8(-1) &&
                !g_player_hud->script_anim_item_model && g_player_hud->script_anim_offset_factor <= .001f &&
                (state == eFire || state == eFire2 || state == eMagEmpty ||
                    ((state == eIdle || state == eSprintStart || state == eSprintEnd) && !IsPending())))
            {
                if (alternate && cant.Preselect(IsZoomed())) return true;
                lowReady.requested = false;
                if (cant.active)
                {
                    cant.Normal();
                    OnZoomIn();
                }
                else
                {
                    if (IsZoomed())
                    {
                        // Tear down the zoom effectors without playing an aim-to-hip clip.
                        switchingToCant = true;
                        OnZoomOut();
                        switchingToCant = false;
                    }
                    cant.Begin();
                    SprintType = false;
                    if (state == eSprintStart || state == eSprintEnd)
                        SwitchState(eIdle);
                    else if (state == eIdle)
                        PlayAnimIdle();
                }
                return true;
            }
        }
        if (alternate) return false;
        const bool bPending = IsPending();
        if (IsZoomEnabled() && (state == eFire || state == eFire2 || state == eMagEmpty || state == eIdle || !bPending))
        {
            if (flags & CMD_START)
            {
                if (psActorFlags.is(AF_WPN_AIM_TOGGLE) && IsZoomed())
                {
                    OnZoomOut();
                    if (!bPending)
                        SwitchState(eIdle);
                }
                else
                {
                    OnZoomIn();
                    if (!bPending)
                        SwitchState(eIdle);
                }
            }
            else if (IsZoomed() && !psActorFlags.is(AF_WPN_AIM_TOGGLE))
            {
                OnZoomOut();
                if (!bPending)
                    SwitchState(eIdle);
            }
            return true;
        }
        else
            return false;
    }

    case kWPN_ZOOM_INC:
    case kWPN_ZOOM_DEC: {
        if (IsZoomEnabled() && IsZoomed() && m_bScopeDynamicZoom && IsScopeAttached() && (flags & CMD_START))
        {
            // если в режиме ПГ - не будем давать использовать динамический зум
            if (IsGrenadeMode())
                return false;

            ZoomChange(cmd == kWPN_ZOOM_INC);

            return true;
        }
        else
            return false;
    }
    }
    return false;
}

void CWeapon::GetZoomData(const float scope_factor, float& delta, float& min_zoom_factor)
{
    float def_fov = Core.Features.test(xrCore::Feature::ogse_wpn_zoom_system) ? 1.f : g_fov;
    float delta_factor_total = def_fov - scope_factor;
    VERIFY(delta_factor_total > 0);
    min_zoom_factor = def_fov - delta_factor_total * m_fMinZoomK;
    delta = (delta_factor_total * (1 - m_fMinZoomK)) / m_fZoomStepCount;
}

void CWeapon::ZoomChange(bool inc)
{
    bool wasChanged = false;

    if (Is3dssEnabled())
    {
// Simp: переменную кратность в новых прицелах сделал на скриптах, мб в будущем верну в двиг, но пока так.
        return;
    }
    else
    {
        float delta, min_zoom_factor;
        GetZoomData(m_fScopeZoomFactor, delta, min_zoom_factor);

        const float currentZoomFactor = m_fZoomFactor;

        if (Core.Features.test(xrCore::Feature::ogse_wpn_zoom_system))
        {
            m_fZoomFactor += delta * (inc ? 1 : -1);
            clamp(m_fZoomFactor, min_zoom_factor, m_fScopeZoomFactor);
        }
        else
        {
            m_fZoomFactor -= delta * (inc ? 1 : -1);
            clamp(m_fZoomFactor, m_fScopeZoomFactor, min_zoom_factor);
        }

        wasChanged = !fsimilar(currentZoomFactor, m_fZoomFactor);

        if (H_Parent() && !IsRotatingToZoom())
            m_fRTZoomFactor = m_fZoomFactor; // store current
    }

    if (wasChanged)
    {
        OnZoomChanged();
    }
}

void CWeapon::SpawnAmmo(u32 boxCurr, LPCSTR ammoSect, u32 ParentID)
{
    if (!m_ammoTypes.size())
        return;

    if (!ammoSect)
        ammoSect = m_ammoTypes.front().c_str();

    CSE_Abstract* D = F_entity_Create(ammoSect);

    if (auto l_pA = smart_cast<CSE_ALifeItemAmmo*>(D))
    {
        l_pA->m_boxSize = (u16)pSettings->r_s32(ammoSect, "box_size");
        D->s_name = ammoSect;
        D->set_name_replace("");
        D->s_gameid = u8(GameID());
        D->s_RP = 0xff;
        D->ID = 0xffff;
        if (ParentID == 0xffffffff)
            D->ID_Parent = (u16)H_Parent()->ID();
        else
            D->ID_Parent = (u16)ParentID;

        D->ID_Phantom = 0xffff;
        D->s_flags.assign(M_SPAWN_OBJECT_LOCAL);
        D->RespawnTime = 0;
        l_pA->m_tNodeID = ai_location().level_vertex_id();

        if (boxCurr == 0xffffffff)
            boxCurr = l_pA->m_boxSize;

        while (boxCurr)
        {
            l_pA->a_elapsed = (u16)(boxCurr > l_pA->m_boxSize ? l_pA->m_boxSize : boxCurr);
            NET_Packet P;
            D->Spawn_Write(P, TRUE);
            Level().Send(P, net_flags(TRUE));

            if (boxCurr > l_pA->m_boxSize)
                boxCurr -= l_pA->m_boxSize;
            else
                boxCurr = 0;
        }
    };
    F_entity_Destroy(D);
}

int CWeapon::GetAmmoCurrent(bool use_item_to_spawn) const
{
    int l_count = iAmmoElapsed;
    if (!m_pCurrentInventory)
        return l_count;

    //чтоб не делать лишних пересчетов
    if (m_pCurrentInventory->ModifyFrame() <= m_dwAmmoCurrentCalcFrame)
        return l_count + iAmmoCurrent;

    m_dwAmmoCurrentCalcFrame = Device.dwFrame;
    iAmmoCurrent = 0;

    for (int i = 0; i < (int)m_ammoTypes.size(); ++i)
    {
        iAmmoCurrent += GetAmmoCount_forType(m_ammoTypes[i]);

        if (!use_item_to_spawn)
            continue;

        if (!inventory_owner().item_to_spawn())
            continue;

        iAmmoCurrent += inventory_owner().ammo_in_box_to_spawn();
    }
    return l_count + iAmmoCurrent;
}

int CWeapon::GetAmmoCount(u8 ammo_type, u32 max) const
{
    VERIFY(m_pInventory);
    R_ASSERT(ammo_type < m_ammoTypes.size());

    return GetAmmoCount_forType(m_ammoTypes[ammo_type], max);
}

int CWeapon::GetAmmoCount_forType(shared_str const& ammo_type, u32 max) const
{
    u32 res = 0;
    auto callback = [&](const auto pIItem) -> bool {
        auto* ammo = smart_cast<CWeaponAmmo*>(pIItem);
        if (ammo->cNameSect() == ammo_type)
            res += ammo->m_boxCurr;
        return (max > 0 && res >= max);
    };

    m_pCurrentInventory->IterateAmmo(false, callback);
    if (max == 0 || res < max)
        if (!smart_cast<const CActor*>(H_Parent()) || !psActorFlags.test(AF_AMMO_ON_BELT))
            m_pCurrentInventory->IterateAmmo(true, callback);

    return res;
}

float CWeapon::GetConditionMisfireProbability() const
{
    if (GetCondition() > 0.95f)
        return 0.0f;

    float mis = misfireProbability + powf(1.f - GetCondition(), 3.f) * misfireConditionK;
    clamp(mis, 0.0f, 0.99f);
    return mis;
}

BOOL CWeapon::CheckForMisfire()
{
    if (!smart_cast<CActor*>(H_Parent())) // KRodin: НПС не нужны осечки.
        return FALSE;

    float rnd = ::Random.randF(0.f, 1.f);
    float mp = GetConditionMisfireProbability();
    if (rnd < mp)
    {
        FireEnd();
        SwitchMisfire(true);
        return TRUE;
    }
    else
        return FALSE;
}

void CWeapon::Reload() { OnZoomOut(); }

void CWeapon::DeviceSwitch() { OnZoomOut(); }

bool CWeapon::IsGrenadeLauncherAttached() const
{
    return (CSE_ALifeItemWeapon::eAddonAttachable == m_eGrenadeLauncherStatus && 0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher)) ||
        CSE_ALifeItemWeapon::eAddonPermanent == m_eGrenadeLauncherStatus;
}

bool CWeapon::IsScopeAttached() const
{
    return (CSE_ALifeItemWeapon::eAddonAttachable == m_eScopeStatus && 0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonScope)) ||
        CSE_ALifeItemWeapon::eAddonPermanent == m_eScopeStatus;
}

bool CWeapon::IsSilencerAttached() const
{
    return (CSE_ALifeItemWeapon::eAddonAttachable == m_eSilencerStatus && 0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonSilencer)) ||
        CSE_ALifeItemWeapon::eAddonPermanent == m_eSilencerStatus;
}

bool CWeapon::GrenadeLauncherAttachable() const { return (CSE_ALifeItemWeapon::eAddonAttachable == m_eGrenadeLauncherStatus); }
bool CWeapon::ScopeAttachable() const { return (CSE_ALifeItemWeapon::eAddonAttachable == m_eScopeStatus); }
bool CWeapon::SilencerAttachable() const { return (CSE_ALifeItemWeapon::eAddonAttachable == m_eSilencerStatus); }

void CWeapon::UpdateHUDAddonsVisibility()
{
    if (!GetHUDmode())
        return;

    if (ScopeAttachable())
        HudItemData()->set_bone_visible(m_sHud_wpn_scope_bones, IsScopeAttached());

    if (m_eScopeStatus == ALife::eAddonDisabled)
        HudItemData()->set_bone_visible(m_sHud_wpn_scope_bones, FALSE, TRUE);
    else if (m_eScopeStatus == ALife::eAddonPermanent)
        HudItemData()->set_bone_visible(m_sHud_wpn_scope_bones, TRUE, TRUE);

    if (SilencerAttachable())
        HudItemData()->set_bone_visible(m_sHud_wpn_silencer_bone, IsSilencerAttached());

    if (m_eSilencerStatus == ALife::eAddonDisabled)
        HudItemData()->set_bone_visible(m_sHud_wpn_silencer_bone, FALSE, TRUE);
    else if (m_eSilencerStatus == ALife::eAddonPermanent)
        HudItemData()->set_bone_visible(m_sHud_wpn_silencer_bone, TRUE, TRUE);

    if (!HudItemData()->has_bone(m_sHud_wpn_launcher_bone) && HudItemData()->has_bone(wpn_launcher_def_bone_cop))
        m_sHud_wpn_launcher_bone = wpn_launcher_def_bone_cop;

    if (GrenadeLauncherAttachable())
        HudItemData()->set_bone_visible(m_sHud_wpn_launcher_bone, IsGrenadeLauncherAttached());

    if (m_eGrenadeLauncherStatus == ALife::eAddonDisabled)
        HudItemData()->set_bone_visible(m_sHud_wpn_launcher_bone, FALSE, TRUE);
    else if (m_eGrenadeLauncherStatus == ALife::eAddonPermanent)
        HudItemData()->set_bone_visible(m_sHud_wpn_launcher_bone, TRUE, TRUE);

    if (m_sHud_wpn_laser_bone.size() && has_laser)
        HudItemData()->set_bone_visible(m_sHud_wpn_laser_bone, IsLaserOn(), TRUE);

    if (m_sHud_wpn_flashlight_bone.size() && has_flashlight)
        HudItemData()->set_bone_visible(m_sHud_wpn_flashlight_bone, IsFlashlightOn(), TRUE);

    for (const shared_str& bone_name : hud_hidden_bones)
        HudItemData()->set_bone_visible(bone_name, FALSE, TRUE);

    callback(GameObject::eOnUpdateHUDAddonsVisibiility)();
}

void CWeapon::UpdateAddonsVisibility()
{
    auto pWeaponVisual = smart_cast<IKinematics*>(Visual());
    VERIFY(pWeaponVisual);

    UpdateHUDAddonsVisibility();

    ///////////////////////////////////////////////////////////////////
    u16 bone_id{};

    for (const auto& sbone : m_sWpn_scope_bones)
    {
        bone_id = pWeaponVisual->LL_BoneID(sbone);

        if (bone_id != BI_NONE)
        {
            if (ScopeAttachable())
            {
                if (IsScopeAttached())
                {
                    if (!pWeaponVisual->LL_GetBoneVisible(bone_id))
                        pWeaponVisual->LL_SetBoneVisible(bone_id, TRUE, TRUE);
                }
                else
                {
                    if (pWeaponVisual->LL_GetBoneVisible(bone_id))
                        pWeaponVisual->LL_SetBoneVisible(bone_id, FALSE, TRUE);
                }
            }

            if (m_eScopeStatus == CSE_ALifeItemWeapon::eAddonDisabled && bone_id != BI_NONE && pWeaponVisual->LL_GetBoneVisible(bone_id))
                pWeaponVisual->LL_SetBoneVisible(bone_id, FALSE, TRUE);
            else if (m_eScopeStatus == CSE_ALifeItemWeapon::eAddonPermanent && bone_id != BI_NONE && !pWeaponVisual->LL_GetBoneVisible(bone_id))
                pWeaponVisual->LL_SetBoneVisible(bone_id, TRUE, TRUE);
        }
    }
    ///////////////////////////////////////////////////////////////////

    bone_id = pWeaponVisual->LL_BoneID(m_sWpn_silencer_bone);

    if (bone_id != BI_NONE)
    {
        if (SilencerAttachable())
        {
            if (IsSilencerAttached())
            {
                if (!pWeaponVisual->LL_GetBoneVisible(bone_id))
                    pWeaponVisual->LL_SetBoneVisible(bone_id, TRUE, TRUE);
            }
            else
            {
                if (pWeaponVisual->LL_GetBoneVisible(bone_id))
                    pWeaponVisual->LL_SetBoneVisible(bone_id, FALSE, TRUE);
            }
        }
    }

    if (m_eSilencerStatus == CSE_ALifeItemWeapon::eAddonDisabled && bone_id != BI_NONE && pWeaponVisual->LL_GetBoneVisible(bone_id))
        pWeaponVisual->LL_SetBoneVisible(bone_id, FALSE, TRUE);
    else if (m_eSilencerStatus == CSE_ALifeItemWeapon::eAddonPermanent && bone_id != BI_NONE && !pWeaponVisual->LL_GetBoneVisible(bone_id))
        pWeaponVisual->LL_SetBoneVisible(bone_id, TRUE, TRUE);

    ///////////////////////////////////////////////////////////////////

    bone_id = pWeaponVisual->LL_BoneID(m_sWpn_launcher_bone);

    if (bone_id != BI_NONE)
    {
        if (GrenadeLauncherAttachable())
        {
            if (IsGrenadeLauncherAttached())
            {
                if (!pWeaponVisual->LL_GetBoneVisible(bone_id))
                    pWeaponVisual->LL_SetBoneVisible(bone_id, TRUE, TRUE);
            }
            else
            {
                if (pWeaponVisual->LL_GetBoneVisible(bone_id))
                    pWeaponVisual->LL_SetBoneVisible(bone_id, FALSE, TRUE);
            }
        }
    }

    if (m_eGrenadeLauncherStatus == CSE_ALifeItemWeapon::eAddonDisabled && bone_id != BI_NONE && pWeaponVisual->LL_GetBoneVisible(bone_id))
        pWeaponVisual->LL_SetBoneVisible(bone_id, FALSE, TRUE);
    else if (m_eGrenadeLauncherStatus == CSE_ALifeItemWeapon::eAddonPermanent && bone_id != BI_NONE && !pWeaponVisual->LL_GetBoneVisible(bone_id))
        pWeaponVisual->LL_SetBoneVisible(bone_id, TRUE, TRUE);

    ///////////////////////////////////////////////////////////////////

    if (m_sWpn_laser_bone.size() && has_laser)
    {
        bone_id = pWeaponVisual->LL_BoneID(m_sWpn_laser_bone);

        if (bone_id != BI_NONE)
        {
            const bool laser_on = IsLaserOn();
            if (pWeaponVisual->LL_GetBoneVisible(bone_id) && !laser_on)
                pWeaponVisual->LL_SetBoneVisible(bone_id, FALSE, TRUE);
            else if (!pWeaponVisual->LL_GetBoneVisible(bone_id) && laser_on)
                pWeaponVisual->LL_SetBoneVisible(bone_id, TRUE, TRUE);
        }
    }

    ///////////////////////////////////////////////////////////////////

    if (m_sWpn_flashlight_bone.size() && has_flashlight)
    {
        bone_id = pWeaponVisual->LL_BoneID(m_sWpn_flashlight_bone);

        if (bone_id != BI_NONE)
        {
            const bool flashlight_on = IsFlashlightOn();
            if (pWeaponVisual->LL_GetBoneVisible(bone_id) && !flashlight_on)
                pWeaponVisual->LL_SetBoneVisible(bone_id, FALSE, TRUE);
            else if (!pWeaponVisual->LL_GetBoneVisible(bone_id) && flashlight_on)
                pWeaponVisual->LL_SetBoneVisible(bone_id, TRUE, TRUE);
        }
    }

    ///////////////////////////////////////////////////////////////////

    for (const auto& bone_name : hidden_bones)
    {
        bone_id = pWeaponVisual->LL_BoneID(bone_name);
        if (bone_id != BI_NONE && pWeaponVisual->LL_GetBoneVisible(bone_id))
            pWeaponVisual->LL_SetBoneVisible(bone_id, FALSE, TRUE);
    }

    ///////////////////////////////////////////////////////////////////

    callback(GameObject::eOnUpdateAddonsVisibiility)();

    pWeaponVisual->CalculateBones_Invalidate();
    pWeaponVisual->CalculateBones();
}

bool CWeapon::Activate(bool now)
{
    VisMask new_mask;
    new_mask.set_all();

    const auto K = smart_cast<IKinematics*>(Visual());
    K->LL_SetBonesVisible(new_mask);

    UpdateAddonsVisibility();
    return inherited::Activate(now);
}

void CWeapon::InitAddons() {}

float CWeapon::CurrentZoomFactor()
{
    if (Is3dssEnabled())
        return Core.Features.test(xrCore::Feature::ogse_wpn_zoom_system) ? 1.0f : m_fIronSightZoomFactor; // no change to main fov zoom when use second vp
    else if (IsScopeAttached())
        return m_fScopeZoomFactor;
    else
        return m_fIronSightZoomFactor;
}

void CWeapon::OnZoomIn()
{
    cant.End();
    m_bZoomMode = true;

    // если в режиме ПГ - не будем давать включать динамический зум
    if (m_bScopeDynamicZoom && !IsGrenadeMode() && !Is3dssEnabled())
        m_fZoomFactor = m_fRTZoomFactor;
    else
        m_fZoomFactor = CurrentZoomFactor();

    if (IsScopeAttached() && !IsGrenadeMode())
    {
        if (!m_bScopeZoomInertionAllow)
            AllowHudInertion(FALSE);
    }
    else if (!m_bZoomInertionAllow)
        AllowHudInertion(FALSE);

    if (smart_cast<CActor*>(H_Parent()))
        g_actor->callback(GameObject::eOnActorWeaponZoomIn)(lua_game_object());

    g_player_hud->updateMovementLayerState();
}

void CWeapon::OnZoomOut()
{
    cant.End();
    m_fZoomFactor = Core.Features.test(xrCore::Feature::ogse_wpn_zoom_system) ? 1.f : g_fov;

    if (m_bZoomMode)
    {
        SprintType = false;
        m_bZoomMode = false;

        if (smart_cast<CActor*>(H_Parent()))
        {
            g_actor->callback(GameObject::eOnActorWeaponZoomOut)(lua_game_object());
        }
    }

    AllowHudInertion(TRUE);

    ResetSubStateTime();

    g_player_hud->updateMovementLayerState();
}

bool CWeapon::UseScopeTexture()
{
    return !Is3dssEnabled() && m_UIScope; // только если есть текстура прицела - для простого создания коллиматоров
}

void CWeapon::SwitchState(u32 S)
{
    SetNextState(S); // Very-very important line of code!!! :)
    if (CHudItem::object().Local() && !CHudItem::object().getDestroy() /* && (S!=NEXT_STATE)*/
        && m_pCurrentInventory)
    {
        // !!! Just single entry for given state !!!
        NET_Packet P;
        CHudItem::object().u_EventGen(P, GE_WPN_STATE_CHANGE, CHudItem::object().ID());
        P.w_u8(u8(S));
        P.w_u8(u8(m_sub_state));
        P.w_u8(u8(m_set_next_ammoType_on_reload & 0xff));
        CHudItem::object().u_EventSend(P, net_flags(TRUE, TRUE, FALSE, TRUE));
    }
}

void CWeapon::OnMagazineEmpty() { VERIFY((u32)iAmmoElapsed == m_magazine.size()); }

void CWeapon::reinit()
{
    CShootingObject::reinit();
    CHudItemObject::reinit();
}

void CWeapon::reload(LPCSTR section)
{
    CShootingObject::reload(section);
    CHudItemObject::reload(section);

    m_can_be_strapped = true;
    m_strapped_mode = false;

    if (pSettings->line_exist(section, "strap_bone0"))
        m_strap_bone0 = pSettings->r_string(section, "strap_bone0");
    else
        m_can_be_strapped = false;

    if (pSettings->line_exist(section, "strap_bone1"))
        m_strap_bone1 = pSettings->r_string(section, "strap_bone1");
    else
        m_can_be_strapped = false;

    if (m_eScopeStatus == ALife::eAddonAttachable)
    {
        m_addon_holder_range_modifier = READ_IF_EXISTS(pSettings, r_float, m_sScopeName, "holder_range_modifier", m_holder_range_modifier);
        m_addon_holder_fov_modifier = READ_IF_EXISTS(pSettings, r_float, m_sScopeName, "holder_fov_modifier", m_holder_fov_modifier);
    }
    else
    {
        m_addon_holder_range_modifier = m_holder_range_modifier;
        m_addon_holder_fov_modifier = m_holder_fov_modifier;
    }

    {
        Fvector pos, ypr;
        pos = pSettings->r_fvector3(section, "position");
        ypr = pSettings->r_fvector3(section, "orientation");
        ypr.mul(PI / 180.f);

        m_Offset.setHPB(ypr.x, ypr.y, ypr.z);
        m_Offset.translate_over(pos);
    }

    m_StrapOffset = m_Offset;
    if (pSettings->line_exist(section, "strap_position") && pSettings->line_exist(section, "strap_orientation"))
    {
        Fvector pos, ypr;
        pos = pSettings->r_fvector3(section, "strap_position");
        ypr = pSettings->r_fvector3(section, "strap_orientation");
        ypr.mul(PI / 180.f);

        m_StrapOffset.setHPB(ypr.x, ypr.y, ypr.z);
        m_StrapOffset.translate_over(pos);
    }
    else
        m_can_be_strapped = false;

    m_ef_main_weapon_type = READ_IF_EXISTS(pSettings, r_u32, section, "ef_main_weapon_type", u32(-1));
    m_ef_weapon_type = READ_IF_EXISTS(pSettings, r_u32, section, "ef_weapon_type", u32(-1));
}

void CWeapon::create_physic_shell()
{
    // xrKrodin: Временный? "фикс" для оружия из ганслингера, валяющегося на земле. По непонятным причинам (много костей или хз от чего ещё) в некоторых случаях при рассчетах
    // физики происходят краши в ode которые исправить невозможно.
    if (is_gunslinger_weapon || IS_OGSR_GA)
    {
        auto vis = smart_cast<IKinematics*>(Visual());
        auto& rootBoneData = vis->LL_GetData(vis->LL_GetBoneRoot());
        m_pPhysicsShell = P_build_SimpleShell(this, rootBoneData.mass, false);
        m_pPhysicsShell->SetMaterial(rootBoneData.game_mtl_idx);
    }
    else
        CPhysicsShellHolder::create_physic_shell();
}

void CWeapon::activate_physic_shell() { CPhysicsShellHolder::activate_physic_shell(); }

void CWeapon::setup_physic_shell() { CPhysicsShellHolder::setup_physic_shell(); }

bool CWeapon::can_kill() const
{
    if (GetAmmoCurrent(true) || m_ammoTypes.empty())
        return (true);

    return (false);
}

CInventoryItem* CWeapon::can_kill(CInventory* inventory) const
{
    if (GetAmmoElapsed() || m_ammoTypes.empty())
        return (const_cast<CWeapon*>(this));

    TIItemContainer::iterator I = inventory->m_all.begin();
    TIItemContainer::iterator E = inventory->m_all.end();
    for (; I != E; ++I)
    {
        CInventoryItem* inventory_item = smart_cast<CInventoryItem*>(*I);
        if (!inventory_item)
            continue;

        xr_vector<shared_str>::const_iterator i = std::find(m_ammoTypes.begin(), m_ammoTypes.end(), inventory_item->object().cNameSect());
        if (i != m_ammoTypes.end())
            return (inventory_item);
    }

    return (0);
}

const CInventoryItem* CWeapon::can_kill(const xr_vector<const CGameObject*>& items) const
{
    if (m_ammoTypes.empty())
        return (this);

    xr_vector<const CGameObject*>::const_iterator I = items.begin();
    xr_vector<const CGameObject*>::const_iterator E = items.end();
    for (; I != E; ++I)
    {
        const CInventoryItem* inventory_item = smart_cast<const CInventoryItem*>(*I);
        if (!inventory_item)
            continue;

        xr_vector<shared_str>::const_iterator i = std::find(m_ammoTypes.begin(), m_ammoTypes.end(), inventory_item->object().cNameSect());
        if (i != m_ammoTypes.end())
            return (inventory_item);
    }

    return (0);
}

bool CWeapon::ready_to_kill() const { return (!IsMisfire() && ((GetState() == eIdle) || (GetState() == eFire) || (GetState() == eFire2)) && GetAmmoElapsed()); }

// Получить индекс текущих координат худа
u8 CWeapon::GetCurrentHudOffsetIdx() const
{
    if (IsZoomed())
    {
        const bool has_gl = GrenadeLauncherAttachable() && IsGrenadeLauncherAttached();
        const bool has_scope = ScopeAttachable() && IsScopeAttached();
        //const bool has_aim_alt = AimAlt && is_second_zoom_offset_enabled;

        if (IsGrenadeMode())
        {
            if (m_bUseScopeGrenadeZoom && has_scope)
                return hud_item_measures::m_hands_offset_type_gl_scope;
            else
                return hud_item_measures::m_hands_offset_type_gl;
        }
        else if (has_gl)
        {
            if (m_bUseScopeZoom && has_scope)
                return hud_item_measures::m_hands_offset_type_gl_normal_scope;
            else
                return hud_item_measures::m_hands_offset_type_aim_gl_normal;
        }
        else
        {
            if (m_bUseScopeZoom && has_scope)
                return hud_item_measures::m_hands_offset_type_aim_scope;
            //else if (has_aim_alt)
            //    return hud_item_measures::m_hands_offset_type_alt_aim;
            else
                return hud_item_measures::m_hands_offset_type_aim;
        }
    }

    //if (LoweredActive && !(g_actor->get_state() & mcSprint))
    //    return hud_item_measures::m_hands_offset_type_lowered;

    return hud_item_measures::m_hands_offset_type_normal;
}

void CWeapon::SetAmmoElapsed(int ammo_count)
{
    iAmmoElapsed = ammo_count;

    u32 uAmmo = u32(iAmmoElapsed);

    if (uAmmo != m_magazine.size())
    {
        if (uAmmo > m_magazine.size())
        {
            CCartridge l_cartridge;
            l_cartridge.Load(*m_ammoTypes[m_ammoType], u8(m_ammoType));
            while (uAmmo > m_magazine.size())
                m_magazine.push_back(l_cartridge);
        }
        else
        {
            while (uAmmo < m_magazine.size())
                m_magazine.pop_back();
        };
    };
}

u32 CWeapon::ef_main_weapon_type() const
{
    VERIFY(m_ef_main_weapon_type != u32(-1));
    return (m_ef_main_weapon_type);
}

u32 CWeapon::ef_weapon_type() const
{
    VERIFY(m_ef_weapon_type != u32(-1));
    return (m_ef_weapon_type);
}

bool CWeapon::IsNecessaryItem(const shared_str& item_sect) { return (std::find(m_ammoTypes.begin(), m_ammoTypes.end(), item_sect) != m_ammoTypes.end()); }

void CWeapon::modify_holder_params(float& range, float& fov) const
{
    if (!IsScopeAttached())
    {
        inherited::modify_holder_params(range, fov);
        return;
    }
    range *= m_addon_holder_range_modifier;
    fov *= m_addon_holder_fov_modifier;
}

void CWeapon::OnDrawUI()
{
    if (IsZoomed() && ZoomHideCrosshair())
    {
        if (UseScopeTexture() && !IsRotatingToZoom())
        {
            m_UIScope->Update();
            m_UIScope->Draw();
        }
    }
}

bool CWeapon::IsHudModeNow() { return (HudItemData() != nullptr); }

bool CWeapon::unlimited_ammo()
{
    if (m_pCurrentInventory)
        return inventory_owner().unlimited_ammo() && m_DefaultCartridge.m_flags.test(CCartridge::cfCanBeUnlimited);
    else
        return false;
};

LPCSTR CWeapon::GetCurrentAmmo_ShortName()
{
    if (m_magazine.empty())
        return ("");
    CCartridge& l_cartridge = m_magazine.back();
    return *(l_cartridge.m_InvShortName);
}

float CWeapon::GetMagazineWeight(const decltype(CWeapon::m_magazine)& mag) const
{
    float res = 0;
    const char* last_type = nullptr;
    float last_ammo_weight = 0;
    for (auto& c : mag)
    {
        // Usually ammos in mag have same type, use this fact to improve performance
        if (last_type != c.m_ammoSect.c_str())
        {
            last_type = c.m_ammoSect.c_str();
            last_ammo_weight = c.Weight();
        }
        res += last_ammo_weight;
    }
    return res;
}

float CWeapon::Weight() const
{
    float res = CInventoryItemObject::Weight();
    if (GrenadeLauncherAttachable() && IsGrenadeLauncherAttached())
        res += pSettings->r_float(GetGrenadeLauncherName(), "inv_weight");
    if (ScopeAttachable() && IsScopeAttached())
        res += pSettings->r_float(GetScopeName(), "inv_weight");
    if (SilencerAttachable() && IsSilencerAttached())
        res += pSettings->r_float(GetSilencerName(), "inv_weight");
    res += GetMagazineWeight(m_magazine);

    return res;
}

u32 CWeapon::Cost() const
{
    u32 res = m_cost;

    if (Core.Features.test(xrCore::Feature::wpn_cost_include_addons))
    {
        if (GrenadeLauncherAttachable() && IsGrenadeLauncherAttached())
            res += pSettings->r_u32(GetGrenadeLauncherName(), "cost");
        if (ScopeAttachable() && IsScopeAttached())
            res += pSettings->r_u32(GetScopeName(), "cost");
        if (SilencerAttachable() && IsSilencerAttached())
            res += pSettings->r_u32(GetSilencerName(), "cost");
    }
    return res;
}

void CWeapon::Hide(bool now)
{
    if (!now)
    {
        lowReady.BeginHide(g_safe_remember != 0);
        cant.Holster();
    }
    else
        HolsterHandling();
    if (now)
    {
        OnStateSwitch(eHidden, GetState());
        SetState(eHidden);
        StopHUDSounds();
    }
    else
        SwitchState(eHiding);

    OnZoomOut();
}

void CWeapon::Show(bool now)
{
    if (now)
    {
        StopCurrentAnimWithoutCallback();
        OnStateSwitch(eIdle, GetState());
        SetState(eIdle);
        StopHUDSounds();
    }
    else
        SwitchState(eShowing);
}

bool CWeapon::show_crosshair() { return psActorFlags.test(AF_CROSSHAIR_DBG) || !(IsZoomed() && ZoomHideCrosshair()); }

bool CWeapon::show_indicators() { return !(IsZoomed() && (UseScopeTexture() || !m_bScopeShowIndicators)); }

float CWeapon::GetConditionToShow() const
{
    return (GetCondition()); // powf(GetCondition(),4.0f));
}

bool CWeapon::ParentIsActor() const
{
    return smart_cast<const CActor*>(H_Parent()) != nullptr;
}

float CWeapon::hit_probability() const
{
    static const bool fixed_hit_probability = READ_IF_EXISTS(pSettings, r_bool, "features", "fixed_hit_probability", false);
    if (fixed_hit_probability)
        return m_hit_probability[g_SingleGameDifficulty];
    else
        return m_hit_probability[egdNovice];
}

bool CWeapon::Is3dssEnabled() const
{
    const auto& zoom_params = shader_exports.get_custom_params("s3ds_param_2");
    return !fis_zero(zoom_params.w) && !IsGrenadeMode() && psActorFlags.test(AF_3D_SCOPES);
}

// Чувствительность мышки с оружием в руках во время прицеливания
float CWeapon::GetControlInertionFactor() const
{
    const float fInertionFactor = inherited::GetControlInertionFactor();

    if (IsZoomed() && Is3dssEnabled() && !IsRotatingToZoom())
    {
        if (m_bScopeDynamicZoom)
        {
            const auto& zoom_params = shader_exports.get_custom_params("s3ds_param_2");
            const float& max_zoom = zoom_params.y;
            const float& current_zoom = zoom_params.w;
            const float res = fInertionFactor + ((m_fScopeInertionFactor - fInertionFactor) * (current_zoom / max_zoom));
            // Msg("--[%s] current inertion: [%g], fInertionFactor: [%g], m_fScopeInertionFactor: [%g], current zoom: [%g], max_zoom: [%g]", __FUNCTION__, res, fInertionFactor,
            // m_fScopeInertionFactor, current_zoom, max_zoom);
            return res;
        }
        else
            return m_fScopeInertionFactor;
    }

    return fInertionFactor;
}

float CWeapon::GetHudFov()
{
    const float last_nw_hf = inherited::GetHudFov();

    if (m_fZoomRotationFactor > 0.0f || (HasPipVisual() && PipVisual().size > 0.f))
    {
        if (IsScopeAttached() && Is3dssEnabled() && m_f3dssHudFov > 0.0f)
        {
            extern int ps_r_3dss_pip;
            extern float ps_r_3dss_pip_scope_size;
            extern float ps_r_3dss_pip_hud_fov;
            extern float ps_r_3dss_pip_z_offset;
            extern float g_3dss_pip_z_shift;
            if (ps_r_3dss_pip)
            {
                const float modelZoom = HasPipVisual() && !IsZoomed() ? CurrentZoomFactor() : GetZoomFactor();
                const float scope_fov = Core.Features.test(xrCore::Feature::ogse_wpn_zoom_system)
                    ? atanf(tanf(g_fov * (0.5f * PI / 180.f)) / modelZoom) / (0.5f * PI / 180.f)
                    : modelZoom * 0.75f;
                const float base_hf_deg = (last_nw_hf <= 1.f) ? (last_nw_hf * g_fov) : last_nw_hf;
                const float scope_hf_deg = (m_f3dssHudFov <= 1.f) ? (m_f3dssHudFov * scope_fov) : m_f3dssHudFov;

                float target_hf_deg = scope_hf_deg;
                float dz_target = PipScope_ZOffset(this); // [PiP okular v3] r_3dss_pip_z_offset albo z_offset z pip_scopes.ltx

                if (ps_r_3dss_pip_hud_fov > 1.f)
                {
                    target_hf_deg = ps_r_3dss_pip_hud_fov;
                    clamp(target_hf_deg, 15.f, 75.f);

                    // Normalize high-zoom scopes (4x/6x pushed far forward in S3DSS configs) back to natural 2x eye-relief
                    const float er = shader_exports.get_custom_params("s3ds_param_1").y;
                    if (er > 4.2f)
                    {
                        const float dz_auto = -(er - 4.2f) * 0.020f;
                        dz_target += dz_auto;
                    }
                    clamp(dz_target, -0.25f, 0.25f);
                }
                else
                {
                    float size_k = ps_r_3dss_pip_scope_size;
                    clamp(size_k, 0.35f, 1.2f);
                    target_hf_deg = 2.f * atanf(tanf(deg2rad(scope_hf_deg) * 0.5f) / size_k) * (180.f / PI);
                    clamp(target_hf_deg, 1.01f, 75.f);
                }

                const float travel = HasPipVisual() ? PipVisual().size : m_fZoomRotationFactor;
                g_3dss_pip_z_shift = dz_target * travel;

                const float res_deg = target_hf_deg + ((base_hf_deg - target_hf_deg) * (1.f - travel));
                return _max(res_deg, 1.01f);
            }
            // В линзе зума
            const float fDiff = last_nw_hf - m_f3dssHudFov;
            return m_f3dssHudFov + (fDiff * (1 - m_fZoomRotationFactor));
        }
        if ((m_eScopeStatus == CSE_ALifeItemWeapon::eAddonDisabled || IsScopeAttached()) && !IsGrenadeMode() && m_fZoomHudFov > 0.0f)
        {
            // В процессе зума
            const float fDiff = last_nw_hf - m_fZoomHudFov;
            return m_fZoomHudFov + (fDiff * (1 - m_fZoomRotationFactor));
        }
    }

    return last_nw_hf;
}

void CWeapon::OnBulletHit()
{
    if (!fis_zero(conditionDecreasePerShotOnHit))
        ChangeCondition(-conditionDecreasePerShotOnHit);
}

// По ef_weapon_type тут проверяем, пулемёт ли это. Это костыль чтоб при смене типа патронов не играла анимация reload_empty, которая выглядит в данном случае неправильно.
bool CWeapon::IsPartlyReloading() const { return (ef_weapon_type() == 10 || m_set_next_ammoType_on_reload == u32(-1)) && GetAmmoElapsed() > 0 && !IsMisfire(); }

void CWeapon::SaveAttachableParams()
{
    const char* sect_name = cNameSect().c_str();
    string_path buff;
    FS.update_path(buff, "$logs$", make_string("_world\\%s.ltx", sect_name).c_str());

    CInifile pHudCfg(buff, FALSE, FALSE, TRUE);

    sprintf_s(buff, "%f,%f,%f", m_Offset.c.x, m_Offset.c.y, m_Offset.c.z);
    pHudCfg.w_string(sect_name, "position", buff);

    Fvector ypr;
    m_Offset.getHPB(ypr.x, ypr.y, ypr.z);
    ypr.mul(180.f / PI);
    sprintf_s(buff, "%f,%f,%f", ypr.x, ypr.y, ypr.z);
    pHudCfg.w_string(sect_name, "orientation", buff);

    if (pSettings->line_exist(sect_name, "strap_position") && pSettings->line_exist(sect_name, "strap_orientation"))
    {
        sprintf_s(buff, "%f,%f,%f", m_StrapOffset.c.x, m_StrapOffset.c.y, m_StrapOffset.c.z);
        pHudCfg.w_string(sect_name, "strap_position", buff);
        m_StrapOffset.getHPB(ypr.x, ypr.y, ypr.z);
        ypr.mul(180.f / PI);
        sprintf_s(buff, "%f,%f,%f", ypr.x, ypr.y, ypr.z);
        pHudCfg.w_string(sect_name, "strap_orientation", buff);
    }

    Msg("--[%s] data saved to [%s]", __FUNCTION__, pHudCfg.fname());
}

void CWeapon::UpdateVisualBullets()
{
    if (!bullet_update)
        return;

    if (bHasBulletsToHide)
    {
        const int AE = GetAmmoElapsed();

        last_hide_bullet = AE >= bullet_cnt ? bullet_cnt : (AE == 0 ? -1 : bullet_cnt - AE - 1);
    }

    HUD_VisualBulletUpdate();
}

void CWeapon::HUD_VisualBulletUpdate(bool force, int force_idx)
{
    if (!GetHUDmode())
        return;

    if (!bHasBulletsToHide)
        return;

    bool hide = true;

    // Msg("Print %d bullets", last_hide_bullet);

    if (last_hide_bullet == bullet_cnt || force)
        hide = false;

    for (auto b = 0; b < bullet_cnt; b++)
    {
        const auto bone_id = HudItemData()->m_model->LL_BoneID(bullets_bones[b]);

        if (bone_id != BI_NONE)
            HudItemData()->set_bone_visible(bullets_bones[b], !hide);

        if (b == last_hide_bullet)
            hide = false;
    }
}

void CWeapon::ParseCurrentItem(CGameFont* F) { F->OutNext("WEAPON IN STRAPPED MODE: [%d]", m_strapped_mode); }

void CWeapon::update_visual_bullet_textures(const bool forced)
{
    if (IsGrenadeMode())
        return;

    if (bullet_textures_in_model.empty())
        return;

    if (!GetHUDmode())
        return;

    const u32 id = m_set_next_ammoType_on_reload != u32(-1) ? m_set_next_ammoType_on_reload : m_ammoType;
    const auto& current_ammo_sect = m_ammoTypes[id];
    const auto bullet_texrure_find_it = bullet_textures_for_ammos.find(current_ammo_sect);
    ASSERT_FMT(bullet_texrure_find_it != bullet_textures_for_ammos.end(), "!!Can't find [%s] in [bullet_textures_for_ammos] of [%s]", current_ammo_sect.c_str(),
               cNameSect().c_str());
    const auto& bullet_texrure_name = bullet_texrure_find_it->second;

    if (!forced && current_bullet_texture == bullet_texrure_name)
        return;

    for (const auto& tex_name : bullet_textures_in_model)
    {
        const auto textures = Device.m_pRender->GetResourceManager()->FindTexture(tex_name.c_str());
        if (textures.empty())
        {
            Msg("!![%s] can't find texture [%s] for [%s]", __FUNCTION__, tex_name.c_str(), cNameSect().c_str());
            continue;
        }

        auto* tex = textures.front();
        tex->Unload();
        tex->Load(bullet_texrure_name.c_str());
        current_bullet_texture = bullet_texrure_name;
        //Msg("--[%s] replaced texture [%s] --> [%s] for [%s]", __FUNCTION__, tex_name.c_str(), current_bullet_texture.c_str(), cNameSect().c_str());
    }
}

void CWeapon::on_a_hud_attach()
{
    inherited::on_a_hud_attach();

    VisMask new_mask;
    new_mask.set_all();

    IKinematics* K = HudItemData()->m_model;
    K->LL_SetBonesVisible(new_mask);
}

void CWeapon::on_b_hud_detach() { inherited::on_b_hud_detach(); }

//////////////////////////////////////////////////////////////////////
// [PiP okular v3/v4] Osobny config lunet dla kazdej broni + skala szkla rosnaca razem z ruchem broni do oka.
// Plik: gamedata\config\pip_scopes.ltx, sekcja = sekcja broni (np. [wpn_lr300_m1]).
// Klucze (kazdy opcjonalny; brak klucza = wartosc z konsoli):
//   lens_scale = 1.0 .. 2.5     jak r_3dss_pip_lens_scale (wszystkie lunety PiP)
//   body       = 0 .. 1         jak r_3dss_pip_eyecup_body (tylko SUSAT)
//   z_offset   = -0.15 .. 0.20  jak r_3dss_pip_z_offset (wszystkie lunety PiP)
// Konsola: r_3dss_pip_cfg 0/1, r_3dss_pip_cfg_save, r_3dss_pip_cfg_reload, r_3dss_pip_cfg_info.
//////////////////////////////////////////////////////////////////////
extern int ps_r_3dss_pip;
extern float ps_r_3dss_pip_lens_scale;
extern float ps_r_3dss_pip_eyecup_body;
extern float ps_r_3dss_pip_z_offset;
extern float ps_r_3dss_pip_lens_ramp;
extern int ps_r_3dss_pip_cfg;

float g_3dss_pip_lens_scale_full{1.f}; // the same scale with the weapon at the eye
float g_3dss_pip_lens_scale_eff{1.f}; // skala szkla w tej klatce (konsola albo config broni, z narastaniem); czyta render
float g_3dss_pip_body_eff{1.f}; // r_3dss_pip_eyecup_body albo body z configu broni; czyta render
std::uint64_t g_pip_lens_weapon_key{}; // last weapon seen by PipScope_UpdateFrame (lens-set signature)
float g_3dss_pip_aim_k{}; // [v4] postep powiekszenia 0..1 wg ruchu broni do oka; czyta render (PiP) i mysz
bool g_3dss_pip_weapon_settled{}; // bron w stanie idle (bez ognia/przeladowania) i HUD nieruchomy; czyta render (opt lens_bounds)
static int g_pip_hud_hold{pipdlssg::kPipHudHoldFrames}; // klatki do "settled" po ruchu HUD / aktora (starts unsettled)
static u32 g_pip_prev_mstate{}; // poprzedni MovingState aktora (wykrywanie zmian pozy)

namespace
{
struct SPipScopeCfg
{
    int blackout{}; // 0 follows the global preset
    float safeCm{pipads::inheritSafeCm};
    float lens{-1.f}; // < 0 = brak w pliku
    float body{-1.f}; // < 0 = brak w pliku
    float z{-100.f}; // < -50 = brak w pliku
};

xr_map<xr_string, SPipScopeCfg> g_pip_cfg;
bool g_pip_cfg_loaded{};

xr_string pip_lower(const char* s) { return pipdlssg::ToLowerAscii<xr_string>(s); }

xr_string pip_trim(const xr_string& s) { return pipdlssg::TrimLtx(s); }

void pip_cfg_path(string_path& fn) { FS.update_path(fn, "$game_config$", "pip_scopes.ltx"); }

void pip_cfg_load()
{
    g_pip_cfg.clear();
    g_pip_cfg_loaded = true;

    string_path fn;
    pip_cfg_path(fn);
    if (!FS.exist(fn))
    {
        Msg("* [PiP cfg] brak %s - wszystkie bronie biora wartosci z konsoli", fn);
        return;
    }

    CInifile ini(fn, TRUE, TRUE, FALSE);
    for (const auto& item : ini.sections_ordered())
    {
        const CInifile::Sect* S = item.second;
        if (!S)
            continue;
        SPipScopeCfg c;
        if (S->line_exist("safe_height_cm"))
        {
            const xr_string value = pip_trim(ini.r_string(item.first, "safe_height_cm"));
            pipads::ParseSafeCm(value.c_str(),c.safeCm);
        }
        if (S->line_exist("ads_blackout"))
        {
            const xr_string value = pip_trim(ini.r_string(item.first, "ads_blackout"));
            c.blackout = pipads::EffectiveProfile(0,pipads::ProfileNumber(value.c_str()));
        }
        if (S->line_exist("lens_scale"))
            c.lens = clampr(ini.r_float(item.first, "lens_scale"), pipdlssg::kLensScaleMin, pipdlssg::kLensScaleMax);
        if (S->line_exist("body"))
            c.body = clampr(ini.r_float(item.first, "body"), pipdlssg::kBodyMin, pipdlssg::kBodyMax);
        if (S->line_exist("z_offset"))
            c.z = clampr(ini.r_float(item.first, "z_offset"), pipdlssg::kZOffsetMin, pipdlssg::kZOffsetMax);
        g_pip_cfg[pip_lower(item.first.c_str())] = c;
    }
    Msg("* [PiP cfg] wczytano %s: %u broni", fn, u32(g_pip_cfg.size()));
}

const SPipScopeCfg* pip_cfg_find(const CWeapon* w, bool optics = true)
{
    if (!w || (optics && !ps_r_3dss_pip_cfg))
        return nullptr;
    if (!g_pip_cfg_loaded)
        pip_cfg_load();
    const auto it = g_pip_cfg.find(pip_lower(w->cNameSect().c_str()));
    return (it == g_pip_cfg.end()) ? nullptr : &it->second;
}

CWeapon* pip_cfg_active_weapon()
{
    if (!g_pGameLevel)
        return nullptr;
    CActor* A = smart_cast<CActor*>(Level().CurrentEntity());
    return A ? smart_cast<CWeapon*>(A->inventory().ActiveItem()) : nullptr;
}

// Zapis wartosci z konsoli do sekcji broni; reszta pliku (komentarze, inne bronie) zostaje bez zmian.
bool pip_cfg_save(const char* sect_name, pipads::ConfigGroup group = pipads::ConfigGroup::Geometry, float value = 0.f)
{
    string_path fn;
    pip_cfg_path(fn);

    xr_vector<xr_string> lines;
    if (FS.exist(fn))
    {
        IReader* R = FS.r_open(fn);
        if (!R) return false;
        {
            string4096 buf;
            while (!R->eof())
            {
                R->r_string(buf, sizeof(buf));
                lines.emplace_back(buf);
            }
            FS.r_close(R);
        }
    }
    if (lines.empty())
    {
        lines.emplace_back("; [PiP okular] osobne ustawienia lunet PiP dla kazdej broni");
        lines.emplace_back("; sekcja = sekcja broni; brak klucza = wartosc z konsoli");
        lines.emplace_back("");
    }

    char v[3][64];
    xr_sprintf(v[0], "lens_scale = %.3f", clampr(ps_r_3dss_pip_lens_scale, 1.f, 2.5f));
    xr_sprintf(v[1], "body = %.3f", clampr(ps_r_3dss_pip_eyecup_body, 0.f, 1.f));
    xr_sprintf(v[2], "z_offset = %.3f", clampr(ps_r_3dss_pip_z_offset, -0.15f, 0.20f));

    xr_vector<xr_string> replacement;
    if (group == pipads::ConfigGroup::Geometry)
    {
        for (const char* l : v) replacement.emplace_back(l);
    }
    else if (group == pipads::ConfigGroup::Blackout && value > 0.f)
    {
        string64 key;
        xr_sprintf(key, "ads_blackout = %d", int(value));
        replacement.emplace_back(key);
    }
    else if (group == pipads::ConfigGroup::SafeHeight && value != pipads::inheritSafeCm)
    {
        string64 key;
        xr_sprintf(key, "safe_height_cm = %.3f", value);
        replacement.emplace_back(key);
    }

    if (!pipads::EditScopeSection(lines,sect_name,group,replacement)) return true;

    IWriter* W = FS.w_open(fn);
    if (!W)
    {
        Msg("! [PiP cfg] nie mozna zapisac %s", fn);
        return false;
    }
    for (const xr_string& l : lines)
        W->w_string(l.c_str());
    FS.w_close(W);
    return true;
}
} // namespace

float pipads::SafeHeight(const CWeapon* weapon)
{
    const auto* cfg = pip_cfg_find(weapon,false);
    return SafeCm(g_safe_height,cfg ? cfg->safeCm : inheritSafeCm);
}

void pipads::SetWeaponSafeHeight(const char* args)
{
    const auto* w = pip_cfg_active_weapon();
    if (!Firearm(w))
    {
        Msg("! [safe] Wez bron do reki i wylacz tryb granatnika");
        return;
    }
    const shared_str name = w->cNameSect();
    const xr_string command = pip_trim(args ? args : "");
    if (!command.empty())
    {
        float cm = inheritSafeCm;
        if (command != "reset" && !ParseSafeCm(command.c_str(),cm))
        {
            Msg("! g_safe_height_weapon -15..10 cm / reset");
            return;
        }
        if (!pip_cfg_save(name.c_str(),ConfigGroup::SafeHeight,cm))
        {
            Msg("! [safe] Blad zapisu wysokosci [%s]",name.c_str());
            return;
        }
        pip_cfg_load();
    }
    const auto* cfg = pip_cfg_find(w,false);
    Msg("* [safe] [%s] %.3f cm (%s), globalnie %.3f cm",name.c_str(),SafeHeight(w),
        cfg && cfg->safeCm != inheritSafeCm ? "bron" : "globalnie",g_safe_height);
}

int pipads::Blackout(const CWeapon* weapon)
{
    const auto* cfg = pip_cfg_find(weapon);
    return EffectiveProfile(g_pip_ads_blackout,cfg ? cfg->blackout : 0);
}

void pipads::SetWeaponBlackout(int level)
{
    CWeapon* w = pip_cfg_active_weapon();
    if (!w)
    {
        Msg("! [PiP] brak broni w rekach");
        return;
    }
    const shared_str name = w->cNameSect();
    if (level >= 0)
    {
        if (!pip_cfg_save(name.c_str(),ConfigGroup::Blackout,float(level)))
        {
            Msg("! [PiP] nie mozna zapisac ads_blackout dla [%s]",name.c_str());
            return;
        }
        pip_cfg_load();
    }
    if (!g_pip_cfg_loaded) pip_cfg_load();
    const auto it = g_pip_cfg.find(pip_lower(name.c_str()));
    Msg("* [PiP] [%s] ads_blackout %d (0 = globalnie), globalny %d, aktywny %d",
        name.c_str(),it == g_pip_cfg.end() ? 0 : it->second.blackout,g_pip_ads_blackout,Blackout(w));
    if (!ps_r_3dss_pip_cfg)
        Msg("* [PiP] r_3dss_pip_cfg 0 pomija ustawienia broni. Wlacz r_3dss_pip_cfg 1");
}

// Co klatke z CActor::UpdateCL: wartosci efektywne dla renderu i narastanie skali po przylozeniu do oka.
void PipScope_UpdateFrame(CWeapon* w, bool zoomed)
{
    extern int ps_r_3dss_pip_opt_lens_bounds;
    // The key feeds only the lens-bounds set signature; leave it alone at cvar 0 so a
    // disabled opt does no per-frame work on the tight path's state. Toggling 0 -> 1
    // only mismatches the first frames (set change -> formula + hold), never a wrong rect.
    if (ps_r_3dss_pip_opt_lens_bounds != 0)
        g_pip_lens_weapon_key = std::uint64_t(std::uintptr_t(w));
    float lens = ps_r_3dss_pip_lens_scale;
    float body = ps_r_3dss_pip_eyecup_body;
    if (const SPipScopeCfg* c = pip_cfg_find(w))
    {
        if (c->lens > 0.f)
            lens = c->lens;
        if (c->body >= 0.f)
            body = c->body;
    }
    clamp(lens, 1.f, 2.5f);
    clamp(body, 0.f, 1.f);

    // [v4] Skala rosnie razem z ruchem broni do oka (od r_3dss_pip_lens_ramp czesci ruchu do konca)
    // i maleje przy opuszczaniu - powiekszenie chowa sie w ruchu broni, nie dzieje sie po jego koncu.
    float t = 0.f;
    if (zoomed && w)
    {
        const float thr = clampr(ps_r_3dss_pip_lens_ramp, 0.f, 0.95f);
        t = clampr((w->GetZRotatingFactor() - thr) / (1.f - thr), 0.f, 1.f);
    }
    const float r = t * t * (3.f - 2.f * t);

    g_3dss_pip_aim_k = r;
    const float model = w && w->HasPipVisual() ? w->PipVisual().size : r;
    g_3dss_pip_lens_scale_full = lens;
    g_3dss_pip_lens_scale_eff = 1.f + (lens - 1.f) * model;
    g_3dss_pip_body_eff = body;
    // Settled = fully aimed on a weapon doing nothing else: firing or reloading kicks the
    // HUD lens by an amount the previous frame's registration cannot predict, so the tight
    // lens bounds in the render pass fall back for those frames. The same goes for actor
    // movement (walk/strafe/jump/fall/land/sprint/climb/lookout, speed >= 0.2 m/s, any change of
    // the crouch/accel/lookout state): those drive HUD bobbing, strafe/jump/lookout offsets
    // and idle-moving animations that start while the weapon is still eIdle. HUD transform
    // motion (inertia, movement/script layers, z shift) is added by PipScope_NoteHudMotion
    // later in the same actor update. After any such motion the weapon stays unsettled for
    // pipdlssg::kPipHudHoldFrames frames.
    const bool aimed_idle = zoomed && w && r >= 0.999f && w->GetState() == CHUDState::eIdle;
    bool motion = !aimed_idle || (w && w->HasPipVisual() && !w->PipSeated());
    if (w)
    {
        if (CActor* a = smart_cast<CActor*>(w->H_Parent()))
        {
            using namespace ACTOR_DEFS;
            constexpr u32 active_mask = mcAnyAction | mcSprint | mcClimb | mcLookout;
            constexpr u32 track_mask = active_mask | mcCrouch | mcAccel;
            const u32 st = a->MovingState();
            motion = motion || (st & active_mask) != 0 || (st & track_mask) != (g_pip_prev_mstate & track_mask);
            if (CCharacterPhysicsSupport* ps = a->character_physics_support())
                if (CPHMovementControl* mc = ps->movement())
                    motion = motion || mc->GetVelocityActual() >= pipdlssg::kPipActorMoveSpeed;
            g_pip_prev_mstate = st;
        }
        else
            motion = true;
    }
    g_pip_hud_hold = pipdlssg::PipHudHoldNext(g_pip_hud_hold, motion);
    g_3dss_pip_weapon_settled = aimed_idle && g_pip_hud_hold == 0;
#ifdef TRACY_ENABLE
    // lens_bounds gate diagnostics; "settled" is before this frame's HUD motion check (pip_gate_hud_motion).
    // Only while the opt is on and zoomed: elsewhere the tight path never runs, so the plots stay flat.
    if (ps_r_3dss_pip_opt_lens_bounds != 0 && zoomed)
    {
        TracyPlot("pip_gate_aimed_idle", aimed_idle ? 1.0 : 0.0);
        TracyPlot("pip_gate_actor_motion", aimed_idle && motion ? 1.0 : 0.0);
        TracyPlot("pip_gate_settled", g_3dss_pip_weapon_settled ? 1.0 : 0.0);
    }
#endif
}

// player_hud::update (same CActor::UpdateCL, after PipScope_UpdateFrame): the HUD transform
// relative to the camera changed this frame, so the previous frame's lens registration is stale.
void PipScope_NoteHudMotion(bool moved)
{
    if (!moved)
        return;
    g_pip_hud_hold = pipdlssg::kPipHudHoldFrames;
    g_3dss_pip_weapon_settled = false;
}

// [v4] PiP (obraz w szkle, powiekszenie, muszla, cien zrenicy) juz od r_3dss_pip_lens_ramp czesci ruchu broni do oka
// i jeszcze w trakcie opuszczania. Przy opuszczaniu bron zeruje juz przyblizenie, wiec FOV lunety jest zapamietany.
// [PiP + GA] FOV of the scope view. Scopes with script-driven dynamic zoom (GA ogsr_3dss.script: the current zoom is in
// s3ds_param_2.w, the engine zoom factor stays 1.0) get a true optical zoom: FOV = base FOV / zoom. The lens shader then
// skips its own digital zoom and parallax (s3ds_pip_params.y = 2). Other scopes keep the engine zoom factor.
bool g_3dss_pip_optical{};
float PipScope_ScopeFov(const CWeapon* w, bool* optical)
{
    if (optical)
        *optical = false;
    if (w->IsScopeDynamicZoom())
    {
        const float zoom = shader_exports.get_custom_params("s3ds_param_2").w;
        if (zoom > 1.0f)
        {
            if (optical)
                *optical = true;
            return pipdlssg::ClampScopeFov(pipdlssg::FovFromOpticalZoom(g_fov, zoom), g_fov);
        }
    }
    const float fov = Core.Features.test(xrCore::Feature::ogse_wpn_zoom_system)
        ? pipdlssg::FovFromOpticalZoom(g_fov, w->GetZoomFactor())
        : w->GetZoomFactor() * 0.75f;
    return pipdlssg::ClampScopeFov(fov, g_fov);
}

void PipScope_UpdateZoom(CWeapon* w, bool& zoomed, float& pip_fov)
{
    static const CWeapon* s_w{};
    static float s_fov{};
    static bool s_optical{};
    if (!w || !w->IsScopeAttached() || !w->Is3dssEnabled())
    {
        s_w = nullptr;
        return;
    }
    const bool rig = pipads::Enabled(w);
    const bool live = rig && w->HasPipVisual() && w->PipVisual().size > .0001f;
    if (rig && (s_w != w || (!live && !w->IsZoomed() && w->GetZRotatingFactor() <= 0.f)))
        s_w = nullptr;

    if (zoomed && pip_fov > 1.f)
    {
        s_w = w;
        s_fov = pip_fov;
        s_optical = g_3dss_pip_optical;
        return;
    }

    const float f = w->GetZRotatingFactor();
    const float ramp = clampr(ps_r_3dss_pip_lens_ramp, 0.f, 0.95f);
    // Warm up the live image before the pupil opens. Do not change the sensitivity ramp.
    if (zoomed || (!live && f <= (rig && g_pip_ads_optics ? _min(.12f,ramp) : ramp)))
        return;

    float fov = 0.f;
    if (w->IsZoomed())
    {
        fov = PipScope_ScopeFov(w, &g_3dss_pip_optical);
        if (rig && fov > 1.f)
        {
            // A partial, interrupted ADS also has a valid image to carry through exit.
            s_w = w;
            s_fov = fov;
            s_optical = g_3dss_pip_optical;
        }
    }
    else if (s_w == w)
    {
        fov = s_fov;
        if (rig) g_3dss_pip_optical = s_optical;
    }

    if (fov > 1.f)
    {
        zoomed = true;
        pip_fov = fov;
    }
}

float PipScope_ZOffset(const CWeapon* w)
{
    if (const SPipScopeCfg* c = pip_cfg_find(w); c && c->z > -50.f)
        return c->z;
    return ps_r_3dss_pip_z_offset;
}

// Komendy konsoli z xrRender_console.cpp: 0 = info, 1 = zapis, 2 = ponowne wczytanie
void PipScopeCfg_Command(int what)
{
    if (what == 2)
    {
        pip_cfg_load();
        return;
    }

    CWeapon* w = pip_cfg_active_weapon();
    if (!w)
    {
        Msg("! [PiP cfg] brak broni w rekach");
        return;
    }
    const shared_str sect_name = w->cNameSect(); // cNameSect() zwraca kopie
    const char* sect = sect_name.c_str();

    if (what == 1)
    {
        if (pip_cfg_save(sect))
        {
            pip_cfg_load();
            Msg("* [PiP cfg] zapisano [%s]: lens_scale %.3f, body %.3f, z_offset %.3f", sect, ps_r_3dss_pip_lens_scale, ps_r_3dss_pip_eyecup_body,
                ps_r_3dss_pip_z_offset);
            if (!ps_r_3dss_pip_cfg)
                Msg("* [PiP cfg] wlacz r_3dss_pip_cfg 1, zeby gra uzywala zapisanych wartosci");
        }
        return;
    }

    if (!g_pip_cfg_loaded)
        pip_cfg_load();
    const auto it = g_pip_cfg.find(pip_lower(sect));
    if (it == g_pip_cfg.end())
        Msg("* [PiP cfg] bron [%s]: brak w pip_scopes.ltx (wartosci z konsoli)", sect);
    else
    {
        const SPipScopeCfg& c = it->second;
        string64 a{"-"}, b{"-"}, z{"-"};
        if (c.lens > 0.f)
            xr_sprintf(a, "%.3f", c.lens);
        if (c.body >= 0.f)
            xr_sprintf(b, "%.3f", c.body);
        if (c.z > -50.f)
            xr_sprintf(z, "%.3f", c.z);
        Msg("* [PiP cfg] bron [%s] w pip_scopes.ltx: lens_scale %s, body %s, z_offset %s", sect, a, b, z);
    }
    Msg("* [PiP cfg] teraz: lens_scale %.3f (powiekszenie %.0f%%), body %.3f, z_offset %.3f, r_3dss_pip_cfg %d", g_3dss_pip_lens_scale_eff,
        g_3dss_pip_aim_k * 100.f, g_3dss_pip_body_eff, PipScope_ZOffset(w), ps_r_3dss_pip_cfg);
}
