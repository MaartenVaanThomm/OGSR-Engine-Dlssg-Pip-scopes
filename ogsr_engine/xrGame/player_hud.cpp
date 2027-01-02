#include "StdAfx.h"
#include "player_hud.h"
#include "../Include/pip_dlssg_math.h"
#include "physic_item.h"
#include "actor.h"
#include "ActorEffector.h"
#include "HudItem.h"
#include "ui_base.h"
#include "level.h"
#include "weapon.h"
#include "HUDManager.h"
#include "ui/UIDialogWnd.h"
#include "ImmersionMotion.h"
#include "PipArmPose.h"
#include "../Include/pip_ads_classic.h"
#include "../Include/pip_ads_lens.h"

player_hud* g_player_hud{};
extern ENGINE_API float psHUD_FOV;

int g_attach_pose_enable{1};
int g_attach_pose_onehand{1};
bool g_attach_pose_active{false};
static pipdlssg::InspectMotion attach_motion;
float g_attach_pose_yaw{-44.f};
float g_attach_pose_pitch{-34.f};
float g_attach_pose_roll{-24.f};
float g_attach_pose_x{0.00f};
float g_attach_pose_y{0.09f};
float g_attach_pose_z{0.26f};
float g_attach_pose_pivot_z{0.38f};
float g_attach_pose_speed{4.0f};
static pipdlssg::InspectStance attach_stance;

static bool CanInspectWeapon(attachable_hud_item* item)
{
    if (!g_attach_pose_enable || !item || !item->m_parent_hud_item)
        return false;
    auto* weapon = smart_cast<CWeapon*>(item->m_parent_hud_item);
    return weapon && !weapon->IsZoomed() && !weapon->IsCanted();
}

// The weapon attachment menu is open, with or without its pose. The world and the movement keys stay live.
bool IsWeaponInspectMenuOpen()
{
    if (!g_pGameLevel || !g_hud || !HUD().GetUI())
        return false;
    auto* dialog = HUD().GetUI()->MainInputReceiver();
    return dialog && dialog->IsShown() && dialog->UseWeaponInspectPose();
}

bool IsWeaponInspectMenuReady()
{
    // A disabled or unavailable pose must never leave the dialog invisible.
    return !g_pGameLevel || !g_player_hud || !CanInspectWeapon(g_player_hud->attached_item(0)) || attach_motion.menuReady();
}

Fvector2 GetHudAttachAnchorScreen(int slot_idx)
{
    Fvector2 invalid{-1.f, -1.f};
    if (!g_player_hud || !g_pGameLevel)
        return invalid;

    attachable_hud_item* hi = g_player_hud->attached_item(0);
    if (!hi || !hi->m_model)
        return invalid;

    IKinematics* K = hi->m_model;
    const Fmatrix& W = hi->m_item_transform;

    // 1. Koniec lufy (fire_point w fire_bone)
    Fvector p_muzzle{};
    if (hi->m_measures.m_prop_flags.test(hud_item_measures::e_fire_point))
    {
        const Fmatrix& fm = K->LL_GetTransform(hi->m_measures.m_fire_bone);
        fm.transform_tiny(p_muzzle, hi->m_measures.m_fire_point_offset);
        W.transform_tiny(p_muzzle);
    }
    else
    {
        p_muzzle.mad(W.c, W.k, 0.35f);
    }

    // 2. Srodek korpusu / komory zamkowej (wpn_body -> fallback shell_bone -> root)
    Fvector p_body{};
    u16 body_bone = K->LL_BoneID("wpn_body");
    if (body_bone == BI_NONE && hi->m_measures.m_prop_flags.test(hud_item_measures::e_shell_point))
        body_bone = hi->m_measures.m_shell_bone;
    if (body_bone == BI_NONE)
        body_bone = K->LL_GetBoneRoot();

    if (body_bone != BI_NONE)
    {
        p_body.set(K->LL_GetTransform(body_bone).c);
        W.transform_tiny(p_body);
    }
    else
    {
        p_body.set(W.c);
    }

    Fvector axis{};
    axis.sub(p_muzzle, p_body);
    if (axis.square_magnitude() < 0.0025f)
    {
        // Fallback dla krotkich modeli z bardzo bliskim wpn_body: uzyj osi forward broni
        axis.mul(W.k, 0.30f);
        p_body.sub(p_muzzle, axis);
    }

    // Punkty 3D na broni:
    //   1 = Tlumik    -> sam koniec lufy
    //   2 = Granatnik -> srodek lufy z lekkim offsetem ku srodkowi broni (0.42 od komory)
    //   3 = Celownik  -> okolice spustu / poczatek kolby (-0.20 za komora)
    Fvector p_rel{};
    if (slot_idx == 1)
        p_rel.set(p_muzzle);
    else if (slot_idx == 2)
        p_rel.mad(p_body, axis, 0.42f);
    else if (slot_idx == 3)
        p_rel.mad(p_body, axis, -0.20f);
    else
        return invalid;

    // Przestrzen kamery (View Space)
    Fvector p_view{};
    Device.mView.transform_dir(p_view, p_rel);
    if (p_view.z < 0.05f)
        return invalid;

    // Dokladna projekcja HUD (taka sama jak w rendererze broni)
    extern ENGINE_API float psHUD_FOV;
    const float hud_fov_deg = (psHUD_FOV <= 1.f) ? (psHUD_FOV * Device.fFOV) : psHUD_FOV;
    Fmatrix hud_proj;
    hud_proj.build_projection(deg2rad(hud_fov_deg), Device.fASPECT, HUD_VIEWPORT_NEAR, 100.f);

    const float ndc_x = (p_view.x * hud_proj._11) / p_view.z;
    const float ndc_y = (p_view.y * hud_proj._22) / p_view.z;

    Fvector2 out{};
    out.x = (ndc_x * 0.5f + 0.5f) * 1024.f;
    out.y = (0.5f - ndc_y * 0.5f) * 768.f;
    return out;
}


// Рассчитать стартовую секунду анимации --#SM+#--
float CalculateMotionStartSeconds(float fStartFromTime, float fMotionLength)
{
    R_ASSERT(fStartFromTime >= -1.0f);

    //if (fStartFromTime >= 0.0f)
    //{ 
    //    // Выставляем время в точных значениях
    //    clamp(fStartFromTime, 0.0f, fMotionLength);
    //    return abs(fStartFromTime);
    //}
    //else
    {   // Выставляем время в процентных значениях (от всей длины анимации)
        return (abs(fStartFromTime) * fMotionLength);
    }
}

player_hud_motion* player_hud_motion_container::find_motion(const shared_str& name)
{
    auto it = m_anims.find(name);
    return it != m_anims.end() ? &it->second : nullptr;
}

void player_hud_motion_container::load(bool has_separated_hands, IKinematicsAnimated* model, IKinematicsAnimated* animatedHudItem, const shared_str& sect)
{
    string512 buff;
    MotionID motion_ID;

    for (const auto& [name, anm] : pSettings->r_section(sect).Data)
    {
        if ((strstr(name.c_str(), "anm_") == name.c_str() || strstr(name.c_str(), "anim_") == name.c_str()) 
            && !strstr(name.c_str(), "_speed_k") && !strstr(name.c_str(), "_start_k") && !strstr(name.c_str(), "_stop_k") && !strstr(name.c_str(), "_effector"))
        {
            player_hud_motion pm;

            if (has_separated_hands)
            {
                if (_GetItemCount(anm.c_str()) == 1)
                {
                    pm.m_base_name = anm;
                    pm.m_additional_name = anm;
                }
                else
                {
                    R_ASSERT2(_GetItemCount(anm.c_str()) == 2, anm.c_str());
                    string512 str_item;
                    _GetItem(anm.c_str(), 0, str_item);
                    pm.m_base_name = str_item;

                    _GetItem(anm.c_str(), 1, str_item);
                    pm.m_additional_name = str_item;
                }
            }
            else
            {
                string512 str_item;
                _GetItem(anm.c_str(), 0, str_item);
                pm.m_base_name = str_item;
                pm.m_additional_name = str_item;
            }

            string128 speed_param;
            xr_strconcat(speed_param, name.c_str(), "_speed_k");
            if (pSettings->line_exist(sect, speed_param))
            {
                const float k = pSettings->r_float(sect, speed_param);
                if (!fsimilar(k, 1.f) && k > 0.001f)
                    pm.params.speed_k = k;
            }

            string128 stop_param;
            xr_strconcat(stop_param, name.c_str(), "_stop_k");
            if (pSettings->line_exist(sect, stop_param))
            {
                const float k = pSettings->r_float(sect, stop_param);
                if (k < 1.f && k > 0.001f)
                    pm.params.stop_k = k;
            }

            string128 start_param;
            xr_strconcat(start_param, name.c_str(), "_start_k");
            if (pSettings->line_exist(sect, start_param))
            {
                const float k = pSettings->r_float(sect, start_param);
                if (k < 1.f && k > 0.001f)
                    pm.params.start_k = k;
            }

            IKinematicsAnimated* final_model{};
            if (model && has_separated_hands)
                final_model = model;
            else if (animatedHudItem && !has_separated_hands)
                final_model = animatedHudItem;

            // and load all motions for it

            for (u32 i = 0; i <= 8; ++i)
            {
                if (i == 0)
                    xr_strcpy(buff, pm.m_base_name.c_str());
                else
                    xr_sprintf(buff, "%s%d", pm.m_base_name.c_str(), i);

                {
                    motion_ID = final_model->ID_Cycle_Safe(buff);

                    if (motion_ID.valid())
                    {
                        auto& Anim = pm.m_animations.emplace_back();
                        Anim.mid = motion_ID;
                        Anim.name = buff;

                        string128 eff_param;
                        Anim.eff_name = READ_IF_EXISTS(pSettings, r_string, sect, xr_strconcat(eff_param, name.c_str(), "_effector"), nullptr);
                    }
                }
            }

            if (pm.m_base_name != pm.m_additional_name)
            {
                // and additiona motions for it

                for (u32 i = 0; i <= 8; ++i)
                {
                    if (i == 0)
                        xr_strcpy(buff, pm.m_additional_name.c_str());
                    else
                        xr_sprintf(buff, "%s%d", pm.m_additional_name.c_str(), i);

                    {
                        motion_ID = animatedHudItem->ID_Cycle_Safe(buff);

                        if (motion_ID.valid())
                        {
                            auto& Anim = pm.m_additional_animations.emplace_back();
                            Anim.mid = motion_ID;
                            Anim.name = buff;

                            /*string128 eff_param;
                            Anim.eff_name = READ_IF_EXISTS(pSettings, r_string, sect, xr_strconcat(eff_param, name.c_str(), "_effector"), nullptr);*/
                        }
                    }
                }

                if (pm.m_additional_animations.empty())
                {
                    MsgDbg("additional motion [%s](%s) not found in section [%s], will use main!", pm.m_additional_name.c_str(), name.c_str(), sect.c_str());

                    pm.m_additional_name = pm.m_base_name;
                }
            }

            if (pm.m_animations.empty())
            {
                if (has_separated_hands)
                {
                    FATAL("[%s] motion [%s](%s) not found in section [%s]", __FUNCTION__, pm.m_base_name.c_str(), name.c_str(), sect.c_str());
                }
                else
                {
                    Msg("! [%s] motion [%s](%s) not found in section [%s]", __FUNCTION__, pm.m_base_name.c_str(), name.c_str(), sect.c_str());
                    continue;
                }
            }

            m_anims.emplace(name, std::move(pm));
        }
    }
}

Fvector& attachable_hud_item::hands_attach_pos() { return m_measures.m_hands_attach[0]; }
Fvector& attachable_hud_item::hands_attach_rot() { return m_measures.m_hands_attach[1]; }
Fvector& attachable_hud_item::hands_offset_pos() { return m_measures.m_hands_offset[hud_item_measures::m_hands_offset_pos][m_parent_hud_item->GetCurrentHudOffsetIdx()]; }

Fvector& attachable_hud_item::hands_offset_rot() { return m_measures.m_hands_offset[hud_item_measures::m_hands_offset_rot][m_parent_hud_item->GetCurrentHudOffsetIdx()]; }

void attachable_hud_item::set_bone_visible(const shared_str& bone_name, BOOL bVisibility, BOOL bSilent)
{
    u16 bone_id;
    BOOL bVisibleNow;
    bone_id = m_model->LL_BoneID(bone_name);
    if (bone_id == BI_NONE)
    {
        if (bSilent)
            return;
        FATAL("model [%s] has no bone [%s]", m_visual_name.c_str(), bone_name.c_str());
    }
    bVisibleNow = m_model->LL_GetBoneVisible(bone_id);
    if (bVisibleNow != bVisibility)
        m_model->LL_SetBoneVisible(bone_id, bVisibility, TRUE);
}

void attachable_hud_item::set_bone_visible(const xr_vector<shared_str>& bone_names, BOOL bVisibility, BOOL bSilent)
{
    for (const auto& bone_name : bone_names)
        set_bone_visible(bone_name, bVisibility, bSilent);
}

BOOL attachable_hud_item::get_bone_visible(const shared_str& bone_name)
{
    u16 bone_id = m_model->LL_BoneID(bone_name);
    return m_model->LL_GetBoneVisible(bone_id);
}

bool attachable_hud_item::has_bone(const shared_str& bone_name)
{
    u16 bone_id = m_model->LL_BoneID(bone_name);
    return (bone_id != BI_NONE);
}

void attachable_hud_item::update(bool bForce)
{
    if (!bForce && m_upd_firedeps_frame == Device.dwFrame)
        return;
    bool is_16x9 = UI()->is_widescreen();

    if (!!m_measures.m_prop_flags.test(hud_item_measures::e_16x9_mode_now) != is_16x9)
        m_measures.load(m_sect_name, m_model);

    Fvector ypr = m_measures.m_item_attach[1];
    ypr.mul(PI / 180.f);
    m_attach_offset.setHPB(ypr.x, ypr.y, ypr.z);
    m_attach_offset.translate_over(m_measures.m_item_attach[0]);

    m_parent->calc_transform(m_attach_place_idx, m_attach_offset, m_item_transform);
    m_parent->sync_item_sway(m_attach_place_idx);
    m_upd_firedeps_frame = Device.dwFrame;

    IKinematicsAnimated* ka = m_model->dcast_PKinematicsAnimated();
    if (ka)
    {
        ka->UpdateTracks();
        ka->dcast_PKinematics()->CalculateBones_Invalidate();
        ka->dcast_PKinematics()->CalculateBones(TRUE);
    }
}

player_hud_motion* attachable_hud_item::find_motion(const shared_str& name)
{ 
    return m_hand_motions.find_motion(name); 
}

void attachable_hud_item::setup_firedeps(firedeps& fd)
{
    update(false);
    // fire point&direction
    if (m_measures.m_prop_flags.test(hud_item_measures::e_fire_point))
    {
        Fmatrix& fire_mat = m_model->LL_GetTransform(m_measures.m_fire_bone);
        fire_mat.transform_tiny(fd.vLastFP, m_measures.m_fire_point_offset);
        m_item_transform.transform_tiny(fd.vLastFP);
        fd.vLastFP.add(Device.vCameraPosition);

        // KRodin придумал костыль. Из-за того, что fire_point расположен сильно впереди ствола, попробуем точку вылета пули считать от позиции fire_point.z == -0.5, т.е. ближе к
        // актору, чтобы нельзя было стрелять сквозь стены.
        if (m_measures.useCopFirePoint)
        {
            fire_mat.transform_tiny(fd.vLastShootPoint, m_measures.m_shoot_point_offset);
            m_item_transform.transform_tiny(fd.vLastShootPoint);
            fd.vLastShootPoint.add(Device.vCameraPosition);
        }
        else //На ТЧ - стволах fire_point живет от стволов отдельной жизнью, поэтому если пытаться там править координаты - всё плывёт, оставим как есть.
            fd.vLastShootPoint = fd.vLastFP;

        fd.vLastFD.set(0.f, 0.f, 1.f);
        m_item_transform.transform_dir(fd.vLastFD);
        if (m_measures.useCopFirePoint)
            m_parent_hud_item->CorrectDirFromWorldToHud(fd.vLastFD);
        VERIFY(_valid(fd.vLastFD));
        VERIFY(_valid(fd.vLastFD));

        fd.m_FireParticlesXForm.identity();
        fd.m_FireParticlesXForm.k.set(fd.vLastFD);
        Fvector::generate_orthonormal_basis_normalized(fd.m_FireParticlesXForm.k, fd.m_FireParticlesXForm.j, fd.m_FireParticlesXForm.i);
        VERIFY(_valid(fd.m_FireParticlesXForm));
    }

    // B1: clean (unswayed) ballistic ray. The pair above follows the visible muzzle for particles,
    // sounds, lights and detector UI; the shot itself, the near-wall ray and the laser fallback use this.
    // The un-sway applies only when m_item_transform actually contains the stored W: the tag travels
    // with the transform (inner pass clears it for raw transforms; script_anim overrides clear it when
    // they replace trans), so the live module state can never counter-sway a stale transform.
    fd.vShotPoint = fd.vLastShootPoint;
    fd.vShotFD = fd.vLastFD;
    fd.bShotClean = false;
    // B4: un-apply the tagged inspect pose Q the same way as sway so ballistic shots ignore the pose
    // while muzzle flash, sound and visible m_item_transform stay posed. Identity tag when absent.
    if ((m_item_swayed || m_item_pose_valid) && m_measures.m_prop_flags.test(hud_item_measures::e_fire_point))
    {
        // Derivation: UpdateWeapon sways trans as T_s = T_c * M, with T_c the post-vanilla
        // pre-collision root. Nearwall C, attach offset A, script/movement blends B and the
        // anchor/offset chain O all multiply on the RIGHT: m_item = T_c * M * C * A * B * O.
        // The cached W = T_c * M * T_c^-1, hence W^-1 * m_item = T_c * C * A * B * O, i.e. exactly
        // the vanilla+nearwall item transform. The 3dss pip_z_shift adds a world-frame translation
        // p to m_transform (.c.mad after the build); it rides through as (R_w - I) * p with p at
        // mm scale, i.e. sub-mm -- accepted, and exactly 0 at full PiP zoom where the sway is 0 (B2).
        {
            const Fmatrix clean_item = pipdlssg::UnapplyWorldTags(m_item_transform, m_item_sway_world, m_item_swayed, m_item_pose_world, m_item_pose_valid);

            Fmatrix& fire_mat = m_model->LL_GetTransform(m_measures.m_fire_bone);
            if (m_measures.useCopFirePoint)
            {
                fire_mat.transform_tiny(fd.vShotPoint, m_measures.m_shoot_point_offset);
                clean_item.transform_tiny(fd.vShotPoint);
                fd.vShotPoint.add(Device.vCameraPosition);
            }
            else
            {
                fire_mat.transform_tiny(fd.vShotPoint, m_measures.m_fire_point_offset);
                clean_item.transform_tiny(fd.vShotPoint);
                fd.vShotPoint.add(Device.vCameraPosition);
            }

            fd.vShotFD.set(0.f, 0.f, 1.f);
            clean_item.transform_dir(fd.vShotFD);
            if (m_measures.useCopFirePoint)
                m_parent_hud_item->CorrectDirFromWorldToHud(fd.vShotFD,pipads::ShotView(m_parent_hud_item));

            if (!_valid(fd.vShotPoint) || !_valid(fd.vShotFD))
            {
                fd.vShotPoint = fd.vLastShootPoint;
                fd.vShotFD = fd.vLastFD;
            }
            else
                fd.bShotClean = true;
        }
    }

    if (m_measures.m_prop_flags.test(hud_item_measures::e_fire_point2))
    {
        Fmatrix& fire_mat = m_model->LL_GetTransform(m_measures.m_fire_bone2);
        fire_mat.transform_tiny(fd.vLastFP2, m_measures.m_fire_point2_offset);
        m_item_transform.transform_tiny(fd.vLastFP2);
        fd.vLastFP2.add(Device.vCameraPosition);
        VERIFY(_valid(fd.vLastFP2));
        VERIFY(_valid(fd.vLastFP2));
    }

    if (m_measures.m_prop_flags.test(hud_item_measures::e_shell_point))
    {
        Fmatrix& fire_mat = m_model->LL_GetTransform(m_measures.m_shell_bone);
        fire_mat.transform_tiny(fd.vLastSP, m_measures.m_shell_point_offset);
        m_item_transform.transform_tiny(fd.vLastSP);
        fd.vLastSP.add(Device.vCameraPosition);
        VERIFY(_valid(fd.vLastSP));
        VERIFY(_valid(fd.vLastSP));
    }
}

bool attachable_hud_item::need_renderable() { return m_parent_hud_item->need_renderable(); }

void attachable_hud_item::render(u32 context_id, IRenderable* root)
{
    ::Render->add_Visual(context_id, root, m_model->dcast_RenderVisual(), m_item_transform);
    debug_draw_firedeps();
    m_parent_hud_item->render_hud_mode(context_id, root);
}

bool attachable_hud_item::render_item_ui_query() { return m_parent_hud_item->render_item_3d_ui_query(); }

void attachable_hud_item::render_item_ui() { m_parent_hud_item->render_item_3d_ui(); }

void hud_item_measures::load(const shared_str& sect_name, IKinematics* K)
{
    bool is_16x9 = UI()->is_widescreen();
    string64 _prefix;
    xr_sprintf(_prefix, "%s", is_16x9 ? "_16x9" : "");
    string128 val_name, val_name2;

    const auto lowered = [&](LPCSTR key, const Fvector& fallback) -> Fvector {
        strconcat(sizeof(val_name), val_name, key, _prefix);
        if (is_16x9 && pSettings->line_exist(sect_name,val_name))
            return pSettings->r_fvector3(sect_name,val_name);
        return pSettings->line_exist(sect_name,key) ? pSettings->r_fvector3(sect_name,key) : fallback;
    };
    loweredPosition = lowered("lowered_hud_offset_pos",Fvector{.13f,0.f,0.f});
    loweredRotation = lowered("lowered_hud_offset_rot",Fvector{.1f,-.8f,.1f});

    strconcat(sizeof(val_name), val_name, "hands_position", _prefix);
    if (is_16x9 && !pSettings->line_exist(sect_name, val_name))
        xr_strcpy(val_name, "hands_position");
    m_hands_attach[0] = READ_IF_EXISTS(pSettings, r_fvector3, sect_name, val_name, Fvector{});

    strconcat(sizeof(val_name), val_name, "hands_orientation", _prefix);
    if (is_16x9 && !pSettings->line_exist(sect_name, val_name))
        xr_strcpy(val_name, "hands_orientation");
    m_hands_attach[1] = READ_IF_EXISTS(pSettings, r_fvector3, sect_name, val_name, Fvector{});

    if (!pSettings->line_exist(sect_name, "item_position") && pSettings->line_exist(sect_name, "position"))
        m_item_attach[0] = pSettings->r_fvector3(sect_name, "position");
    else
        m_item_attach[0] = pSettings->r_fvector3(sect_name, "item_position");

    if (!pSettings->line_exist(sect_name, "item_orientation") && pSettings->line_exist(sect_name, "orientation"))
        m_item_attach[1] = pSettings->r_fvector3(sect_name, "orientation");
    else
        m_item_attach[1] = pSettings->r_fvector3(sect_name, "item_orientation");

    shared_str bone_name;
    if (pSettings->line_exist(sect_name, "use_cop_fire_point"))
        useCopFirePoint = !!pSettings->r_bool(sect_name, "use_cop_fire_point");
    else
        useCopFirePoint = !!pSettings->line_exist(sect_name, "item_visual");

    if (!useCopFirePoint) // shoc configs
    {
        m_prop_flags.set(e_fire_point, pSettings->line_exist(sect_name, "fire_bone") && pSettings->line_exist(sect_name, "fire_point"));
        if (m_prop_flags.test(e_fire_point))
        {
            bone_name = pSettings->r_string(sect_name, "fire_bone");
            m_fire_bone = K->LL_BoneID(bone_name);
            ASSERT_FMT(m_fire_bone != BI_NONE, "!![%s] bone [%s] not found in weapon [%s]", __FUNCTION__, bone_name.c_str(), sect_name.c_str());
            m_fire_point_offset = pSettings->r_fvector3(sect_name, "fire_point");
        }
        else
            m_fire_point_offset.set(0.f, 0.f, 0.f);

        m_prop_flags.set(e_fire_point2, pSettings->line_exist(sect_name, "fire_bone") && pSettings->line_exist(sect_name, "fire_point2"));
        if (m_prop_flags.test(e_fire_point2))
        {
            bone_name = pSettings->r_string(sect_name, "fire_bone");
            m_fire_bone2 = K->LL_BoneID(bone_name);
            ASSERT_FMT(m_fire_bone2 != BI_NONE, "!![%s] bone [%s] not found in weapon [%s]", __FUNCTION__, bone_name.c_str(), sect_name.c_str());
            m_fire_point2_offset = pSettings->r_fvector3(sect_name, "fire_point2");
        }
        else if (m_prop_flags.test(e_fire_point))
        {
            m_prop_flags.set(e_fire_point2, true);
            bone_name = pSettings->r_string(sect_name, "fire_bone");
            m_fire_bone2 = K->LL_BoneID(bone_name);
            ASSERT_FMT(m_fire_bone2 != BI_NONE, "!![%s] bone [%s] not found in weapon [%s]", __FUNCTION__, bone_name.c_str(), sect_name.c_str());
            m_fire_point2_offset.set(m_fire_point_offset);
        }
        else
            m_fire_point2_offset.set(0.f, 0.f, 0.f);

        m_prop_flags.set(e_shell_point, pSettings->line_exist(sect_name, "fire_bone") && pSettings->line_exist(sect_name, "shell_point"));
        if (m_prop_flags.test(e_shell_point))
        {
            bone_name = pSettings->r_string(sect_name, "fire_bone");
            m_shell_bone = K->LL_BoneID(bone_name);
            ASSERT_FMT(m_shell_bone != BI_NONE, "!![%s] bone [%s] not found in weapon [%s]", __FUNCTION__, bone_name.c_str(), sect_name.c_str());
            m_shell_point_offset = pSettings->r_fvector3(sect_name, "shell_point");
        }
        else
            m_shell_point_offset.set(0.f, 0.f, 0.f);
    }
    else // cop configs
    {
        m_prop_flags.set(e_fire_point, pSettings->line_exist(sect_name, "fire_bone"));
        if (m_prop_flags.test(e_fire_point))
        {
            bone_name = pSettings->r_string(sect_name, "fire_bone");
            m_fire_bone = K->LL_BoneID(bone_name);
            ASSERT_FMT(m_fire_bone != BI_NONE, "!![%s] bone [%s] not found in weapon [%s]", __FUNCTION__, bone_name.c_str(), sect_name.c_str());
            m_fire_point_offset = pSettings->r_fvector3(sect_name, "fire_point");
            m_shoot_point_offset = READ_IF_EXISTS(pSettings, r_fvector3, sect_name, "shoot_point", (Fvector{m_fire_point_offset.x, m_fire_point_offset.y, -0.5f}));
        }
        else
            m_fire_point_offset.set(0.f, 0.f, 0.f);

        m_prop_flags.set(e_fire_point2, pSettings->line_exist(sect_name, "fire_bone2"));
        if (m_prop_flags.test(e_fire_point2))
        {
            bone_name = pSettings->r_string(sect_name, "fire_bone2");
            m_fire_bone2 = K->LL_BoneID(bone_name);
            ASSERT_FMT(m_fire_bone2 != BI_NONE, "!![%s] bone [%s] not found in weapon [%s]", __FUNCTION__, bone_name.c_str(), sect_name.c_str());
            m_fire_point2_offset = pSettings->r_fvector3(sect_name, "fire_point2");
        }
        else
            m_fire_point2_offset.set(0.f, 0.f, 0.f);

        m_prop_flags.set(e_shell_point, pSettings->line_exist(sect_name, "shell_bone"));
        if (m_prop_flags.test(e_shell_point))
        {
            bone_name = pSettings->r_string(sect_name, "shell_bone");
            m_shell_bone = K->LL_BoneID(bone_name);
            ASSERT_FMT(m_shell_bone != BI_NONE, "!![%s] bone [%s] not found in weapon [%s]", __FUNCTION__, bone_name.c_str(), sect_name.c_str());
            m_shell_point_offset = pSettings->r_fvector3(sect_name, "shell_point");
        }
        else
            m_shell_point_offset.set(0.f, 0.f, 0.f);
    }

    strconcat(sizeof(val_name), val_name, "aim_hud_offset_pos", _prefix);
    if (is_16x9 && !pSettings->line_exist(sect_name, val_name))
        xr_strcpy(val_name, "aim_hud_offset_pos");
    if (!pSettings->line_exist(sect_name, val_name) && pSettings->line_exist(sect_name, "zoom_offset"))
        m_hands_offset[m_hands_offset_pos][m_hands_offset_type_aim] = pSettings->r_fvector3(sect_name, "zoom_offset");
    else
        m_hands_offset[m_hands_offset_pos][m_hands_offset_type_aim] = READ_IF_EXISTS(pSettings, r_fvector3, sect_name, val_name, Fvector{});

    strconcat(sizeof(val_name), val_name, "aim_hud_offset_rot", _prefix);
    if (is_16x9 && !pSettings->line_exist(sect_name, val_name))
        xr_strcpy(val_name, "aim_hud_offset_rot");
    if (!pSettings->line_exist(sect_name, val_name) && pSettings->line_exist(sect_name, "zoom_rotate_x") && pSettings->line_exist(sect_name, "zoom_rotate_y"))
        m_hands_offset[m_hands_offset_rot][m_hands_offset_type_aim] =
            Fvector().set(pSettings->r_float(sect_name, "zoom_rotate_x"), pSettings->r_float(sect_name, "zoom_rotate_y"), 0.f);
    else
        m_hands_offset[m_hands_offset_rot][m_hands_offset_type_aim] = READ_IF_EXISTS(pSettings, r_fvector3, sect_name, val_name, Fvector{});

    strconcat(sizeof(val_name), val_name, "gl_hud_offset_pos", _prefix);
    if (is_16x9 && !pSettings->line_exist(sect_name, val_name))
        xr_strcpy(val_name, "gl_hud_offset_pos");
    if (!pSettings->line_exist(sect_name, val_name) && pSettings->line_exist(sect_name, "grenade_zoom_offset"))
        m_hands_offset[m_hands_offset_pos][m_hands_offset_type_gl] = pSettings->r_fvector3(sect_name, "grenade_zoom_offset");
    else
        m_hands_offset[m_hands_offset_pos][m_hands_offset_type_gl] = READ_IF_EXISTS(pSettings, r_fvector3, sect_name, val_name, Fvector{});

    strconcat(sizeof(val_name), val_name, "gl_hud_offset_rot", _prefix);
    if (is_16x9 && !pSettings->line_exist(sect_name, val_name))
        xr_strcpy(val_name, "gl_hud_offset_rot");
    if (!pSettings->line_exist(sect_name, val_name) && pSettings->line_exist(sect_name, "grenade_zoom_rotate_x") && pSettings->line_exist(sect_name, "grenade_zoom_rotate_y"))
        m_hands_offset[m_hands_offset_rot][m_hands_offset_type_gl] =
            Fvector().set(pSettings->r_float(sect_name, "grenade_zoom_rotate_x"), pSettings->r_float(sect_name, "grenade_zoom_rotate_y"), 0.f);
    else
        m_hands_offset[m_hands_offset_rot][m_hands_offset_type_gl] = READ_IF_EXISTS(pSettings, r_fvector3, sect_name, val_name, Fvector{});

    //ОГСР-специфичные параметры
    xr_strconcat(val_name, "scope_zoom_offset", _prefix);
    if (is_16x9 && !pSettings->line_exist(sect_name, val_name))
        xr_strcpy(val_name, "scope_zoom_offset");
    if (pSettings->line_exist(sect_name, val_name))
        m_hands_offset[m_hands_offset_pos][m_hands_offset_type_aim_scope] = pSettings->r_fvector3(sect_name, val_name);

    xr_strconcat(val_name, "scope_zoom_rotate_x", _prefix);
    xr_strconcat(val_name2, "scope_zoom_rotate_y", _prefix);
    if (is_16x9 && (!pSettings->line_exist(sect_name, val_name) || !pSettings->line_exist(sect_name, val_name2)))
    {
        xr_strcpy(val_name, "scope_zoom_rotate_x");
        xr_strcpy(val_name2, "scope_zoom_rotate_y");
    }
    if (pSettings->line_exist(sect_name, val_name) && pSettings->line_exist(sect_name, val_name2))
        m_hands_offset[m_hands_offset_rot][m_hands_offset_type_aim_scope] = Fvector{pSettings->r_float(sect_name, val_name), pSettings->r_float(sect_name, val_name2)};
    //
    xr_strconcat(val_name, "scope_grenade_zoom_offset", _prefix);
    if (is_16x9 && !pSettings->line_exist(sect_name, val_name))
        xr_strcpy(val_name, "scope_grenade_zoom_offset");
    if (pSettings->line_exist(sect_name, val_name))
        m_hands_offset[m_hands_offset_pos][m_hands_offset_type_gl_scope] = pSettings->r_fvector3(sect_name, val_name);

    xr_strconcat(val_name, "scope_grenade_zoom_rotate_x", _prefix);
    xr_strconcat(val_name2, "scope_grenade_zoom_rotate_y", _prefix);
    if (is_16x9 && (!pSettings->line_exist(sect_name, val_name) || !pSettings->line_exist(sect_name, val_name2)))
    {
        xr_strcpy(val_name, "scope_grenade_zoom_rotate_x");
        xr_strcpy(val_name2, "scope_grenade_zoom_rotate_y");
    }
    if (pSettings->line_exist(sect_name, val_name) && pSettings->line_exist(sect_name, val_name2))
        m_hands_offset[m_hands_offset_rot][m_hands_offset_type_gl_scope] = Fvector{pSettings->r_float(sect_name, val_name), pSettings->r_float(sect_name, val_name2)};
    //
    xr_strconcat(val_name, "grenade_normal_zoom_offset", _prefix);
    if (is_16x9 && !pSettings->line_exist(sect_name, val_name))
        xr_strcpy(val_name, "grenade_normal_zoom_offset");
    if (pSettings->line_exist(sect_name, val_name))
        m_hands_offset[m_hands_offset_pos][m_hands_offset_type_aim_gl_normal] = pSettings->r_fvector3(sect_name, val_name);
    else
        m_hands_offset[m_hands_offset_pos][m_hands_offset_type_aim_gl_normal] = m_hands_offset[m_hands_offset_pos][m_hands_offset_type_aim];

    xr_strconcat(val_name, "grenade_normal_zoom_rotate_x", _prefix);
    xr_strconcat(val_name2, "grenade_normal_zoom_rotate_y", _prefix);
    if (is_16x9 && (!pSettings->line_exist(sect_name, val_name) || !pSettings->line_exist(sect_name, val_name2)))
    {
        xr_strcpy(val_name, "grenade_normal_zoom_rotate_x");
        xr_strcpy(val_name2, "grenade_normal_zoom_rotate_y");
    }
    if (pSettings->line_exist(sect_name, val_name) && pSettings->line_exist(sect_name, val_name2))
        m_hands_offset[m_hands_offset_rot][m_hands_offset_type_aim_gl_normal] = Fvector{pSettings->r_float(sect_name, val_name), pSettings->r_float(sect_name, val_name2)};
    else
        m_hands_offset[m_hands_offset_rot][m_hands_offset_type_aim_gl_normal] = m_hands_offset[m_hands_offset_rot][m_hands_offset_type_aim];
    //
    xr_strconcat(val_name, "scope_grenade_normal_zoom_offset", _prefix);
    if (is_16x9 && !pSettings->line_exist(sect_name, val_name))
        xr_strcpy(val_name, "scope_grenade_normal_zoom_offset");
    if (pSettings->line_exist(sect_name, val_name))
        m_hands_offset[m_hands_offset_pos][m_hands_offset_type_gl_normal_scope] = pSettings->r_fvector3(sect_name, val_name);

    xr_strconcat(val_name, "scope_grenade_normal_zoom_rotate_x", _prefix);
    xr_strconcat(val_name2, "scope_grenade_normal_zoom_rotate_y", _prefix);
    if (is_16x9 && (!pSettings->line_exist(sect_name, val_name) || !pSettings->line_exist(sect_name, val_name2)))
    {
        xr_strcpy(val_name, "scope_grenade_normal_zoom_rotate_x");
        xr_strcpy(val_name2, "scope_grenade_normal_zoom_rotate_y");
    }
    if (pSettings->line_exist(sect_name, val_name) && pSettings->line_exist(sect_name, val_name2))
        m_hands_offset[m_hands_offset_rot][m_hands_offset_type_gl_normal_scope] = Fvector{pSettings->r_float(sect_name, val_name), pSettings->r_float(sect_name, val_name2)};
    //

    if (useCopFirePoint) // cop configs
    {
        R_ASSERT2(pSettings->line_exist(sect_name, "fire_point") == pSettings->line_exist(sect_name, "fire_bone"), sect_name.c_str());
        R_ASSERT2(pSettings->line_exist(sect_name, "fire_point2") == pSettings->line_exist(sect_name, "fire_bone2"), sect_name.c_str());
        R_ASSERT2(pSettings->line_exist(sect_name, "shell_point") == pSettings->line_exist(sect_name, "shell_bone"), sect_name.c_str());
    }

    m_prop_flags.set(e_16x9_mode_now, is_16x9);
}

attachable_hud_item::~attachable_hud_item()
{
    IRenderVisual* v = m_model->dcast_RenderVisual();
    ::Render->model_Delete(v);
    m_model = nullptr;
}

void attachable_hud_item::load(const shared_str& sect_name)
{
    m_sect_name = sect_name;

    // Visual
    if (pSettings->line_exist(sect_name, "visual"))
    {
        m_visual_name = pSettings->r_string(sect_name, "visual");
        m_has_separated_hands = false;
    }
    else
    {
        m_visual_name = pSettings->r_string(sect_name, "item_visual");
        m_has_separated_hands = true;
    }

    ::Render->shader_option_hud_loading(true);
    m_model = smart_cast<IKinematics*>(::Render->model_Create(m_visual_name.c_str()));
    m_model->dcast_RenderVisual()->MarkAsHot(false);
    ::Render->shader_option_hud_loading(false);

    m_attach_place_idx = READ_IF_EXISTS(pSettings, r_u16, sect_name, "attach_place_idx", 0);
    m_measures.load(sect_name, m_model);

    IKinematicsAnimated* animatedHudItem = smart_cast<IKinematicsAnimated*>(m_model);
    m_hand_motions.load(m_has_separated_hands, m_parent->Model(), animatedHudItem, sect_name);
}

u32 attachable_hud_item::anim_play(const shared_str& anm_name_b, BOOL bMixIn, const CMotionDef*& md, bool randomAnim, float speed)
{
    R_ASSERT(strstr(anm_name_b.c_str(), "anm_") == anm_name_b.c_str() || strstr(anm_name_b.c_str(), "anim_") == anm_name_b.c_str());
    string256 anim_name_r;
    bool is_16x9 = UI()->is_widescreen();
    xr_sprintf(anim_name_r, "%s%s", anm_name_b.c_str(), ((m_attach_place_idx == 1) && is_16x9) ? "_16x9" : "");

    player_hud_motion* anm = m_hand_motions.find_motion(anim_name_r);
    ASSERT_FMT(anm, "model [%s] has no motion alias defined [%s]", m_visual_name.c_str(), anim_name_r);
    ASSERT_FMT(anm->m_animations.size(), "model [%s] has no motion defined in motion_alias [%s]", m_visual_name.c_str(), anim_name_r);

    u8 rnd_idx = 0;

    if (randomAnim)
        rnd_idx = (u8)Random.randI(anm->m_animations.size());

    const motion_descr& M = anm->m_animations[rnd_idx];

    if (speed == 1.f)
        speed = anm->params.speed_k;

    IKinematicsAnimated* ka = m_model->dcast_PKinematicsAnimated();
    u32 ret = g_player_hud->anim_play(m_attach_place_idx, anm->params, M, bMixIn, md, speed, m_has_separated_hands, ka);

    if (ka)
    {
        MotionID M2;

        if (anm->m_base_name != anm->m_additional_name)
        {
            u8 rnd_idx2 = 0;

            if (randomAnim)
                rnd_idx2 = (u8)Random.randI(anm->m_additional_animations.size());

            motion_descr& additional = anm->m_additional_animations[rnd_idx2];

            if (bDebug)
                Msg("playing item animation [%s]", additional.name.c_str());

            M2 = ka->ID_Cycle_Safe(additional.name);
        }
        else
        {
            shared_str item_anm_name = M.name;

            if (bDebug)
                Msg("playing item animation [%s]", item_anm_name.c_str());

            M2 = ka->ID_Cycle_Safe(item_anm_name);
        }
        
        if (!M2.valid())
            M2 = ka->ID_Cycle_Safe("idle");
        
        R_ASSERT3(M2.valid(), "model has no motion [idle] ", m_visual_name.c_str());

        if (m_has_separated_hands)
        {
            u16 root_id = m_model->LL_GetBoneRoot();
            CBoneInstance& root_binst = m_model->LL_GetBoneInstance(root_id);
            root_binst.set_callback_overwrite(TRUE);
            root_binst.mTransform.identity();
        }

        u16 pc = ka->partitions().count();
        for (u16 pid = 0; pid < pc; ++pid)
        {
            CBlend* B = ka->PlayCycle(pid, M2, bMixIn);
            R_ASSERT(B);
            B->speed *= speed;
            B->timeCurrent = CalculateMotionStartSeconds(anm->params.start_k, B->timeTotal);
        }

        m_model->CalculateBones_Invalidate();
    }

    R_ASSERT2(m_parent_hud_item, "parent hud item is NULL");
    CPhysicItem& parent_object = m_parent_hud_item->object();

    if (parent_object.H_Parent() == Level().CurrentControlEntity())
    {
        CActor* current_actor = smart_cast<CActor*>(Level().CurrentControlEntity());
        VERIFY(current_actor);

        string_path ce_path, anm_name;
        xr_strconcat(anm_name, "camera_effects\\weapon\\", M.eff_name ? M.eff_name : M.name.c_str(), ".anm");
        if (FS.exist(ce_path, "$game_anims$", anm_name))
        {
            current_actor->Cameras().RemoveCamEffector(eCEWeaponAction);

            CAnimatorCamEffector* e = xr_new<CAnimatorCamEffector>();
            e->SetType(eCEWeaponAction);
            e->SetHudAffect(false);
            e->SetCyclic(false);
            e->Start(anm_name);
            current_actor->Cameras().AddCamEffector(e);
        }
    }
    // StopAtEnd already holds the last key. For static canted grips only,
    // suppress the idle timer that would restart it every two samples.
    if (ret && md && md->marks.empty() && m_has_separated_hands &&
        m_parent_hud_item->GetState() == CHUDState::eIdle)
    {
        const auto* gun = smart_cast<CWeapon*>(m_parent_hud_item);
        if (gun && gun->CantedGrip())
        {
            const auto* rootMotion = m_parent->Model()->LL_GetRootMotion(M.mid);
            if (rootMotion && pipads::StaticCantGrip(anm_name_b.c_str(),M.name.c_str(),rootMotion->get_count()))
                return 0;
        }
    }
    return ret;
}

player_hud::player_hud()
{
    m_transform.identity();
    m_transform_2.identity();
    m_transform_sway[0].identity();
    m_transform_sway[1].identity();
    m_transform_pose[0].identity();
    m_transform_pose[1].identity();

    script_anim_part = u8(-1);
    script_anim_offset_factor = 0.f;
    m_item_pos.identity();
    script_override_arms = false;
    script_override_item = false;

    if (pSettings->section_exist("hud_movement_layers"))
    {
        m_movement_layers.reserve(move_anms_end);

        for (int i = 0; i < move_anms_end; i++)
        {
            movement_layer* anm = xr_new<movement_layer>();

            char temp[20];
            string512 tmp;
            strconcat(sizeof(temp), temp, "movement_layer_", std::to_string(i).c_str());
            R_ASSERT2(pSettings->line_exist("hud_movement_layers", temp), make_string("Missing definition for [hud_movement_layers] %s", temp));
            LPCSTR layer_def = pSettings->r_string("hud_movement_layers", temp);
            R_ASSERT2(_GetItemCount(layer_def) > 0, make_string("Wrong definition for [hud_movement_layers] %s", temp));

            _GetItem(layer_def, 0, tmp);
            anm->Load(tmp);
            _GetItem(layer_def, 1, tmp);
            anm->anm->Speed() = (atof(tmp) ? atof(tmp) : 1.f);
            _GetItem(layer_def, 2, tmp);
            anm->m_power = (atof(tmp) ? atof(tmp) : 1.f);
            m_movement_layers.push_back(anm);
        }
    }
}

void player_hud::CantArm::Apply(IKinematics* bones) const
{
    const auto arm = pipads::ReadArm(bones,false,anchor);
    pipads::SolveArm(*bones,arm,anchor,mounted,mounted,Fvector{},0.f,false,0.f,weight);
}

void player_hud::ReapplyCantArm(IKinematics* bones)
{
    // PlayCycle may invalidate the pose after the final HUD pass. Re-solve
    // against the freshly evaluated bones, never the previous frame's wrist.
    const auto* arm = static_cast<const CantArm*>(bones->GetUpdateCallbackParam());
    if (arm && arm->frame == Device.dwFrame) arm->Apply(bones);
}

void player_hud::ClearCantArm()
{
    if (!m_model || m_cant_arm.frame == u32(-1)) return;
    auto* bones = m_model->dcast_PKinematics();
    if (bones->GetUpdateCallback() == ReapplyCantArm && bones->GetUpdateCallbackParam() == &m_cant_arm)
        bones->Callback(nullptr,nullptr);
    m_cant_arm.frame = u32(-1);
}

player_hud::~player_hud()
{
    ClearCantArm();
    if (m_model)
    {
        IRenderVisual* v = m_model->dcast_RenderVisual();
        ::Render->model_Delete(v);
        m_model = nullptr;
    }
    if (m_model_2)
    {
        IRenderVisual* v2 = m_model_2->dcast_RenderVisual();
        ::Render->model_Delete(v2);
        m_model_2 = nullptr;
    }

    auto it = m_pool.begin();
    auto it_e = m_pool.end();
    for (; it != it_e; ++it)
    {
        attachable_hud_item* a = *it;
        xr_delete(a);
    }
    m_pool.clear();

    delete_data(m_script_layers);
    delete_data(m_movement_layers);
}

void player_hud::load(const shared_str& player_hud_sect, bool force)
{
    if (!force && player_hud_sect == m_sect_name)
        return;

    if (script_override_arms) return;

    ClearCantArm();
    const bool b_reload = m_model != nullptr || m_model_2 != nullptr;
    if (m_model)
    {
        IRenderVisual* v = m_model->dcast_RenderVisual();
        ::Render->model_Delete(v);
        m_model = nullptr;
    }
    if (m_model_2)
    {
        IRenderVisual* v = m_model_2->dcast_RenderVisual();
        ::Render->model_Delete(v);
        m_model_2 = nullptr;
    }

    if (!pSettings->line_exist(player_hud_sect, "visual"))
        return;

    m_sect_name = player_hud_sect;
    const char* model_name = pSettings->r_string(player_hud_sect, "visual");

    ::Render->shader_option_hud_loading(true);
    m_model = smart_cast<IKinematicsAnimated*>(::Render->model_Create(model_name));
    const char* model_name_2 = READ_IF_EXISTS(pSettings, r_string, player_hud_sect, "visual_2", model_name);
    m_model_2 = smart_cast<IKinematicsAnimated*>(::Render->model_Create(model_name_2));
    ::Render->shader_option_hud_loading(false);

    u16 l_arm = m_model->dcast_PKinematics()->LL_BoneID("l_clavicle");
    ASSERT_FMT(l_arm != BI_NONE, "[%s]: bone [%s] not found in sect [%s] visual [%s]", __FUNCTION__, "l_clavicle", m_sect_name.c_str(), model_name);
    u16 r_arm = m_model_2->dcast_PKinematics()->LL_BoneID("r_clavicle");
    ASSERT_FMT(r_arm != BI_NONE, "[%s]: bone [%s] not found in sect [%s] visual [%s]", __FUNCTION__, "r_clavicle", m_sect_name.c_str(), model_name_2);

    u16 r_finger0 = m_model->dcast_PKinematics()->LL_BoneID("r_finger0");
    ASSERT_FMT(r_finger0 != BI_NONE, "[%s]: bone [%s] not found in sect [%s] visual [%s]", __FUNCTION__, "r_finger0", m_sect_name.c_str(), model_name);
    u16 r_finger01 = m_model->dcast_PKinematics()->LL_BoneID("r_finger01");
    ASSERT_FMT(r_finger01 != BI_NONE, "[%s]: bone [%s] not found in sect [%s] visual [%s]", __FUNCTION__, "r_finger01", m_sect_name.c_str(), model_name);
    u16 r_finger02 = m_model->dcast_PKinematics()->LL_BoneID("r_finger02");
    ASSERT_FMT(r_finger02 != BI_NONE, "[%s]: bone [%s] not found in sect [%s] visual [%s]", __FUNCTION__, "r_finger02", m_sect_name.c_str(), model_name);

    m_model->dcast_PKinematics()->LL_GetBoneInstance(r_finger0).set_callback(bctCustom, Thumb0Callback, this);
    m_model->dcast_PKinematics()->LL_GetBoneInstance(r_finger01).set_callback(bctCustom, Thumb01Callback, this);
    m_model->dcast_PKinematics()->LL_GetBoneInstance(r_finger02).set_callback(bctCustom, Thumb02Callback, this);

    // hides the unused arm meshes
    m_model->dcast_PKinematics()->LL_SetBoneVisible(l_arm, FALSE, TRUE);
    m_model_2->dcast_PKinematics()->LL_SetBoneVisible(r_arm, FALSE, TRUE);

    m_ancors.clear();
    for (const auto& [key, _bone] : pSettings->r_section(player_hud_sect).Data)
    {
        if (strstr(key.c_str(), "ancor_") == key.c_str())
        {
            m_ancors.push_back(m_model->dcast_PKinematics()->LL_BoneID(_bone));
        }
    }

    //	Msg("hands visual changed to[%s] [%s] [%s]", model_name.c_str(), b_reload?"R":"", m_attached_items[0]?"Y":"");

    if (!b_reload)
    {
        m_model->PlayCycle("hand_idle_doun");
        m_model_2->PlayCycle("hand_idle_doun");
    }
    else
    {
        if (m_attached_items[1])
            m_attached_items[1]->m_parent_hud_item->on_a_hud_attach();

        if (m_attached_items[0])
            m_attached_items[0]->m_parent_hud_item->on_a_hud_attach();
    }
    m_model->dcast_PKinematics()->CalculateBones_Invalidate();
    m_model->dcast_PKinematics()->CalculateBones(TRUE);
    m_model_2->dcast_PKinematics()->CalculateBones_Invalidate();
    m_model_2->dcast_PKinematics()->CalculateBones(TRUE);

    m_model->dcast_RenderVisual()->MarkAsHot(true);
    m_model_2->dcast_RenderVisual()->MarkAsHot(true);
}

bool player_hud::render_item_ui_query()
{
    bool res = false;
    if (m_attached_items[0])
        res |= m_attached_items[0]->render_item_ui_query();

    if (m_attached_items[1])
        res |= m_attached_items[1]->render_item_ui_query();

    return res;
}

void player_hud::render_item_ui()
{
    IUIRender::ePointType bk = UI()->m_currentPointType;
    UI()->m_currentPointType = IUIRender::pttLIT;
    UIRender->CacheSetCullMode(IUIRender::cmNONE);

    if (m_attached_items[0])
        m_attached_items[0]->render_item_ui();

    if (m_attached_items[1])
        m_attached_items[1]->render_item_ui();

    UIRender->CacheSetCullMode(IUIRender::cmCCW);
    UI()->m_currentPointType = bk;
}

void player_hud::render_hud(u32 context_id, IRenderable* root)
{
    //if (!m_attached_items[0] && !m_attached_items[1])
    //    return;

	bool b_r0 = ((m_attached_items[0] && m_attached_items[0]->need_renderable()) || script_anim_part == 0 || script_anim_part == 2);
    bool b_r1 = ((m_attached_items[1] && m_attached_items[1]->need_renderable()) || script_anim_part == 1 || script_anim_part == 2);

    if (!b_r0 && !b_r1)
        return;

    bool b_has_hands =
        (m_attached_items[0] && m_attached_items[0]->m_has_separated_hands) || (m_attached_items[1] && m_attached_items[1]->m_has_separated_hands) || script_anim_item_model;

    if (b_has_hands || script_anim_part != u8(-1))
    {
        ::Render->add_Visual(context_id, root, m_model->dcast_RenderVisual(), m_transform);

        ::Render->add_Visual(context_id, root, m_model_2->dcast_RenderVisual(), m_transform_2);
    }

    if (!script_override_item) // можно скрывать предметы в руках во время скриптовой анимаии, но выглядит кривовато
    {
        if (m_attached_items[0])
            m_attached_items[0]->render(context_id, root);

        if (m_attached_items[1])
            m_attached_items[1]->render(context_id, root);
    }

    if (b_has_hands)
    {
        if (script_anim_item_model)
        {
            ::Render->add_Visual(context_id, root, script_anim_item_model->dcast_RenderVisual(), m_item_pos);
        }
    }
}

#include "../xr_3da/motion.h"

u32 player_hud::motion_length(const shared_str& anim_name, const shared_str& hud_name, const CMotionDef*& md, float speed)
{
    attachable_hud_item* pi = create_hud_item(hud_name);
    player_hud_motion* pm = pi->find_motion(anim_name);
    if (!pm)
        return 100; // ms TEMPORARY
    ASSERT_FMT(pm, "hudItem model [%s] has no motion with alias [%s]", hud_name.c_str(), anim_name.c_str());
    return motion_length(pm->params, pm->m_animations[0], md, pi->m_has_separated_hands ? m_model : smart_cast<IKinematicsAnimated*>(pi->m_model), speed == 1.f ? pm->params.speed_k : speed);
}

u32 player_hud::motion_length(const motion_params& P, const motion_descr& M, const CMotionDef*& md, IKinematicsAnimated* itemModel, float speed)
{
    IKinematicsAnimated* model = itemModel;

    // Msg("~~[%s] model->LL_GetMotionDef [%s] [%s], hasHands = [%u]", __FUNCTION__, M.name.c_str(), model->dcast_RenderVisual()->getDebugName().c_str(), hasHands);

    md = model->LL_GetMotionDef(M.mid);
    VERIFY(md);
    if (md->flags & esmStopAtEnd)
    {
        CMotion* motion = model->LL_GetRootMotion(M.mid);

        auto fStartFromTime = CalculateMotionStartSeconds(P.start_k, motion->GetLength());

        if (speed >= 0.0f)
            return iFloor(0.5f + 1000.f * (motion->GetLength() - fStartFromTime) / (md->Speed() * speed) * P.stop_k);
        else
            return iFloor(0.5f + 1000.f * (fStartFromTime) / (md->Speed() * abs(speed)) * P.stop_k);
    }
    return 0;
}

// Keep the grip separation and barrel roll on distinct pivots. A lowered
// rifle inherits these axes in its own local frame.
static Fmatrix HipRotation(float yaw, float pitch, float roll)
{
    const Fvector grip{.06f,-.08f,.24f}, bore{.095f,-.055f,.36f};
    Fmatrix turn, part;
    Fvector point;
    turn.rotateX(pitch);
    part.rotateY(yaw);
    turn.mulA_43(part);
    turn.transform_dir(point,grip);
    turn.c.sub(grip,point);
    part.rotateZ(roll);
    part.transform_dir(point,bore);
    part.c.sub(bore,point);
    turn.mulB_43(part);
    return turn;
}

static Fmatrix BodyFollow(const Fmatrix& camera, float heading, float pitch, float safe)
{
    // HUD uses the clean control basis. Follow the visible eye instead.
    float h{}, p{};
    camera.k.getHP(h,p);
    Fmatrix clean, chest, inv, follow;
    clean.setHPB(h,p,0.f);
    chest.setHPB(h+safe*std::remainder(heading-h,float(PI_MUL_2)),p+safe*(pitch-p),0.f);
    inv.invert(clean);
    follow.mul_43(inv,chest);
    return follow;
}

static Fmatrix LoweredPose(const Fmatrix& camera, const hud_item_measures& measures,
                          const pipads::Carry& carry, float safe, float w)
{
    const auto& rot = measures.loweredRotation;
    Fmatrix local, part;
    local.rotateX(rot.x);
    part.rotateY(rot.y);
    local.mulA_43(part);
    part.rotateZ(rot.z);
    local.mulA_43(part);
    Fquaternion start, target, rotation;
    start.identity();
    target.set(local).normalize();
    rotation.slerp(start,target,w).normalize();
    local.rotation(rotation);
    local.c.mul(measures.loweredPosition,w);

    local.mulA_43(BodyFollow(camera,carry.safeHeading,carry.pitch,safe));
    return local;
}

// Only HUDs with a separate aimed grip move the weapon anchor during cant.
// Use the same phase as the rigid transform. Do not retime shots or reloads.
static void SyncCantGrip(IKinematicsAnimated& model, u16 part, const player_hud_motion& aim,
                         const pipads::Cant& cant)
{
    const u32 count = model.LL_PartBlendsCount(part);
    if (count < 2) return;
    CBlend* incoming = nullptr;
    CBlend* outgoing = nullptr;
    for (u32 i = 0; i < count; ++i)
    {
        auto* clip = model.LL_PartBlend(part,i);
        if (!clip || clip->channel != 0) continue;
        const bool aimed = std::any_of(aim.m_animations.begin(),aim.m_animations.end(),
            [clip](const motion_descr& m) {
                return m.mid == clip->motionID;
            });
        if (!aimed && clip->stop_at_end) return;
        if (clip->blend_state() == CBlend::eAccrue && aimed == cant.active)
            incoming = clip;
        else if (clip->blend_state() == CBlend::eFalloff && aimed != cant.active)
            outgoing = clip;
    }
    if (!incoming || !outgoing) return;
    // Rapid reversals can leave an older copy of the same idle in the stack.
    for (u32 i = 0; i < count; ++i)
    {
        auto* clip = model.LL_PartBlend(part,i);
        if (clip && clip != outgoing && clip->channel == 0 && clip->blend_state() == CBlend::eFalloff)
            clip->blendAmount = 0.f;
    }
    cant.GripWeights(incoming->blendAmount,outgoing->blendAmount,outgoing->blendFalloff);
}

// Gun bone at the first or the last key of a hand clip, in the space of the hands model.
static pipads::GripPose ClipGrip(IKinematicsAnimated& model, const MotionID& id, u16 bone, bool last)
{
    auto* bones = model.dcast_PKinematics();
    Fmatrix pose;
    pose.identity();
    for (u16 b = bone; b != BI_NONE; b = bones->LL_GetData(b).GetParentID())
    {
        const CMotion& motion = *model.LL_GetMotion(id,b);
        const u32 key = last ? motion.get_count()-1 : 0;
        const auto& r = motion._keysR[motion.test_flag(flRKeyAbsent) ? 0 : key];
        Fquaternion q;
        q.x = float(r.x)*KEY_QuantI;
        q.y = float(r.y)*KEY_QuantI;
        q.z = float(r.z)*KEY_QuantI;
        q.w = float(r.w)*KEY_QuantI;
        Fvector t = motion._initT;
        if (motion.test_flag(flTKeyPresent))
        {
            Fvector k;
            if (motion.test_flag(flTKey16IsBit))
                k.set(motion._keysT16[key].x1,motion._keysT16[key].y1,motion._keysT16[key].z1);
            else
                k.set(motion._keysT8[key].x1,motion._keysT8[key].y1,motion._keysT8[key].z1);
            t.add(k.mul(motion._sizeT));
        }
        Fmatrix local;
        local.mk_xform(q,t);
        pose.mulA_43(local);
    }
    return pipads::GripFrom(pose);
}

void player_hud::UpdateAimedGrip(bool scriptFree)
{
    using pipads::GripReturn;
    auto& grip = m_aimed_grip;
    auto* att = m_attached_items[0];
    auto* gun = att ? smart_cast<CWeapon*>(att->m_parent_hud_item) : nullptr;
    // The clips of the pistols already match the rig.
    if (!gun || !scriptFree || !att->m_has_separated_hands || m_ancors.empty() || gun->IsGrenadeMode() ||
        gun->BaseSlot() != SECOND_WEAPON_SLOT || (!gun->HasPipVisual() && !grip.path.Active()))
    {
        grip.path.Reset();
        grip.fix = {};
        return;
    }
    player_hud_motion* end = gun->IsGrenadeLauncherAttached() ? att->find_motion("anm_idle_aim_end_w_gl") : nullptr;
    if (!end) end = att->find_motion("anm_idle_aim_end");
    if (!end) end = att->find_motion("anm_idle_aim_end_0"); // double barrels name their clips by shells
    const u16 bone = m_ancors[0];
    auto* bones = m_model->dcast_PKinematics();
    if (!end || end->m_animations.empty() || bone >= bones->LL_BoneCount())
    {
        grip.path.Reset();
        grip.fix = {};
        return;
    }
    const MotionID& id = end->m_animations[0].mid;
    if (grip.owner != att || grip.clip != id.val)
    {
        grip.owner = att;
        grip.clip = id.val;
        grip.aimed = ClipGrip(*m_model,id,bone,false);
        grip.rest = ClipGrip(*m_model,id,bone,true);
        for (auto& k : grip.known) k = {};
    }

    GripReturn::Input in;
    in.item = gun->ID();
    in.aiming = gun->IsZoomed() && gun->HasPipVisual();
    in.lowered = gun->PipLowered();
    if (!gun->IsCanted() && gun->cant.phase <= 0.f)
    {
        const u32 state = gun->GetState();
        if (state == CHUDState::eIdle)
            in.clip = GripReturn::Clip::Rest;
        else if (state == CWeapon::eFire)
            in.clip = GripReturn::Clip::Shot;
    }
    in.live = pipads::GripFrom(bones->LL_GetTransform(bone));
    in.aimed = grip.aimed;
    in.rest = grip.rest;
    if (in.clip == GripReturn::Clip::Shot)
    {
        // Every clip starts in one of the two grips. The right hand and the gun are in part 2.
        float all = 0.f, hip = 0.f;
        for (u32 i = 0, count = m_model->LL_PartBlendsCount(2); i < count; ++i)
        {
            const auto* blend = m_model->LL_PartBlend(2,i);
            if (!blend || blend->blendAmount <= 0.f) continue;
            auto* k = std::find_if(std::begin(grip.known),std::end(grip.known),
                [blend](const auto& v) { return v.clip == blend->motionID.val; });
            if (k == std::end(grip.known))
            {
                k = &grip.known[grip.next++%std::size(grip.known)];
                const auto pose = ClipGrip(*m_model,blend->motionID,bone,false);
                *k = {blend->motionID.val, pipads::GripDistance(pose,in.rest) < pipads::GripDistance(pose,in.aimed)};
            }
            all += blend->blendAmount;
            if (k->hip) hip += blend->blendAmount;
        }
        in.hip = all > 0.f ? hip/all : 1.f;
    }
    in.dt = Device.Paused() ? 0.f : Device.fTimeDelta;
    grip.fix = grip.path.Step(in);
}

void player_hud::update(const Fmatrix& cam_trans)
{
    //Костыли для правильной работы системы коллизии худа. Это всё плохо и надо будет как-то переделать в будущем. Здесь два апдейта худа подряд делаются для того, чтобы менеджер
    //коллизи мог получить координаты ствола в обычном режиме, из которых уже будет делаться рейтрейс. skip_updated_frame тоже к этому относится.
    static bool need_update_collision{};
    need_update_collision = !need_update_collision;
    bool need_update_collision_local = need_update_collision;
    if (need_update_collision)
    {
        ClearCantArm();
        this->update(cam_trans);
    }

    Fmatrix trans = cam_trans;
    Fmatrix trans_b = cam_trans;
    
    auto attach_pos = [this](size_t part) {
        if (m_attached_items[part])
            return m_attached_items[part]->hands_attach_pos();
        else if (m_attached_items[!part])
            return m_attached_items[!part]->hands_attach_pos();
        else
            return Fvector{};
    };
    auto attach_rot = [this](size_t part) {
        if (m_attached_items[part])
            return m_attached_items[part]->hands_attach_rot();
        else if (m_attached_items[!part])
            return m_attached_items[!part]->hands_attach_rot();
        else
            return Fvector{};
    };

    Fvector m1pos = attach_pos(0);
    Fvector m1rot = attach_rot(0);

    Fvector m2pos = attach_pos(1);
    Fvector m2rot = attach_rot(1);

    Fmatrix trans_2 = trans;

    if (m_attached_items[0])
        m_attached_items[0]->m_parent_hud_item->UpdateHudAdditional(trans, need_update_collision_local);

    if (m_attached_items[1])
    {
        m_attached_items[1]->m_parent_hud_item->UpdateHudAdditional(trans_2, need_update_collision_local);
        if (!m_attached_items[0])
            trans = trans_2;
    }
    else
        trans_2 = trans;

    // B1: tag each slot transform with the exact sway it was built from. Only the outer pass
    // (need_update_collision_local) runs UpdateWeapon, so only it can set the tag; the inner
    // pass builds raw transforms and clears it. The query below reflects this very pass: in the
    // outer pass UpdateWeapon just ran for the slot (or cleared it on opt-out/suppression).
    if (need_update_collision_local)
    {
        for (u16 i = 0; i < 2; ++i)
        {
            m_transform_swayed[i] = false;
            if (m_attached_items[i] &&
                CImmersionMotion::Get().GetSwayWorld(m_attached_items[i]->m_parent_hud_item, m_transform_sway[i]))
                m_transform_swayed[i] = true;
        }
    }
    else
    {
        m_transform_swayed[0] = false;
        m_transform_swayed[1] = false;
        m_transform_pose_valid[0] = false;
        m_transform_pose_valid[1] = false;
    }

    // B1: with a single attached item the other primary matrix is built from the same trans,
    // so it carries the same sway: left-only puts slot-1 sway into m_transform (trans = trans_2),
    // right-only puts slot-0 sway into m_transform_2 (trans_2 = trans).
    if (!m_attached_items[0] && m_attached_items[1])
    {
        m_transform_sway[0].set(m_transform_sway[1]);
        m_transform_swayed[0] = m_transform_swayed[1];
        m_transform_pose[0].set(m_transform_pose[1]);
        m_transform_pose_valid[0] = m_transform_pose_valid[1];
    }
    else if (m_attached_items[0] && !m_attached_items[1])
    {
        m_transform_sway[1].set(m_transform_sway[0]);
        m_transform_swayed[1] = m_transform_swayed[0];
        m_transform_pose[1].set(m_transform_pose[0]);
        m_transform_pose_valid[1] = m_transform_pose_valid[0];
    }

    {
        // override hand offset for single hand animation
        if (script_anim_part == 2 || (script_anim_part && !m_attached_items[0] && !m_attached_items[1]))
        {
            m1pos = script_anim_offset[0];
            m2pos = script_anim_offset[0];
            m1rot = script_anim_offset[1];
            m2rot = script_anim_offset[1];

            trans = trans_b;
            trans_2 = trans_b;
            // B1: the sway is discarded with trans, so the tags no longer describe m_transform/_2
            m_transform_swayed[0] = false;
            m_transform_swayed[1] = false;
            m_transform_pose_valid[0] = false;
            m_transform_pose_valid[1] = false;
        }
        else if (script_anim_offset_factor != 0.f)
        {
            Fvector& hand_pos = script_anim_part == 0 ? m1pos : m2pos;
            Fvector& hand_rot = script_anim_part == 0 ? m1rot : m2rot;

            hand_pos.lerp(script_anim_part == 0 ? m1pos : m2pos, script_anim_offset[0], script_anim_offset_factor);
            hand_rot.lerp(script_anim_part == 0 ? m1rot : m2rot, script_anim_offset[1], script_anim_offset_factor);

            if (script_anim_part == 0)
            {
                trans_b.inertion(trans, script_anim_offset_factor);
                trans = trans_b;
                // B1: blended with the raw trans_b, so this is no longer exactly the tagged sway;
                // the shot uses the visible pair while blending.
                m_transform_swayed[0] = false;
                m_transform_pose_valid[0] = false;
            }
            else
            {
                trans_b.inertion(trans_2, script_anim_offset_factor);
                trans_2 = trans_b;
                // B1: blended with the raw trans_b, so this is no longer exactly the tagged sway;
                // the shot uses the visible pair while blending.
                m_transform_swayed[1] = false;
                m_transform_pose_valid[1] = false;
            }
        }
    }

    // override hand offset for single hand animation
    m1rot.mul(PI / 180.f);
    m_attach_offset.setHPB(m1rot.x, m1rot.y, m1rot.z);
    m_attach_offset.translate_over(m1pos);

    m2rot.mul(PI / 180.f);
    m_attach_offset_2.setHPB(m2rot.x, m2rot.y, m2rot.z);
    m_attach_offset_2.translate_over(m2pos);

    auto* att = m_attached_items[0];
    auto* gun = att ? smart_cast<CWeapon*>(att->m_parent_hud_item) : nullptr;
    pipads::Sample sample{};
    const bool adsEnabled = pipads::Enabled(gun);
    const bool hasPose = gun && pipads::Read(att->m_parent_hud_item,sample);
    const bool scriptFree = script_anim_part == u8(-1) && !script_anim_item_model && script_anim_offset_factor <= .001f;
    const bool classic = hasPose && sample.classic && scriptFree;
    float safe = 0.f, vanillaSprint = 0.f, transition = 0.f;
    if (need_update_collision_local)
    {
        // Advance the menu motion first: a weapon on its way back to safe follows it.
        const bool want_pose = IsWeaponInspectMenuOpen() && CanInspectWeapon(m_attached_items[0]);
        g_attach_pose_active = want_pose;

        attach_motion.advance(want_pose, Device.fTimeDelta, clampr(g_attach_pose_speed, 1.f, 25.f));
    }
    if (need_update_collision_local && gun)
    {
        auto& low = gun->lowReady;
        auto& carry = low.carry;
        // The menu is attached to the weapon on screen. Raise it while the menu is open and
        // keep the player's choice, so that the weapon goes back down afterwards.
        low.Menu(IsWeaponInspectMenuOpen(),attach_motion.closing(),attach_motion.lowering(),attach_motion.caught());
        if (scriptFree && (low.stowing || gun->IsHiding()))
        {
            // The authored hide animation takes the item out of frame.
            // Keep the starting pose underneath it, without a raise impulse.
            safe = low.phase;
            vanillaSprint = safe*carry.sprint;
        }
        else if (gun->IsHidden() || gun->IsHiding() || (gun->IsShowing() && !low.requested))
            low.Holster(g_safe_remember != 0);
        else if (!scriptFree)
            low.Holster(true);
        else if (low.Active() || carry.remaining > 0.f || carry.lowered)
        {
            const float dt = Device.Paused() ? 0.f : Device.fTimeDelta;
            const float ads = pipads::Ease(gun->HasPipVisual() ? gun->PipVisual().size : gun->GetZRotatingFactor());
            const float available = (1.f-ads)*(1.f-gun->cant.Blend());
            safe = low.Step(gun->IsShowing() || gun->CanLower(),dt,gun->lowReadyTime)*available;
            float eyeH{}, eyeP{};
            Device.vCameraDirection.getHP(eyeH,eyeP);
            carry.Step(low.Wanted(),gun->SprintPoseWeight(),eyeH,eyeP,dt,g_safe_turn_cushion);
            vanillaSprint = safe*carry.sprint;
            if (carry.remaining > 0.f && classic)
                transition = (1.f-carry.sprint)*sample.handling.hip;
        }
        else if (carry.following)
            carry.Rest();
    }
    const float movementScale = classic ? 1.f-sample.handling.Total()*(1.f-vanillaSprint) : 1.f;

    if (need_update_collision_local)
    {
        // S9: while ImmersionMotion owns the ADS sway, the vanilla bobbing stays out of ADS with it
        CHudItem* bob_item = m_attached_items[0] ? m_attached_items[0]->m_parent_hud_item : nullptr;
        if (bob_item && bob_item->HudBobbingAllowed() && !(CImmersionMotion::IsEnabled() && bob_item->IsZoomed()))
        {
            // m_bobbing привазан к айтему только что б получить zoom factor. Зумится может только основной предмет в руках потому можно считать только по нему
            bob_item->m_bobbing->Update(m_attach_offset, m_attach_offset_2, movementScale);
        }
    }

    if (need_update_collision_local)
        attach_stance.Step(attach_motion,safe,Device.fTimeDelta);
    const float poseFade = gun ? attach_stance.weight*pipdlssg::InspectPoseFade(gun->GetZRotatingFactor(),
        gun->HasPipVisual() ? gun->PipVisual().size : 0.f,gun->cant.Blend()) : 1.f;

    if ((attach_motion.opening || attach_motion.phase < 1.f) && poseFade > 0.f)
    {
        const auto& pose = attach_motion.pose;
        const float t = pose.turn * poseFade;
        Fmatrix M_pose, tmp;
        M_pose.rotateZ(deg2rad(g_attach_pose_roll * t));
        tmp.rotateX(deg2rad(g_attach_pose_pitch * t));
        M_pose.mulA_43(tmp);
        tmp.rotateY(deg2rad(g_attach_pose_yaw * t));
        M_pose.mulA_43(tmp);

        const Fvector pivot{0.10f, -0.10f, g_attach_pose_pivot_z};
        Fvector pos_off{g_attach_pose_x * pose.reach, g_attach_pose_y * pose.height, g_attach_pose_z * pose.reach};
        pos_off.mul(poseFade);
        Fvector rP;
        M_pose.transform_dir(rP, pivot);
        M_pose.c.set(pivot).add(pos_off).sub(rP);

        m_transform_pose[0] = pipdlssg::ConjugateByTransform(trans, M_pose);
        m_transform_pose_valid[0] = true;
        trans.mulB_43(M_pose);

        if (g_attach_pose_onehand && !m_attached_items[1])
        {
            // Plynne zejscie lewej reki z loza broni w dol poza kadr (bron trzymana jedna reka jak w Crysis 2)
            const float pr = pose.release * poseFade;
            const float ph = pose.handHeight * poseFade;
            Fmatrix M_lhand, ltmp;
            M_lhand.rotateZ(deg2rad(16.f * pr));
            ltmp.rotateX(deg2rad(32.f * pr));
            M_lhand.mulA_43(ltmp);
            M_lhand.c.set(-0.18f * pr, -0.44f * pr + g_attach_pose_y * ph, -0.14f * pr);
            m_transform_pose[1] = pipdlssg::ConjugateByTransform(trans_2, M_lhand);
            m_transform_pose_valid[1] = true;
            trans_2.mulB_43(M_lhand);
        }
        else
        {
            m_transform_pose[1] = pipdlssg::ConjugateByTransform(trans_2, M_pose);
            m_transform_pose_valid[1] = true;
            trans_2.mulB_43(M_pose);
        }
    }
    else
    {
        m_transform_pose_valid[0] = false;
        m_transform_pose_valid[1] = false;
    }

    m_transform.mul(trans, m_attach_offset);
    m_transform_2.mul(trans_2, m_attach_offset_2);

    extern int ps_r_3dss_pip;
    extern float g_3dss_pip_z_shift;
    if (ps_r_3dss_pip && !fis_zero(g_3dss_pip_z_shift))
    {
        const Fvector& forward = classic ? cam_trans.k : Device.vCameraDirection;
        m_transform.c.mad(forward, g_3dss_pip_z_shift);
        m_transform_2.c.mad(forward, g_3dss_pip_z_shift);
    }

    bool hasHands = (m_attached_items[0] && m_attached_items[0]->m_has_separated_hands) || (m_attached_items[1] && m_attached_items[1]->m_has_separated_hands);
    if (hasHands || script_anim_item_model)
    {
        m_model->UpdateTracks();
        m_model_2->UpdateTracks();
        const bool changingGrip = gun && att->m_has_separated_hands && scriptFree && !gun->IsZoomed() &&
            !gun->IsGrenadeMode() && gun->GetState() == CHUDState::eIdle &&
            (gun->IsCanted() ? gun->cant.phase < 1.f : gun->cant.phase > 0.f);
        if (gun && scriptFree && !gun->IsZoomed() && gun->GetState() == CHUDState::eIdle &&
            (changingGrip || m_cant_grip == att))
        {
            const bool gl = gun->IsGrenadeLauncherAttached();
            if (att->find_motion(gl ? "anm_idle_aim_start_w_gl" : "anm_idle_aim_start"))
            {
                auto* aim = att->find_motion(gl ? "anm_idle_aim_w_gl" : "anm_idle_aim");
                const char* variant = gun->IsMisfire() ? (gl ? "anm_idle_aim_jammed_w_gl" : "anm_idle_aim_jammed") :
                    gun->GetAmmoElapsed() == 0 ? (gl ? "anm_idle_aim_empty_w_gl" : "anm_idle_aim_empty") : nullptr;
                if (variant)
                    if (auto* alt = att->find_motion(variant)) aim = alt;
                if (aim)
                {
                    SyncCantGrip(*m_model,2,*aim,gun->cant);
                    if (!m_attached_items[1])
                    {
                        SyncCantGrip(*m_model,0,*aim,gun->cant);
                        SyncCantGrip(*m_model_2,0,*aim,gun->cant);
                        SyncCantGrip(*m_model_2,1,*aim,gun->cant);
                    }
                }
            }
        }
        // Keep the final endpoint for both passes, including phase zero on release.
        if (need_update_collision_local) m_cant_grip = changingGrip ? att : nullptr;
        m_model->dcast_PKinematics()->CalculateBones_Invalidate();
        m_model->dcast_PKinematics()->CalculateBones(TRUE);
        m_model_2->dcast_PKinematics()->CalculateBones_Invalidate();
        m_model_2->dcast_PKinematics()->CalculateBones(TRUE);
    }

    for (script_layer* anm : m_script_layers)
    {
        if (!anm || !anm->anm || (!anm->active && anm->blend_amount == 0.f))
            continue;

        if (need_update_collision_local)
        {
            if (anm->active)
                anm->blend_amount += Device.fTimeDelta / .4f;
            else
                anm->blend_amount -= Device.fTimeDelta / .4f;

            clamp(anm->blend_amount, 0.f, 1.f);

            if (anm->blend_amount > 0.f)
            {
                if (anm->anm->bLoop || anm->anm->m_MParam.t_current < anm->anm->m_MParam.max_t)
                    anm->anm->Update(Device.fTimeDelta);
                else
                    anm->Stop(false);
            }
            else
            {
                anm->Stop(true);
                continue;
            }
        }

        Fmatrix blend = anm->XFORM();

        if (anm->m_part == 0 || anm->m_part == 2)
        {
            const IKinematics* K = m_model->dcast_PKinematics();
            const u16 bone_id = K ? K->LL_BoneID(anm->m_pivot_bone) : static_cast<u16>(-1);
            if (bone_id != static_cast<u16>(-1))
            {
                Fmatrix B = K->LL_GetTransform(bone_id);
                Fmatrix invB;
                invB.invert(B);
                Fmatrix tmp;
                tmp.mul_43(B, blend);
                tmp.mulB_43(invB);
                m_transform.mulB_43(tmp);
            }
            else
                m_transform.mulB_43(blend);
        }

        if (anm->m_part == 1 || anm->m_part == 2)
        {
            const IKinematics* K = m_model_2->dcast_PKinematics();
            const u16 bone_id = K ? K->LL_BoneID(anm->m_pivot_bone) : static_cast<u16>(-1);
            if (bone_id != static_cast<u16>(-1))
            {
                Fmatrix B = K->LL_GetTransform(bone_id);
                Fmatrix invB;
                invB.invert(B);
                Fmatrix tmp;
                tmp.mul_43(B, blend);
                tmp.mulB_43(invB);
                m_transform_2.mulB_43(tmp);
            }
            else
                m_transform_2.mulB_43(blend);
        }
    }

    bool need_blend[2];
    need_blend[0] = ((script_anim_part == 0 || script_anim_part == 2) || (m_attached_items[0] && m_attached_items[0]->m_parent_hud_item->NeedBlendAnm()));
    need_blend[1] = ((script_anim_part == 1 || script_anim_part == 2) || (m_attached_items[1] && m_attached_items[1]->m_parent_hud_item->NeedBlendAnm()));

    for (movement_layer* anm : m_movement_layers)
    {
        if (!anm || !anm->anm || (!anm->active && anm->blend_amount[0] == 0.f && anm->blend_amount[1] == 0.f))
            continue;

        if (need_update_collision_local)
        {
            if (anm->active && (need_blend[0] || need_blend[1]))
            {
                if (need_blend[0])
                {
                    anm->blend_amount[0] += Device.fTimeDelta / .4f;

                    if (!m_attached_items[1])
                        anm->blend_amount[1] += Device.fTimeDelta / .4f;
                    else if (!need_blend[1])
                        anm->blend_amount[1] -= Device.fTimeDelta / .4f;
                }

                if (need_blend[1])
                {
                    anm->blend_amount[1] += Device.fTimeDelta / .4f;

                    if (!m_attached_items[0])
                        anm->blend_amount[0] += Device.fTimeDelta / .4f;
                    else if (!need_blend[0])
                        anm->blend_amount[0] -= Device.fTimeDelta / .4f;
                }
            }
            else
            {
                anm->blend_amount[0] -= Device.fTimeDelta / .4f;
                anm->blend_amount[1] -= Device.fTimeDelta / .4f;
            }

            clamp(anm->blend_amount[0], 0.f, 1.f);
            clamp(anm->blend_amount[1], 0.f, 1.f);

            if (anm->blend_amount[0] == 0.f && anm->blend_amount[1] == 0.f)
            {
                anm->Stop(true);
                continue;
            }

            anm->anm->Update(Device.fTimeDelta);
        }

        // Keep the animation clock alive through ADS. Its old displacement
        // fades out as the common body and differential stride take over.
        if (movementScale <= 0.f && !m_attached_items[1]) continue;
        if (anm->blend_amount[0] == anm->blend_amount[1] && (!classic || !m_attached_items[1]))
        {
            Fmatrix blend = anm->XFORM(0,movementScale);
            m_transform.mulB_43(blend);
            m_transform_2.mulB_43(blend);
        }
        else
        {
            if (anm->blend_amount[0] > 0.f)
                m_transform.mulB_43(anm->XFORM(0,movementScale));

            if (anm->blend_amount[1] > 0.f)
                m_transform_2.mulB_43(anm->XFORM(1,m_attached_items[1] ? 1.f : movementScale));
        }
    }

    // Part of the animation, not of the cosmetic layers: both hands and the gun move as one.
    if (need_update_collision_local) UpdateAimedGrip(scriptFree);
    if (m_aimed_grip.path.Active() && m_aimed_grip.owner == m_attached_items[0])
    {
        Fmatrix fix, inv, world;
        fix.identity();
        pipads::GripTo(m_aimed_grip.fix,fix);
        inv.invert(m_transform);
        world.mul_43(m_transform,fix);
        world.mulB_43(inv);
        m_transform.mulB_43(fix);
        if (!m_attached_items[1]) m_transform_2.mulA_43(world);
    }

    Fmatrix traceUndo;
    bool traceStock = false, capture = false;
    Fvector captureAxis{}, captureRear{}, frontShift{};
    Fvector4 captureStage{};
    if (need_update_collision_local)
    {
        // Shared by the ADS and stock PiP paths. A missing packet means clear glass.
        shader_exports.set_custom_params("pip_scope_light_loss",Fvector4{(100-r__scope_transmission)/100.f,0.f,0.f,0.f});
        // Reset the packet even on a swap to a non-PiP item.
        shader_exports.set_custom_params("pip_ads_eye",Fvector4{0.f,0.f,0.f,0.f});
        shader_exports.set_custom_params("pip_ads_axis",Fvector4{0.f,0.f,0.f,0.f});
        shader_exports.set_custom_params("pip_ads_meta",Fvector4{0.f,0.f,0.f,0.f});
        shader_exports.set_custom_params("pip_ads_stage",Fvector4{0.f,0.f,0.f,0.f});
        shader_exports.set_custom_params("pip_ads_turn",Fvector4{0.f,0.f,0.f,0.f});
        shader_exports.set_custom_params("pip_ads_fire_dir",Fvector4{0.f,0.f,0.f,0.f});
        shader_exports.set_custom_params("pip_ads_fire_pos",Fvector4{0.f,0.f,0.f,0.f});
        if (g_pip_ads_log && XrLogMode() && gun && gun->IsZoomed() && (!hasPose || !scriptFree))
            Msg("[pip_gate] f=%u id=%u enabled=%d pose=%d script_free=%d",Device.dwFrame,
                unsigned(gun->ID()),int(adsEnabled),int(hasPose),int(scriptFree));
        // Apply before shared stride and IK. Rotating shared head travel
        // with the lowered gun turns a vertical step into a lateral swing.
        const float turn = classic ? sample.handling.hip*(1.f-safe) : 0.f;
        const bool turning = turn > 0.f && (sample.turnYaw != 0.f || sample.turnPitch != 0.f || sample.turnRoll != 0.f);
        const auto* tool = att && scriptFree ? pipads::ToolCarry(att->m_parent_hud_item) : nullptr;
        const auto hit = gun && scriptFree ? gun->cant.settle.Sample() : pipads::AimSettle::Motion{};
        const bool settling = hit.roll != 0.f || hit.y != 0.f;
        if (tool || (gun && scriptFree && (safe > 0.f || transition > 0.f || turning || settling)))
        {
            Fmatrix local, inv, world;
            if (tool)
                local = BodyFollow(cam_trans,tool->heading,tool->pitch,1.f);
            else
            {
                const auto& carry = gun->lowReady.carry;
                const float lowered = safe-vanillaSprint;
                if (safe > 0.f)
                {
                    local = LoweredPose(cam_trans,att->m_measures,pipads::SafeCarry(carry),safe,lowered);
                    local.c.y += lowered*pipads::SafeHeight(gun)*.01f;
                }
                else
                    local.identity();
                // The same footfall as at the hip, with a slight pendulum about the lowered grip.
                const float stride = classic ? lowered : 0.f;
                const auto& pose = sample.pose;
                local.mulB_43(HipRotation(
                    turn*sample.turnYaw+transition*carry.yaw.x+stride*pose.roll*4.f,
                    turn*sample.turnPitch+transition*carry.lift.x+stride*pose.pitch*2.f,
                    turn*sample.turnRoll+transition*carry.roll.x*sample.rollScale-stride*pose.yaw*5.f*sample.rollScale));
                if (settling)
                {
                    // Same transform for both hands and the optic, removed
                    // with the other cosmetic layers for fire dependencies.
                    Fmatrix impact;
                    impact.rotateZ(hit.roll);
                    impact.c.set(hit.x,hit.y,hit.z);
                    local.mulA_43(impact);
                }
            }
            inv.invert(cam_trans);
            world.mul_43(cam_trans,local);
            world.mulB_43(inv);
            m_transform.mulA_43(world);
            if (!m_attached_items[1]) m_transform_2.mulA_43(world);
            for (int i=0; i<(m_attached_items[1] ? 1 : 2); ++i)
                pipdlssg::TagOuterMotion(world,m_transform_sway[i],m_transform_swayed[i],m_transform_pose[i],m_transform_pose_valid[i]);
        }
        if (hasPose && scriptFree)
        {
            const auto& mount = gun->PipVisual();
            const float progress = mount.size;
            const float blend = classic ? sample.handling.Total() : pipads::Ease(progress);
            // The authored mount is part of the neutral pose. Carry the wrists
            // with it before measuring them and before adding dynamic motion.
            const Fmatrix gesture = pipads::MountGesture(cam_trans,mount.pose,
                g_pip_ads_weight*clampr(g_immersion_wpn_scale,0.f,2.5f));
            m_transform.mulA_43(gesture);
            if (!m_attached_items[1]) m_transform_2.mulA_43(gesture);
            const float amount = pipads::PoseAmount(progress) +
                (classic ? (sample.handling.hip*(1.f-vanillaSprint)+sample.handling.canted)*
                    clampr(g_immersion_wpn_scale,0.f,1.5f) : 0.f);
            auto pose = sample.pose;
            if (classic) pose.stockRoll *= 1.f-sample.handling.hip;
            const float sight = sample.handling.iron+sample.handling.canted;
            if (sight > 0.f)
            {
                // In full iron ADS, share the gait and rotate around the sight line.
                // Keep the relative motion on shoulders and elbows, off the sight axis.
                const float loose = 1.f-sight;
                pose.x *= loose;
                pose.y *= loose;
                pose.z *= loose;
                pose.yaw *= loose;
                pose.pitch *= loose;
            }
            IKinematics* right = hasHands && att->m_has_separated_hands ? m_model->dcast_PKinematics() : nullptr;
            IKinematics* left = right && !m_attached_items[1] ? m_model_2->dcast_PKinematics() : nullptr;
            const u16 anchor = right && !m_ancors.empty() ? m_ancors[0] : BI_NONE;
            Fvector pivot;
            cam_trans.transform_tiny(pivot,Fvector{.055f,-.075f,.245f});
            if (right && anchor != BI_NONE && anchor < right->LL_BoneCount())
            {
                Fvector actual;
                m_transform.transform_tiny(actual,right->LL_GetTransform(anchor).c);
                if (_valid(actual) && actual.distance_to_sqr(pivot) < .25f) pivot = actual;
            }
            const auto chainR = pipads::ReadArm(right,false,anchor);
            const auto chainL = pipads::ReadArm(left,true,BI_NONE);
            pipads::Mount stock{};
            if (!classic && g_pip_ads_mode == 2 && g_pip_ads_stock && g_pip_ads_inertia > 0.f && amount > .0001f &&
                chainR.valid && chainL.valid && anchor != BI_NONE && anchor < right->LL_BoneCount())
                stock = pipads::Support(cam_trans,m_transform,m_transform_2,
                    right->LL_GetTransform(chainR.upper).c,left->LL_GetTransform(chainL.upper).c,
                    right->LL_GetTransform(chainR.hand).c,left->LL_GetTransform(chainL.hand).c,pose,amount,sample.rollScale);
            if (stock.supported) pivot = stock.pivot;
            Fmatrix delta;
            Fvector housingShift{};
            if (classic)
            {
                // Both grips and the gun inherit the control direction. Bank
                // belongs to the whole pose, not to an offset trigger pivot.
                Fmatrix axes = cam_trans, inv;
                axes.c.mul(sample.eyeOffset,-1.f);
                inv.invert(axes);
                const auto frame = pipads::ClassicFrame(pose,amount,sample.rollScale,sample.headRoll);
                delta = pipads::InHud(axes,inv,frame);
                if (sample.handling.hip > 0.f && (sample.hipYawHold != 0.f || sample.hipPitchHold != 0.f))
                {
                    const pipmount::Layer hold{0.f,0.f,0.f,sample.hipYawHold,sample.hipPitchHold,0.f};
                    delta.mulA_43(pipads::MountGesture(cam_trans,hold,sample.handling.hip));
                }
                delta.c.add(sample.common);
                if (adsEnabled && !gun->IsCanted() && progress > .0001f && sample.turnEye.square_magnitude() > 0.f)
                {
                    // The collision pass just computed the current unswayed
                    // item transform. Use the same fit as the final projection.
                    Fvector centre, axis;
                    if (PipAds_CurrentLens(att->m_model,att->m_item_transform,sample.session,centre,axis) &&
                        _abs(axis.dotproduct(cam_trans.k)) > .995f)
                    {
                        const auto parallax = pipads::RegisterSight(_abs(centre.dotproduct(axis)));
                        Fvector lateral = sample.turnEye;
                        lateral.mad(axis,-axis.dotproduct(lateral));
                        housingShift.mul(lateral,parallax.housing);
                        frontShift.mul(lateral,parallax.objective);
                        delta.c.add(housingShift);
                    }
                }
                if (sample.handling.Ordinary() > 0.f)
                {
                    // Map the original aim ray to the same screen point in both projections.
                    const float ratio = pipads::HudRayRatio(Device.fFOV,psHUD_FOV);
                    const auto& aim = sample.fireDir;
                    const auto& camera = Device.vCameraDirection;
                    const float depth = aim.dotproduct(camera);
                    const float correctionZ = (1.f-safe)*pipads::RayCorrection(ratio,depth,sample.handling.scope);
                    if (correctionZ != 0.f)
                    {
                        Fvector hudRay = aim;
                        hudRay.mad(camera,correctionZ);
                        delta.mulA_43(pipads::Segment(Fvector{},aim,Fvector{},hudRay));
                    }
                }
                stock.motion = delta;
            }
            else
            {
                delta = stock.supported ? stock.rifle :
                    pipads::GripDelta(cam_trans,pivot,pose,amount,sample.rollScale,stock);
                pipads::RecordSupport(att->m_parent_hud_item,stock.geometry);
            }
            Fmatrix torsoR = m_transform, torsoL = m_transform_2;
            Fvector shift, counter, bendR, bendL;
            cam_trans.transform_dir(shift,Fvector{pose.shoulderX,pose.shoulderY,pose.shoulderZ});
            // Small-angle displacement around the middle of the two shoulders.
            cam_trans.transform_dir(counter,Fvector{0.f,.17f*pose.cant,-.17f*pose.twist});
            cam_trans.transform_dir(bendR,Fvector{pose.brace*amount,pose.elbow*amount,0.f});
            cam_trans.transform_dir(bendL,Fvector{-.67f*pose.brace*amount,(pose.elbow-.28f*pose.brace)*amount,0.f});
            if (stock.supported)
            {
                // The right shoulder follows the gait/recoil base alone. Do not
                // pull it along after the rotating wrist through the clavicle.
                torsoR.mulA_43(stock.seated);
                torsoL.mulA_43(stock.torso);
            }
            else
            {
                torsoR.c.mad(shift,amount).mad(counter,amount);
                torsoL.c.mad(shift,amount).mad(counter,-amount);
                if (classic)
                {
                    torsoR.c.add(sample.common);
                    torsoL.c.add(sample.common);
                }
            }
            m_transform.mulA_43(delta);
            if (!m_attached_items[1]) m_transform_2.mulA_43(delta);
            // Undo both stages for clean fire dependencies, in application order.
            Fmatrix applied;
            applied.mul_43(delta,gesture);
            for (int i=0; i<(m_attached_items[1] ? 1 : 2); ++i)
                pipdlssg::TagOuterMotion(applied,m_transform_sway[i],m_transform_swayed[i],m_transform_pose[i],m_transform_pose_valid[i]);
            const bool solve = g_pip_ads_ik && amount > .0001f;
            const float share = (stock.supported || (classic && g_pip_ads_stock)) ? blend : 0.f;
            const bool groza = solve && turn > 0.f && pipads::GrozaHud(att->m_visual_name.c_str());
            const float guardHip = groza ? turn : 0.f;
            const float hudDegrees = psHUD_FOV <= 1.f ? Device.fFOV*psHUD_FOV : psHUD_FOV;
            const float tangent = groza ? std::tan(clampr(hudDegrees,15.f,120.f)*PI/360.f) : 0.f;
            const bool ikR = solve && right && pipads::SolveArm(*right,chainR,anchor,m_transform,torsoR,bendR,
                classic ? .24f*share : 0.f,stock.supported,guardHip,0.f,tangent);
            const bool ikL = solve && left && pipads::SolveArm(*left,chainL,BI_NONE,m_transform_2,torsoL,bendL,
                .24f*share,false,guardHip,0.f,tangent);

            // Our HUD origin is the displayed eye. Carry the neutral eye with the gun
            // and express its displacement in the current view, including off-axis rotation.
            Fvector nominal, carried;
            nominal.mul(sample.eyeOffset,-1.f);
            delta.transform_tiny(carried,nominal);
            // HUD registration cannot change blackout sensitivity.
            carried.sub(housingShift);
            const auto& origin = cam_trans.c;
            const auto turn = !classic && g_pip_ads_optics ? pipads::RegisterTurn(stock.swing,
                {origin.dotproduct(cam_trans.i),origin.dotproduct(cam_trans.j),origin.dotproduct(cam_trans.k)},
                sample.follow,Device.mProject._11,Device.mProject._22) : pipads::TurnOptics{};
            Fvector correction;
            cam_trans.transform_dir(correction,pipads::Vector(turn.correction));
            // The unfitted fallback and the fitted lens must see the same lateral
            // shift. The renderer adds this world vector to the fitted centre too.
            carried.add(correction);
            const Fvector error{carried.dotproduct(Device.vCameraRight),carried.dotproduct(Device.vCameraTop),
                                carried.dotproduct(Device.vCameraDirection)};
            if (adsEnabled && !gun->IsCanted() && progress > .0001f)
            {
                shader_exports.set_custom_params("pip_ads_eye",Fvector4{error.x,error.y,error.z,
                    g_pip_ads_optics ? progress : -progress});
                shader_exports.set_custom_params("pip_ads_turn",Fvector4{correction.x,correction.y,correction.z,0.f});
                shader_exports.set_custom_params("pip_ads_axis",sample.aim);
                shader_exports.set_custom_params("pip_ads_warp",Fvector4{
                    r__scope_fisheye,r__scope_edge_warp,r__scope_edge_radius,r__scope_edge_falloff});
                shader_exports.set_custom_params("pip_ads_motion",Fvector4{r__scope_distortion,
                    classic ? sample.walkX : 0.f,classic ? sample.walkY : 0.f,sample.focusRadius});
                shader_exports.set_custom_params("pip_ads_meta",Fvector4{float(gun->ID()),mount.visible,float(sample.session),sample.opticalPower});
                if (classic)
                {
                    const int preset = pipads::Blackout(gun);
                    const auto extra = sample.pupilExtra.ForPreset(preset);
                    // A fast turn can reach the opposite edge before the
                    // sustained response rises. Exclude gait and axial motion.
                    const float turnDistance = std::hypot(sample.turnEye.dotproduct(Device.vCameraRight)+extra.x,
                                                          sample.turnEye.dotproduct(Device.vCameraTop)+extra.y);
                    shader_exports.set_custom_params("pip_ads_pupil_extra",Fvector4{extra.x,extra.y,extra.closing,turnDistance});
                    captureStage.set(sample.trace ? 1.f : 0.f,gun->PipSeated() ? 3.f : 2.f,
                                     pipads::PupilPower(preset),0.f);
                    capture = true;
                    delta.transform_dir(captureAxis,cam_trans.k);
                    captureAxis.normalize_safe();
                    captureRear.mad(carried,captureAxis,.1016f);
                    if (sample.trace)
                        Msg("[pip_profile] f=%u id=%u session=%u level=%d model=%.4f power=%.4f step_mm=%.3f,%.3f error_mm=%.3f,%.3f,%.3f",
                            Device.dwFrame,unsigned(gun->ID()),sample.session,preset,captureStage.z,sample.opticalPower,
                            1000.f*pose.strideSide,1000.f*pose.strideLift,1000.f*error.x,1000.f*error.y,1000.f*error.z);
                }
                else
                {
                    const auto walk = pipads::WalkImage(pose,amount,clampr(g_pip_ads_eye,0.f,1.5f),
                        Device.mProject._11,Device.mProject._22,sample.opticalPower,
                        g_pip_ads_optics && g_pip_ads_body ? clampr(g_pip_ads_walk_image,0.f,2.f) : 0.f);
                    shader_exports.set_custom_params("pip_ads_stage",Fvector4{sample.trace ? 1.f : 0.f,
                        gun->PipSeated() ? 1.f : 0.f,walk.x+turn.image.x,walk.y+turn.image.y});
                    if (sample.trace)
                    {
                        Msg("[pip_walk] f=%u id=%u seated=%d gain=%.3f power=%.3f stride_mm=%.3f,%.3f shift_px=%.3f,%.3f",
                            Device.dwFrame,unsigned(gun->ID()),int(gun->PipSeated()),g_pip_ads_walk_image,sample.opticalPower,
                            1000.f*pose.strideSide,1000.f*pose.strideLift,walk.x*float(Device.dwWidth),walk.y*float(Device.dwHeight));
                        Msg("[pip_turn] f=%u id=%u quiet_ms=%.2f bias_mm=%.3f,%.3f mark_px=%.2f,%.2f",
                            Device.dwFrame,unsigned(gun->ID()),sample.quietMs,1000.f*turn.correction.x,1000.f*turn.correction.y,
                            turn.image.x*float(Device.dwWidth),turn.image.y*float(Device.dwHeight));
                    }
                }
                if (sample.trace)
                {
                    // Remove the exact inertial transform from each measured point.
                    // Subtracting a constant translation misses the lever arm.
                    traceUndo.invert(stock.motion);
                    traceStock = true;
                    const auto& u = traceUndo;
                    shader_exports.set_custom_params("pip_ads_travel",Fvector4{u.c.x,u.c.y,u.c.z,sample.quietMs});
                    shader_exports.set_custom_params("pip_ads_undo_i",Fvector4{u.i.x,u.i.y,u.i.z,0.f});
                    shader_exports.set_custom_params("pip_ads_undo_j",Fvector4{u.j.x,u.j.y,u.j.z,0.f});
                    shader_exports.set_custom_params("pip_ads_undo_k",Fvector4{u.k.x,u.k.y,u.k.z,0.f});
                    const float angular = amount*(stock.supported ? stock.lever : 1.f);
                    Msg("[pip_stock] f=%u id=%u session=%u quiet_ms=%.2f active=%d span_mm=%.1f ik=%d,%d yaw_pitch_roll_mrad=%.3f,%.3f,%.3f",
                        Device.dwFrame,unsigned(gun->ID()),sample.session,sample.quietMs,int(stock.supported),
                        1000.f*stock.span,int(ikR),int(ikL),1000.f*angular*pose.stockYaw,
                        1000.f*angular*pose.stockPitch,1000.f*amount*pose.stockRoll*sample.rollScale);
                    if (stock.supported)
                    {
                        // Compare the rigid contact with the actual joint AFTER IK.
                        // Both are in the same HUD basis, independent of eye travel.
                        Fvector joint, pad;
                        m_transform.transform_tiny(joint,right->LL_GetTransform(chainR.upper).c);
                        stock.rifle.transform_tiny(pad,stock.pivot);
                        const auto& anchorLocal = stock.geometry.shoulder;
                        Msg("[pip_seat] f=%u id=%u ik=%d shoulder_mm=%.3f,%.3f,%.3f joint_error_mm=%.4f slip_mm=%.4f eye_follow_mm=%.3f,%.3f,%.3f",
                            Device.dwFrame,unsigned(gun->ID()),int(ikR),
                            1000.f*anchorLocal.x,1000.f*anchorLocal.y,1000.f*anchorLocal.z,
                            1000.f*joint.distance_to(stock.contact),1000.f*pad.distance_to(joint),
                            1000.f*sample.follow.x,1000.f*sample.follow.y,1000.f*sample.follow.z);
                    }
                    if (chainR.valid && chainL.valid)
                    {
                        Fvector rear,front;
                        m_transform.transform_tiny(rear,right->LL_GetTransform(chainR.hand).c);
                        m_transform_2.transform_tiny(front,left->LL_GetTransform(chainL.hand).c);
                        pipads::TracePoint("right",Device.dwFrame,cam_trans,u,rear);
                        pipads::TracePoint("left",Device.dwFrame,cam_trans,u,front);
                        if (classic)
                        {
                            const auto traceJoint = [&](const char* name, const Fmatrix& root, IKinematics* model, u16 bone)
                            {
                                Fvector joint;
                                root.transform_tiny(joint,model->LL_GetTransform(bone).c);
                                pipads::TracePoint(name,Device.dwFrame,cam_trans,u,joint);
                            };
                            traceJoint("shoulder_r",m_transform,right,chainR.upper);
                            traceJoint("elbow_r",m_transform,right,chainR.lower);
                            traceJoint("shoulder_l",m_transform_2,left,chainL.upper);
                            traceJoint("elbow_l",m_transform_2,left,chainL.lower);
                        }
                    }
                }
            }
            if (sample.trace)
            {
                Msg("[pip_path] f=%u control=%.4f xyz=%.4f,%.4f,%.4f opening=%.4f seated=%d",
                    Device.dwFrame,gun->GetZRotatingFactor(),mount.lateral,mount.vertical,mount.depth,mount.visible,int(gun->PipSeated()));
                Msg("[pip_mount] f=%u id=%u raise=%d phase=%.4f speed=%.4f blend=%.4f motion=%.4f shoulder=%.5f,%.5f brace=%.5f ik=%d,%d",
                    Device.dwFrame,unsigned(gun->ID()),int(gun->IsZoomed()),progress,gun->PipMountVelocity(),blend,amount,
                    pose.twist,pose.cant,pose.brace,int(ikR),int(ikL));
                Msg("[pip_pose] f=%u ads=%.4f ik=%d,%d anchor=%u pivot=%.4f,%.4f,%.4f xyz=%.5f,%.5f,%.5f angles=%.5f,%.5f,%.5f eye=%.5f,%.5f,%.5f screen=%.6f,%.6f capture=%.6f,%.6f",
                    Device.dwFrame,progress,int(ikR),int(ikL),unsigned(anchor),pivot.x,pivot.y,pivot.z,
                    pose.x,pose.y,pose.z,pose.yaw,pose.pitch,pose.roll,error.x,error.y,error.z,
                    sample.aim.x,sample.aim.y,sample.aim.z,sample.aim.w);
            }
        }

        // Sleeve placement follows the visible cant, even on frames without
        // a camera sample. It cannot change the grip or the weapon anchor.
        if (scriptFree && gun && g_pip_ads_ik && gun->cant.phase > 0.f && att->m_has_separated_hands)
        {
            const float weight = gun->cant.Blend()*pipads::CantArmWeight(att->m_visual_name.c_str());
            if (weight > 0.f)
            {
                auto* bones = m_model->dcast_PKinematics();
                m_cant_arm.mounted = m_transform;
                m_cant_arm.anchor = m_ancors.empty() ? BI_NONE : m_ancors[0];
                m_cant_arm.weight = weight;
                m_cant_arm.frame = Device.dwFrame;
                m_cant_arm.Apply(bones);
                if (!bones->GetUpdateCallback())
                    bones->Callback(ReapplyCantArm,&m_cant_arm);
            }
        }
    }

    if (m_attached_items[0])
    {
        auto* item = m_attached_items[0];
        item->update(true);
        if (capture)
        {
            // The fitted mesh determines the physical aperture and the projected
            // mark. A model's tilted disc is not a calibrated aiming direction.
            Fvector centre, axis;
            bool fitted = PipAds_CurrentLens(item->m_model,item->m_item_transform,sample.session,centre,axis);
            if (fitted)
            {
                if (axis.dotproduct(captureAxis) < 0.f) axis.invert();
                const float relief = centre.dotproduct(axis);
                fitted = axis.dotproduct(captureAxis) > .995f && relief > .012f && relief < .45f;
            }
            // Nominal length for the apparent position of the mark only.
            constexpr float length = pipads::objectiveLength;
            if (fitted)
            {
                captureAxis = axis;
                captureRear = centre;
                captureStage.w = length;
            }
            else
                frontShift.set(0.f,0.f,0.f);
            Fvector objective;
            objective.mad(captureRear,captureAxis,length).add(frontShift);
            shader_exports.set_custom_params("pip_ads_front_shift",
                Fvector4{frontShift.x,frontShift.y,frontShift.z,float(sample.session)});
            const auto& fire = sample.fireDir;
            const auto& pos = sample.firePos;
            const float stamp = float(Device.dwFrame%0x00ffffffu+1u);
            shader_exports.set_custom_params("pip_ads_stage",captureStage);
            shader_exports.set_custom_params("pip_ads_fire_dir",Fvector4{fire.x,fire.y,fire.z,stamp});
            shader_exports.set_custom_params("pip_ads_fire_pos",Fvector4{pos.x,pos.y,pos.z,float(sample.session)});
            if (sample.trace)
            {
                const auto& m = item->m_item_transform;
                Msg("[pip_objective] f=%u id=%u session=%u fitted=%d axis=%.6f,%.6f,%.6f rear=%.6f,%.6f,%.6f objective=%.6f,%.6f,%.6f fire_pos=%.6f,%.6f,%.6f fire_dir=%.6f,%.6f,%.6f stride_r=%.5f,%.5f",
                    Device.dwFrame,unsigned(gun->ID()),sample.session,int(fitted),captureAxis.x,captureAxis.y,captureAxis.z,
                    captureRear.x,captureRear.y,captureRear.z,objective.x,objective.y,objective.z,pos.x,pos.y,pos.z,fire.x,fire.y,fire.z,sample.walkX,sample.walkY);
                Msg("[pip_basis] f=%u id=%u session=%u hud_k=%.6f,%.6f,%.6f item_i=%.6f,%.6f,%.6f j=%.6f,%.6f,%.6f k=%.6f,%.6f,%.6f c=%.6f,%.6f,%.6f",
                    Device.dwFrame,unsigned(gun->ID()),sample.session,cam_trans.k.x,cam_trans.k.y,cam_trans.k.z,
                    m.i.x,m.i.y,m.i.z,m.j.x,m.j.y,m.j.z,m.k.x,m.k.y,m.k.z,m.c.x,m.c.y,m.c.z);
            }
        }
        if (traceStock && item->m_measures.m_prop_flags.test(hud_item_measures::e_fire_point))
        {
            Fvector muzzle;
            item->m_model->LL_GetTransform(item->m_measures.m_fire_bone).transform_tiny(muzzle,item->m_measures.m_fire_point_offset);
            item->m_item_transform.transform_tiny(muzzle);
            pipads::TracePoint("fire_point",Device.dwFrame,cam_trans,traceUndo,muzzle);
        }
    }

    if (m_attached_items[1])
        m_attached_items[1]->update(true);

    if (script_anim_item_attached && script_anim_item_model)
        update_script_item();

    {
        // single hand offset smoothing + syncing back to other hand animation on end
        if (script_anim_part != static_cast<u8>(-1))
        {
            if (need_update_collision_local)
                script_anim_offset_factor += Device.fTimeDelta * 2.5f;

            if (m_bStopAtEndAnimIsRunning && Device.dwTimeGlobal >= script_anim_end)
                script_anim_stop();
        }
        else if (need_update_collision_local)
            script_anim_offset_factor -= Device.fTimeDelta * 5.f;

        clamp(script_anim_offset_factor, 0.f, 1.f);
    }

    // PiP lens bounds (r_3dss_pip_opt_lens_bounds): the render pass projects the previous
    // frame's lens registration, so any change of the lens position since last frame marks the
    // weapon unsettled. The lens sits at m_item_transform * (weapon model bone), so two things
    // are measured, both after this frame's animation and bone update (the HUD item update
    // above: UpdateTracks + CalculateBones(TRUE) with the final m_transform; nothing moves the
    // item or its bones between here and the render's PiP pass):
    //  1. the final attachment transform the weapon is drawn with (m_item_transform, the
    //     calc_transform result) relative to the camera. For separated hands and script-anim
    //     items it includes the anchor bone of the hands model, so a hand animation that moves
    //     the weapon while m_transform stays still is seen; for plain items it carries
    //     bobbing, inertia, strafe/jump/lookout/crouch offsets, movement and script layers,
    //     hand-attach animation and the z shift (all end up in m_transform);
    //  2. every bone of the weapon model in model space, which catches an idle/aim animation
    //     that moves the lens bone inside the weapon (also on plain items, where the root stays
    //     still). Bones that do not influence the lens only make the check more conservative.
    // Runs only in the full update (the inner call skips additional offsets and bobbing),
    // only while the scope is aimed, and only with the cvar on: no work with the cvar at 0.
    // PipScope_UpdateFrame ran earlier this frame.
    if (need_update_collision_local)
    {
        extern int ps_r_3dss_pip;
        extern int ps_r_3dss_pip_opt_lens_bounds;
        extern bool Is3dssZoomed;
        extern void PipScope_NoteHudMotion(bool moved);
        static Fmatrix s_prev_rel;
        xr_vector<Fmatrix>& s_prev_bones = m_pip_prev_bones;
        static const attachable_hud_item* s_prev_item{};
        static bool s_have_prev{};
        attachable_hud_item* item = m_attached_items[0];
        if (ps_r_3dss_pip && ps_r_3dss_pip_opt_lens_bounds && Is3dssZoomed && item && item->m_model)
        {
            Fmatrix inv_cam, rel;
            inv_cam.invert(cam_trans);
            rel.mul_43(inv_cam, item->m_item_transform);

            const size_t bone_cnt = item->m_model->LL_BoneCount();
            // New weapon (or first measurement): nothing to compare with yet, count as motion.
            bool moved = !s_have_prev || s_prev_item != item || s_prev_bones.size() != bone_cnt;
            float d_pos = 0.f, d_rot = 0.f;
            if (!moved)
                pipdlssg::PipTransformDelta(&rel.m[0][0], &s_prev_rel.m[0][0], d_pos, d_rot);
            s_prev_bones.resize(bone_cnt);
            for (size_t b = 0; b < bone_cnt; ++b)
            {
                const Fmatrix& cur = item->m_model->LL_GetTransform(static_cast<u16>(b));
                if (!moved)
                    pipdlssg::PipTransformDelta(&cur.m[0][0], &s_prev_bones[b].m[0][0], d_pos, d_rot);
                s_prev_bones[b] = cur;
            }
            if (!moved)
                moved = pipdlssg::PipHudMotionExceeds(d_pos, d_rot);
            s_prev_rel = rel;
            s_prev_item = item;
            s_have_prev = true;
            TracyPlot("pip_gate_hud_motion", moved ? 1.0 : 0.0);
            TracyPlot("pip_gate_hud_d_pos", d_pos);
            TracyPlot("pip_gate_hud_d_rot", d_rot);
            PipScope_NoteHudMotion(moved);
        }
        else
            s_have_prev = false; // not measuring: the first frame after resuming counts as motion
    }
}

u32 player_hud::anim_play(u16 part, const motion_params& P, const motion_descr& M, BOOL bMixIn, const CMotionDef*& md, float speed, bool hasHands, IKinematicsAnimated* itemModel)
{
    // Msg("~~[%s] model->LL_GetMotionDef [%s] [%s] attached_item(0): [%p], hasHands = [%u]", __FUNCTION__, M.name.c_str(), itemModel ?
    // itemModel->dcast_RenderVisual()->getDebugName().c_str() : "", attached_item(0), hasHands); Msg("~~[%s] model->LL_GetMotionDef [%s] [%s], hasHands = [%u]", __FUNCTION__,
    // M.name.c_str(), itemModel ? itemModel->dcast_RenderVisual()->getDebugName().c_str() : "", hasHands);

    if (hasHands)
    {
        u16 part_id = u16(-1);
        if (attached_item(0) && attached_item(1))
            part_id = m_model->partitions().part_id((part == 0) ? "right_hand" : "left_hand");

        if (script_anim_part != u8(-1))
        {
            if (script_anim_part != 2)
                part_id = script_anim_part == 0 ? 1 : 0;
            else
                return 0;
        }

        if (part_id == u16(-1))
        {
            for (u8 pid = 0; pid < 3; pid++)
            {
                if (pid == 0 || pid == 2)
                {
                    CBlend* B = m_model->PlayCycle(pid, M.mid, bMixIn);
                    R_ASSERT(B);
                    B->speed *= speed;
                    B->timeCurrent = CalculateMotionStartSeconds(P.start_k, B->timeTotal);
                }
                if (pid == 0 || pid == 1)
                {
                    CBlend* B = m_model_2->PlayCycle(pid, M.mid, bMixIn);
                    R_ASSERT(B);
                    B->speed *= speed;
                    B->timeCurrent = CalculateMotionStartSeconds(P.start_k, B->timeTotal);
                }
            }

            m_model->dcast_PKinematics()->CalculateBones_Invalidate();
            m_model_2->dcast_PKinematics()->CalculateBones_Invalidate();
        }
        else if (part_id == 0 || part_id == 2)
        {
            for (u8 pid = 0; pid < 3; pid++)
            {
                if (pid != 1)
                {
                    CBlend* B = m_model->PlayCycle(pid, M.mid, bMixIn);
                    R_ASSERT(B);
                    B->speed *= speed;
                    B->timeCurrent = CalculateMotionStartSeconds(P.start_k, B->timeTotal);
                }
            }

            m_model->dcast_PKinematics()->CalculateBones_Invalidate();
        }
        else if (part_id == 1)
        {
            for (u8 pid = 0; pid < 3; pid++)
            {
                if (pid != 2)
                {
                    CBlend* B = m_model_2->PlayCycle(pid, M.mid, bMixIn);
                    R_ASSERT(B);
                    B->speed *= speed;
                    B->timeCurrent = CalculateMotionStartSeconds(P.start_k, B->timeTotal);
                }
            }

            m_model_2->dcast_PKinematics()->CalculateBones_Invalidate();
        }
    }

    return motion_length(P, M, md, hasHands ? m_model : itemModel, speed);
}

attachable_hud_item* player_hud::create_hud_item(const shared_str& sect)
{
    auto it = m_pool.begin();
    auto it_e = m_pool.end();
    for (; it != it_e; ++it)
    {
        attachable_hud_item* itm = *it;
        if (itm->m_sect_name == sect)
            return itm;
    }
    attachable_hud_item* res = xr_new<attachable_hud_item>(this);
    res->load(sect);
    m_pool.push_back(res);

    return res;
}

bool player_hud::allow_activation(CHudItem* item)
{
    if (m_attached_items[1])
        return m_attached_items[1]->m_parent_hud_item->CheckCompatibility(item);
    else
        return true;
}

void player_hud::attach_item(CHudItem* item)
{
    attachable_hud_item* pi = create_hud_item(item->HudSection());
    int item_idx = pi->m_attach_place_idx;

    if (m_attached_items[item_idx] != pi || pi->m_parent_hud_item != item)
    {
        if (m_attached_items[item_idx])
            m_attached_items[item_idx]->m_parent_hud_item->on_b_hud_detach();

        m_attached_items[item_idx] = pi;
        pi->m_parent_hud_item = item;

        if (item_idx == 0 && m_attached_items[1])
            m_attached_items[1]->m_parent_hud_item->CheckCompatibility(item);

        item->on_a_hud_attach();

        updateMovementLayerState();
    }
    pi->m_parent_hud_item = item;
}

void player_hud::detach_item_idx(u16 idx)
{
    if (!attached_item(idx))
        return;

    const bool hasHands = attached_item(idx)->m_has_separated_hands;

    m_attached_items[idx]->m_parent_hud_item->on_b_hud_detach();

    m_attached_items[idx]->m_parent_hud_item = nullptr;
    m_attached_items[idx] = nullptr;

    if (hasHands)
    {
        if (idx == 1)
        {
            if (m_attached_items[0])
                re_sync_anim(2);
            else
            {
                m_model_2->PlayCycle("hand_idle_doun");
            }
        }
        else if (idx == 0)
        {
            if (m_attached_items[1])
            {
                // fix for a rare case where the right hand stays visible on screen after detaching the right hand's attached item
                player_hud_motion* pm = m_attached_items[1]->find_motion("anm_idle");
                if (pm)
                {
                    const motion_descr& M = pm->m_animations[0];
                    m_model->PlayCycle(0, M.mid, false);
                    m_model->PlayCycle(2, M.mid, false);
                }
            }
            else
            {
                m_model->PlayCycle("hand_idle_doun");
            }
        }

        if (!m_attached_items[0] && !m_attached_items[1])
        {
            m_model->PlayCycle("hand_idle_doun");
            m_model_2->PlayCycle("hand_idle_doun");
        }
    }

    // KRodin: закомментировал этот кусок, не понятно для чего он может быть нужен.
    /*else if (idx == 0 && attached_item(1))
    {
        OnMovementChanged(mcAnyMove);
    }*/
}

void player_hud::detach_item(CHudItem* item)
{
    if (nullptr == item->HudItemData())
        return;

    u16 item_idx = item->HudItemData()->m_attach_place_idx;
    if (m_attached_items[item_idx] == item->HudItemData())
        detach_item_idx(item_idx);
}

void player_hud::calc_transform(u16 attach_slot_idx, const Fmatrix& offset, Fmatrix& result)
{
    // B1: the first-transform condition lives in item_uses_first_transform so sync_item_sway
    // copies the tag of the matrix actually used here.
    if (!item_uses_first_transform(attach_slot_idx))
    {
        IKinematics* kin = (attach_slot_idx == 0) ? m_model->dcast_PKinematics() : m_model_2->dcast_PKinematics();
        Fmatrix ancor_m = kin->LL_GetTransform(m_ancors.at(attach_slot_idx));
        result.mul((attach_slot_idx == 0) ? m_transform : m_transform_2, ancor_m);
        result.mulB_43(offset);
    }
    else
    {
        result.set(m_transform);
        result.mulB_43(offset);
    }
}

void player_hud::OnMovementChanged(ACTOR_DEFS::EMoveCommand cmd)
{
    if (cmd == 0)
    {
        if (m_attached_items[0])
        {
            if (m_attached_items[0]->m_parent_hud_item->GetState() == CHUDState::eIdle)
                m_attached_items[0]->m_parent_hud_item->PlayAnimIdle();
        }
        if (m_attached_items[1])
        {
            if (m_attached_items[1]->m_parent_hud_item->GetState() == CHUDState::eIdle)
                m_attached_items[1]->m_parent_hud_item->PlayAnimIdle();
        }
    }
    else
    {
        if (m_attached_items[0])
            m_attached_items[0]->m_parent_hud_item->OnMovementChanged(cmd);

        if (m_attached_items[1])
            m_attached_items[1]->m_parent_hud_item->OnMovementChanged(cmd);
    }

    updateMovementLayerState();
}

// sync anim of other part to selected part (1 = sync to left hand anim; 2 = sync to right hand anim)
void player_hud::re_sync_anim(u8 part)
{
    u32 bc = part == 1 ? m_model_2->LL_PartBlendsCount(part) : m_model->LL_PartBlendsCount(part);
    for (u32 bidx = 0; bidx < bc; ++bidx)
    {
        CBlend* BR = part == 1 ? m_model_2->LL_PartBlend(part, bidx) : m_model->LL_PartBlend(part, bidx);
        if (!BR)
            continue;

        MotionID M = BR->motionID;

        u16 pc = m_model->partitions().count(); // same on both armatures
        for (u16 pid = 0; pid < pc; ++pid)
        {
            if (pid == 0)
            {
                CBlend* B = m_model->PlayCycle(0, M, TRUE);
                B->timeCurrent = BR->timeCurrent;
                B->speed = BR->speed;
                B = m_model_2->PlayCycle(0, M, TRUE);
                B->timeCurrent = BR->timeCurrent;
                B->speed = BR->speed;
            }
            else if (pid != part)
            {
                CBlend* B = part == 1 ? m_model->PlayCycle(pid, M, TRUE) : m_model_2->PlayCycle(pid, M, TRUE);
                B->timeCurrent = BR->timeCurrent;
                B->speed = BR->speed;
            }
        }
    }
}

void player_hud::GetLHandBoneOffsetPosDir(const shared_str& bone_name, Fvector& dest_pos, Fvector& dest_dir, const Fvector& offset)
{
    const u16 bone_id = m_model_2->dcast_PKinematics()->LL_BoneID(bone_name);
    ASSERT_FMT(bone_id != BI_NONE, "!![%s] bone [%s] not found in weapon [%s]", __FUNCTION__, bone_name.c_str(), m_sect_name.c_str());
    Fmatrix& fire_mat = m_model_2->dcast_PKinematics()->LL_GetTransform(bone_id);
    fire_mat.transform_tiny(dest_pos, offset);
    m_transform_2.transform_tiny(dest_pos);
    dest_pos.add(Device.vCameraPosition);
    dest_dir.set(0.f, 0.f, 1.f);
    m_transform_2.transform_dir(dest_dir);
}

void player_hud::Thumb0Callback(CBoneInstance* B)
{
    player_hud* P = static_cast<player_hud*>(B->callback_param());

    Fvector& target = P->target_thumb0rot;
    Fvector& current = P->thumb0rot;

    if (!target.similar(current))
    {
        Fvector diff[2];
        diff[0] = target;
        diff[0].sub(current);
        diff[0].mul(Device.fTimeDelta / .1f);
        current.add(diff[0]);
    }
    else
        current.set(target);

    Fmatrix rotation;
    rotation.identity();
    rotation.rotateX(current.x);

    Fmatrix rotation_y;
    rotation_y.identity();
    rotation_y.rotateY(current.y);
    rotation.mulA_43(rotation_y);

    rotation_y.identity();
    rotation_y.rotateZ(current.z);
    rotation.mulA_43(rotation_y);

    B->mTransform.mulB_43(rotation);
}

void player_hud::Thumb01Callback(CBoneInstance* B)
{
    player_hud* P = static_cast<player_hud*>(B->callback_param());

    Fvector& target = P->target_thumb01rot;
    Fvector& current = P->thumb01rot;

    if (!target.similar(current))
    {
        Fvector diff[2];
        diff[0] = target;
        diff[0].sub(current);
        diff[0].mul(Device.fTimeDelta / .1f);
        current.add(diff[0]);
    }
    else
        current.set(target);

    Fmatrix rotation;
    rotation.identity();
    rotation.rotateX(current.x);

    Fmatrix rotation_y;
    rotation_y.identity();
    rotation_y.rotateY(current.y);
    rotation.mulA_43(rotation_y);

    rotation_y.identity();
    rotation_y.rotateZ(current.z);
    rotation.mulA_43(rotation_y);

    B->mTransform.mulB_43(rotation);
}

void player_hud::Thumb02Callback(CBoneInstance* B)
{
    player_hud* P = static_cast<player_hud*>(B->callback_param());

    Fvector& target = P->target_thumb02rot;
    Fvector& current = P->thumb02rot;

    if (!target.similar(current))
    {
        Fvector diff[2];
        diff[0] = target;
        diff[0].sub(current);
        diff[0].mul(Device.fTimeDelta / .1f);
        current.add(diff[0]);
    }
    else
        current.set(target);

    Fmatrix rotation;
    rotation.identity();
    rotation.rotateX(current.x);

    Fmatrix rotation_y;
    rotation_y.identity();
    rotation_y.rotateY(current.y);
    rotation.mulA_43(rotation_y);

    rotation_y.identity();
    rotation_y.rotateZ(current.z);
    rotation.mulA_43(rotation_y);

    B->mTransform.mulB_43(rotation);
}

bool player_hud::allow_script_anim()
{
    if (m_attached_items[0] && (m_attached_items[0]->m_parent_hud_item->IsPending() || m_attached_items[0]->m_parent_hud_item->GetState() == CHudItem::EHudStates::eBore))
        return false;
    else if (m_attached_items[1] && (m_attached_items[1]->m_parent_hud_item->IsPending() || m_attached_items[1]->m_parent_hud_item->GetState() == CHudItem::EHudStates::eBore))
        return false;
    else if (script_anim_part != u8(-1))
        return false;

    return true;
}

void player_hud::load_script(LPCSTR section)
{
    script_override_arms = false;
    load(section, true);
    script_override_arms = true;
}

u32 player_hud::script_anim_play(u8 hand, LPCSTR hud_section, LPCSTR anm_name, bool bMixIn, float speed, bool bOverride_item)
{
    if (!pSettings->section_exist(hud_section))
    {
        Msg("! script motion section [%s] does not exist", hud_section);
        m_bStopAtEndAnimIsRunning = true;
        script_anim_end = Device.dwTimeGlobal;

        return 0;
    }

    xr_string pos = "hands_position";
    xr_string rot = "hands_orientation";

    if (UI()->is_widescreen())
    {
        pos.append("_16x9");
        rot.append("_16x9");
    }

    Fvector def = {0.f, 0.f, 0.f};
    Fvector offs = READ_IF_EXISTS(pSettings, r_fvector3, hud_section, pos.c_str(), def);
    Fvector rrot = READ_IF_EXISTS(pSettings, r_fvector3, hud_section, rot.c_str(), def);

    if (pSettings->line_exist(hud_section, "item_visual"))
    {
        ::Render->shader_option_hud_loading(true);
        script_anim_item_model = ::Render->model_Create(pSettings->r_string(hud_section, "item_visual"))->dcast_PKinematicsAnimated();
        ::Render->shader_option_hud_loading(false);

        item_pos[0] = READ_IF_EXISTS(pSettings, r_fvector3, hud_section, "item_position", def);
        item_pos[1] = READ_IF_EXISTS(pSettings, r_fvector3, hud_section, "item_orientation", def);
        script_anim_item_attached = READ_IF_EXISTS(pSettings, r_bool, hud_section, "item_attached", true);
        m_attach_idx = READ_IF_EXISTS(pSettings, r_u8, hud_section, "attach_place_idx", 0);

        if (!script_anim_item_attached)
        {
            Fmatrix attach_offs;
            Fvector ypr = item_pos[1];
            ypr.mul(PI / 180.f);
            attach_offs.setHPB(ypr.x, ypr.y, ypr.z);
            attach_offs.translate_over(item_pos[0]);
            m_item_pos = attach_offs;
        }
    }
    else
        script_anim_item_model = nullptr;

    script_anim_offset[0] = offs;
    script_anim_offset[1] = rrot;
    script_anim_part = hand;

    player_hud_motion_container* pm = get_hand_motions(hud_section, script_anim_item_model);
    player_hud_motion* phm = pm->find_motion(anm_name);

    if (!phm)
    {
        Msg("! script motion [%s] not found in section [%s]", anm_name, hud_section);
        m_bStopAtEndAnimIsRunning = true;
        script_anim_end = Device.dwTimeGlobal;

        return 0;
    }

    const motion_descr& M = phm->m_animations[Random.randI(phm->m_animations.size())];

    if (script_anim_item_model)
    {
        MotionID M2;

        if (phm->m_base_name != phm->m_additional_name)
        {
            u8 rnd_idx2 = 0;

            if (false) // randomAnim
                rnd_idx2 = (u8)Random.randI(phm->m_additional_animations.size());

            motion_descr& additional = phm->m_additional_animations[rnd_idx2];

            if (bDebug)
                Msg("playing item animation [%s]", additional.name.c_str());

            M2 = script_anim_item_model->ID_Cycle_Safe(additional.name);
        }
        else
        {
            shared_str item_anm_name = M.name;

            if (bDebug)
                Msg("playing item animation [%s]", item_anm_name.c_str());

            M2 = script_anim_item_model->ID_Cycle_Safe(item_anm_name);
        }

        if (!M2.valid())
            M2 = script_anim_item_model->ID_Cycle_Safe("idle");

        R_ASSERT(M2.valid(), "model %s has no motion [idle] ", pSettings->r_string(hud_section, "item_visual"));

        u16 root_id = script_anim_item_model->dcast_PKinematics()->LL_GetBoneRoot();
        CBoneInstance& root_binst = script_anim_item_model->dcast_PKinematics()->LL_GetBoneInstance(root_id);
        root_binst.set_callback_overwrite(TRUE);
        root_binst.mTransform.identity();

        u16 pc = script_anim_item_model->partitions().count();
        for (u16 pid = 0; pid < pc; ++pid)
        {
            CBlend* B = script_anim_item_model->PlayCycle(pid, M2, bMixIn);
            R_ASSERT(B);
            B->speed *= speed;
            B->timeCurrent = CalculateMotionStartSeconds(phm->params.start_k, B->timeTotal);
        }

        script_anim_item_model->dcast_PKinematics()->CalculateBones_Invalidate();
    }

    if (hand == 0) // right hand
    {
        CBlend* B = m_model->PlayCycle(0, M.mid, bMixIn);
        B->speed *= speed;
        B->timeCurrent = CalculateMotionStartSeconds(phm->params.start_k, B->timeTotal);
        B = m_model->PlayCycle(2, M.mid, bMixIn);
        B->speed *= speed;
        B->timeCurrent = CalculateMotionStartSeconds(phm->params.start_k, B->timeTotal);
    }
    else if (hand == 1) // left hand
    {
        CBlend* B = m_model_2->PlayCycle(0, M.mid, bMixIn);
        B->speed *= speed;
        B->timeCurrent = CalculateMotionStartSeconds(phm->params.start_k, B->timeTotal);
        B = m_model_2->PlayCycle(1, M.mid, bMixIn);
        B->speed *= speed;
        B->timeCurrent = CalculateMotionStartSeconds(phm->params.start_k, B->timeTotal);
    }
    else if (hand == 2) // both hands
    {
        CBlend* B = m_model->PlayCycle(0, M.mid, bMixIn);
        B->speed *= speed;
        B->timeCurrent = CalculateMotionStartSeconds(phm->params.start_k, B->timeTotal);
        B = m_model_2->PlayCycle(0, M.mid, bMixIn);
        B->speed *= speed;
        B->timeCurrent = CalculateMotionStartSeconds(phm->params.start_k, B->timeTotal);
        B = m_model->PlayCycle(2, M.mid, bMixIn);
        B->speed *= speed;
        B->timeCurrent = CalculateMotionStartSeconds(phm->params.start_k, B->timeTotal);
        B = m_model_2->PlayCycle(1, M.mid, bMixIn);
        B->speed *= speed;
        B->timeCurrent = CalculateMotionStartSeconds(phm->params.start_k, B->timeTotal);
    }

    const CMotionDef* md;
    u32 length = motion_length(phm->params, M, md, m_model, speed);

    if (length > 0)
    {
        script_override_item = bOverride_item;

        m_bStopAtEndAnimIsRunning = true;
        script_anim_end = Device.dwTimeGlobal + length;
    }
    else
        m_bStopAtEndAnimIsRunning = false;

    updateMovementLayerState();

    return length;
}

void player_hud::script_anim_stop()
{
    u8 part = script_anim_part;
    script_anim_part = u8(-1);
    script_anim_item_model = nullptr;
    script_override_item = false;

    updateMovementLayerState();

    if (part != 2 && !m_attached_items[part])
        re_sync_anim(part + 1);
    else
        OnMovementChanged((ACTOR_DEFS::EMoveCommand)0);
}

u32 player_hud::motion_length_script(LPCSTR hud_section, LPCSTR anm_name, float speed)
{
    if (!pSettings->section_exist(hud_section))
    {
        Msg("! script motion section [%s] does not exist", hud_section);
        return 0;
    }

    IKinematicsAnimated* animatedHudItem = NULL;

    if (pSettings->line_exist(hud_section, "item_visual"))
    {
        ::Render->shader_option_hud_loading(true);
        animatedHudItem = ::Render->model_Create(pSettings->r_string(hud_section, "item_visual"))->dcast_PKinematicsAnimated();
        ::Render->shader_option_hud_loading(false);
    }

    player_hud_motion_container* pm = get_hand_motions(hud_section, animatedHudItem);
    if (!pm)
        return 0;

    player_hud_motion* phm = pm->find_motion(anm_name);
    if (!phm)
    {
        Msg("! script motion [%s] not found in section [%s]", anm_name, hud_section);
        return 0;
    }

    const CMotionDef* md;
    return motion_length(phm->params, phm->m_animations[0], md, m_model, speed);
}

void player_hud::update_script_item()
{
    Fvector ypr = item_pos[1];
    ypr.mul(PI / 180.f);
    m_attach_offset.setHPB(ypr.x, ypr.y, ypr.z);
    m_attach_offset.translate_over(item_pos[0]);

    calc_transform(m_attach_idx, m_attach_offset, m_item_pos);

    if (script_anim_item_model)
    {
        script_anim_item_model->UpdateTracks();
        script_anim_item_model->dcast_PKinematics()->CalculateBones_Invalidate();
        script_anim_item_model->dcast_PKinematics()->CalculateBones(TRUE);
    }
}

void player_hud::updateMovementLayerState()
{
    if (!m_movement_layers.size())
        return;

    CActor* pActor = Actor();

    if (!pActor)
        return;

    for (movement_layer* anm : m_movement_layers)
    {
        anm->Stop(false);
    }

    bool need_blend = (script_anim_part != u8(-1) 
            || (m_attached_items[0] && m_attached_items[0]->m_parent_hud_item->NeedBlendAnm()) 
            || (m_attached_items[1] && m_attached_items[1]->m_parent_hud_item->NeedBlendAnm()));

    if (pActor->AnyMove() && need_blend)
    {
        CEntity::SEntityState state;
        pActor->g_State(state);

        CWeapon* wep = nullptr;

        if (m_attached_items[0] && m_attached_items[0]->m_parent_hud_item->object().cast_weapon())
            wep = m_attached_items[0]->m_parent_hud_item->object().cast_weapon();

        if (wep && wep->IsZoomed())
            state.bCrouch ? m_movement_layers[eAimCrouch]->Play() : m_movement_layers[eAimWalk]->Play();
        else if (state.bCrouch)
            m_movement_layers[eCrouch]->Play();
        else if (state.bSprint)
            m_movement_layers[eSprint]->Play();
        else if (!isActorAccelerated(pActor->MovingState(), false))
            m_movement_layers[eWalk]->Play();
        else
            m_movement_layers[eRun]->Play();
    }
}


float player_hud::PlayBlendAnm(LPCSTR name, u8 part, float speed, float power, bool bLooped, bool no_restart, LPCSTR pivot_bone)
{
    for (script_layer* anm : m_script_layers)
    {
        if (!xr_strcmp(*anm->m_name, name))
        {
            if (!no_restart)
            {
                anm->anm->Stop();
                anm->blend_amount = 0.f;
                anm->blend.identity();
            }

            if (!anm->anm->IsPlaying())
                anm->anm->Play(bLooped);

            anm->anm->bLoop = bLooped;
            anm->m_part = part;
            anm->anm->Speed() = speed;
            anm->m_power = power;
            anm->active = true;
            anm->m_pivot_bone = pivot_bone;
            return (anm->anm->m_MParam.max_t - anm->anm->m_MParam.t_current) / anm->anm->Speed();
        }
    }

    script_layer* anm = xr_new<script_layer>(name, part, speed, power, bLooped, pivot_bone);
    m_script_layers.push_back(anm);
    return (anm->anm->m_MParam.max_t - anm->anm->m_MParam.t_current) / anm->anm->Speed();
}

void player_hud::StopBlendAnm(LPCSTR name, bool bForce)
{
    for (script_layer* anm : m_script_layers)
    {
        if (!xr_strcmp(*anm->m_name, name))
        {
            anm->Stop(bForce);
            return;
        }
    }
}

void player_hud::StopAllBlendAnms(bool bForce)
{
    for (script_layer* anm : m_script_layers)
    {
        anm->Stop(bForce);
    }
}

float player_hud::SetBlendAnmTime(LPCSTR name, float time)
{
    for (script_layer* anm : m_script_layers)
    {
        if (!xr_strcmp(*anm->m_name, name))
        {
            if (!anm->anm->IsPlaying())
                return 0;

            float speed = (anm->anm->m_MParam.max_t - anm->anm->m_MParam.t_current) / time;
            anm->anm->Speed() = speed;
            return speed;
        }
    }

    return 0;
}


player_hud_motion_container* player_hud::get_hand_motions(LPCSTR section, IKinematicsAnimated* animatedHudItem)
{
    for (hand_motions& phm : _m_hand_motions)
    {
        if (phm.section == section)
            return &phm.pm;
    }

    hand_motions& res = _m_hand_motions.emplace_back();
    res.section = section;
    res.pm.load(true, m_model, animatedHudItem, section);

    return &res.pm;
}
