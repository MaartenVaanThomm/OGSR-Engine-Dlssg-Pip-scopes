#include "stdafx.h"
#include <dinput.h>
#include <cmath>
#include "Actor.h"
#include "PipAds.h"
#include "Torch.h"
#include "trade.h"
#include "../xr_3da/camerabase.h"
#ifdef DEBUG
#include "PHDebug.h"
#endif
#include "hit.h"
#include "PHDestroyable.h"
#include "Car.h"
#include "HudManager.h"
#include "UIGameSP.h"
#include "inventory.h"
#include "level.h"
#include "game_cl_base.h"
#include "xr_level_controller.h"
#include "UsableScriptObject.h"
#include "clsid_game.h"
#include "actorcondition.h"
#include "actor_input_handler.h"
#include "string_table.h"
#include "UI/UIStatic.h"
#include "CharacterPhysicsSupport.h"
#include "InventoryBox.h"
#include "player_hud.h"
#include "HudItem.h"
#include "WeaponMagazined.h"
#include "../xr_3da/xr_input.h"
#include "CustomDetector.h"
#include "WeaponKnife.h"
#include "Missile.h"
#include "PDA.h"
#include "ui/UIPDAWnd.h"

bool g_bAutoClearCrouch = true;
extern int g_bHudAdjustMode;

void CActor::DrawSafePrimary()
{
    if (Remote() || !g_Alive() || m_holder || IsTalking() || m_input_external_handler ||
        !IsFocused() || active_cam() != eacFirstEye || !g_player_hud ||
        g_player_hud->script_anim_part != u8(-1) || g_player_hud->script_anim_item_model ||
        g_player_hud->script_anim_offset_factor > .001f ||
        (g_bHudAdjustMode && pInput->iGetAsyncKeyState(DIK_LSHIFT)))
        return;

    auto& inv = inventory();
    if (inv.GetActiveSlot() != NO_ACTIVE_SLOT || inv.GetNextActiveSlot() != NO_ACTIVE_SLOT)
        return;
    auto* primary = smart_cast<CWeapon*>(inv.ItemFromSlot(SECOND_WEAPON_SLOT));
    if (primary && (pipads::Firearm(primary) || primary->IsGrenadeMode()))
        inv.Activate(SECOND_WEAPON_SLOT,eSafePrimary);
}

void CActor::IR_OnKeyboardPress(int cmd)
{
    if (g_bHudAdjustMode && pInput->iGetAsyncKeyState(DIK_LSHIFT))
    {
        if (pInput->iGetAsyncKeyState(DIK_RETURN) || pInput->iGetAsyncKeyState(DIK_BACKSPACE) || pInput->iGetAsyncKeyState(DIK_DELETE))
            g_player_hud->tune(Ivector{});

        return;
    }

    if (Remote())
        return;

    //	if (conditions().IsSleeping())	return;
    if (IsTalking())
        return;
    if (m_input_external_handler && !m_input_external_handler->authorized(cmd))
        return;

    //	if (psCallbackFlags.test(CF_KEY_PRESS))
    //		callback(GameObject::eOnKeyPress)(cmd);

    if (cmd == kWPN_FIRE)
    {
        m_lowReadyFirePress = false;
        if (inventory().ActiveItem() && inventory().ActiveItem()->StopSprintOnFire())
        {
            mstate_wishful &= ~mcSprint;
        }
    }

    if (!g_Alive())
        return;

    if (!m_holder && (cmd == kSAFEMODE || cmd == kWPN_FIRE || cmd == kWPN_ZOOM ||
                      cmd == kWPN_RELOAD || cmd == kWPN_FUNC || cmd == kWPN_NEXT))
    {
        auto* gun = smart_cast<CWeapon*>(inventory().ActiveItem());
        if (cmd == kSAFEMODE)
        {
            if (active_cam() == eacFirstEye && gun && (pipads::Firearm(gun) ||
                (gun->IsGrenadeMode() && gun->lowReady.requested)) && gun->HudItemData() &&
                g_player_hud && g_player_hud->script_anim_part == u8(-1) && !g_player_hud->script_anim_item_model &&
                g_player_hud->script_anim_offset_factor <= .001f)
            {
                if ((gun->IsZoomed() || gun->IsCanted()) && !gun->IsPending() &&
                    (gun->GetState() == CHUDState::eIdle || gun->GetState() == CHUDState::eMagEmpty))
                    gun->OnZoomOut();
                gun->lowReady.Toggle(gun->CanLower());
                if (gun->GetState() == CHUDState::eIdle && (get_state() & mcSprint))
                    gun->PlayAnimIdle();
            }
            return;
        }
        if (gun && gun->lowReady.Active())
        {
            if (cmd == kWPN_FIRE && gun->lowReady.RaiseForFire())
            {
                m_lowReadyFirePress = true;
                return;
            }
            gun->lowReady.requested = false;
        }
    }

    if (m_holder && kUSE != cmd)
    {
        m_holder->OnKeyboardPress(cmd);
        if (m_holder->allowWeapon() && inventory().Action(cmd, CMD_START))
            return;
        return;
    }
    else if (inventory().Action(cmd, CMD_START))
        return;

    switch (cmd)
    {
    case kJUMP: {
        mstate_wishful |= mcJump;
    }
    break;
    case kCROUCH_TOGGLE: {
        g_bAutoClearCrouch = !g_bAutoClearCrouch;
        if (!g_bAutoClearCrouch)
            mstate_wishful |= mcCrouch;
    }
    break;
    case kSPRINT_TOGGLE: {
        if (mstate_wishful & mcSprint)
            mstate_wishful &= ~mcSprint;
        else
            mstate_wishful |= mcSprint;
    }
    break;
    case kCAM_1: cam_Set(eacFirstEye); break;
    case kCAM_2: cam_Set(eacLookAt); break;
    case kCAM_3: cam_Set(eacFreeLook); break;
    case kNIGHT_VISION:
    case kTORCH: {
        auto act_it = inventory().ActiveItem();
        auto active_hud = smart_cast<CHudItem*>(act_it);
        if (active_hud && active_hud->GetState() != CHudItem::eIdle && Core.Features.test(xrCore::Feature::busy_actor_restrictions))
            return;
        auto pTorch = smart_cast<CTorch*>(inventory().ItemFromSlot(TORCH_SLOT));
        if (pTorch && !smart_cast<CWeaponMagazined*>(act_it) && !smart_cast<CWeaponKnife*>(act_it) && !smart_cast<CMissile*>(act_it))
            cmd == kNIGHT_VISION ? pTorch->SwitchNightVision() : pTorch->Switch();
    }
    break;
    case kWPN_8: {
        if (auto det = smart_cast<CCustomDetector*>(inventory().ItemFromSlot(DETECTOR_SLOT)))
            det->ToggleDetector(g_player_hud->attached_item(0) != nullptr);
    }
    break;
    case kUSE: ActorUse(); break;
    case kDROP:
        b_DropActivated = TRUE;
        f_DropPower = 0;
        break;
    case kNEXT_SLOT: {
        OnNextWeaponSlot();
    }
    break;
    case kPREV_SLOT: {
        OnPrevWeaponSlot();
    }
    break;

    case kUSE_BANDAGE:
    case kUSE_MEDKIT: {
        auto active_hud = smart_cast<CHudItem*>(inventory().ActiveItem());
        if (active_hud && active_hud->GetState() != CHudItem::eIdle && Core.Features.test(xrCore::Feature::busy_actor_restrictions))
            return;

        if (!(GetTrade()->IsInTradeState()))
        {
            PIItem itm = inventory().item((cmd == kUSE_BANDAGE) ? CLSID_IITEM_BANDAGE : CLSID_IITEM_MEDKIT);
            if (itm)
            {
                inventory().Eat(itm);
                SDrawStaticStruct* _s = HUD().GetUI()->UIGame()->AddCustomStatic("item_used", true);
                _s->m_endTime = Device.fTimeGlobal + 3.0f; // 3sec
                string1024 str;
                strconcat(sizeof(str), str, *CStringTable().translate("st_item_used"), ": ", itm->Name());
                _s->wnd()->SetText(str);
            }
        }
    }
    break;
    }
}
void CActor::IR_OnMouseWheel(int direction)
{
    if (g_bHudAdjustMode)
    {
        g_player_hud->tune(Ivector{0, 0, direction});
        return;
    }

    //	if (psCallbackFlags.test(CF_MOUSE_WHEEL_ROT))
    //		this->callback(GameObject::eOnMouseWheel)(direction);

    if (inventory().Action((direction > 0) ? kWPN_ZOOM_DEC : kWPN_ZOOM_INC, CMD_START))
        return;

    if (psActorFlags.test(AF_MOUSE_WHEEL_SWITCH_SLOTS))
    {
        if (direction > 0)
            OnNextWeaponSlot();
        else
            OnPrevWeaponSlot();
    }
    else
    {
        if (direction > 0)
            inventory().Action(kWPN_FIREMODE_NEXT, CMD_START | CMD_OPT);
        else
            inventory().Action(kWPN_FIREMODE_PREV, CMD_START | CMD_OPT);
    }
}
void CActor::IR_OnKeyboardRelease(int cmd)
{
    if (cmd == kSAFEMODE) return;
    if (cmd == kWPN_FIRE && m_lowReadyFirePress)
    {
        m_lowReadyFirePress = false;
        return;
    }
    if (g_bHudAdjustMode && pInput->iGetAsyncKeyState(DIK_LSHIFT))
        return;

    if (Remote())
        return;

    //	if (conditions().IsSleeping())	return;
    if (m_input_external_handler && !m_input_external_handler->authorized(cmd))
        return;

    if (g_Alive())
    {
        //		int dik = get_action_dik((EGameActions)cmd);
        //		if ((dik != DIK_LALT) && (dik != DIK_RALT) && (dik != DIK_F4) /*&& psCallbackFlags.test(CF_KEY_RELEASE)*/)
        //			this->callback(GameObject::eOnKeyRelease)(cmd);
        if (cmd == kUSE)
            PickupModeOff();

        if (m_holder)
        {
            m_holder->OnKeyboardRelease(cmd);

            if (m_holder->allowWeapon() && inventory().Action(cmd, CMD_STOP))
                return;
            return;
        }
        else if (inventory().Action(cmd, CMD_STOP))
            return;

        switch (cmd)
        {
        case kJUMP: mstate_wishful &= ~mcJump; break;
        case kDROP:
            if (GAME_PHASE_INPROGRESS == Game().Phase())
                g_PerformDrop();
            break;
        case kCROUCH: g_bAutoClearCrouch = true;
        }
    }
}

void CActor::IR_OnKeyboardHold(int cmd)
{
    if (g_bHudAdjustMode && pInput->iGetAsyncKeyState(DIK_LSHIFT))
    {
        if (pInput->iGetAsyncKeyState(DIK_UP))
            g_player_hud->tune(Ivector{0, -1, 0});
        else if (pInput->iGetAsyncKeyState(DIK_DOWN))
            g_player_hud->tune(Ivector{0, 1, 0});
        else if (pInput->iGetAsyncKeyState(DIK_LEFT))
            g_player_hud->tune(Ivector{-1, 0, 0});
        else if (pInput->iGetAsyncKeyState(DIK_RIGHT))
            g_player_hud->tune(Ivector{1, 0, 0});
        else if (pInput->iGetAsyncKeyState(DIK_PGUP))
            g_player_hud->tune(Ivector{0, 0, 1});
        else if (pInput->iGetAsyncKeyState(DIK_PGDN))
            g_player_hud->tune(Ivector{0, 0, -1});
        return;
    }

    if (Remote() || !g_Alive())
        return;
    //	if (conditions().IsSleeping())				return;
    if (m_input_external_handler && !m_input_external_handler->authorized(cmd))
        return;
    if (IsTalking())
        return;

    //	int dik = get_action_dik((EGameActions)cmd);
    //	if ((dik != DIK_LALT) && (dik != DIK_RALT) && (dik != DIK_F4)/* && psCallbackFlags.test(CF_KEY_HOLD)*/)
    //		this->callback(GameObject::eOnKeyHold)(cmd);

    if (m_holder)
    {
        m_holder->OnKeyboardHold(cmd);
        return;
    }

    float LookFactor = GetLookFactor();
    switch (cmd)
    {
    case kUP:
    case kDOWN: cam_Active()->Move((cmd == kUP) ? kDOWN : kUP, 0, LookFactor); break;
    case kSHOWHUD:
    case kHIDEHUD: cam_Active()->Move(cmd); break;
    case kLEFT:
    case kRIGHT:
        if (eacFreeLook != cam_active)
            cam_Active()->Move(cmd, 0, LookFactor);
        break;

    case kACCEL: mstate_wishful |= mcAccel; break;
    case kL_STRAFE: mstate_wishful |= mcLStrafe; break;
    case kR_STRAFE: mstate_wishful |= mcRStrafe; break;
    case kL_LOOKOUT: mstate_wishful |= mcLLookout; break;
    case kR_LOOKOUT: mstate_wishful |= mcRLookout; break;
    case kFWD: mstate_wishful |= mcFwd; break;
    case kBACK: mstate_wishful |= mcBack; break;
    case kCROUCH: mstate_wishful |= mcCrouch; break;
    }
}

void CActor::IR_OnMouseMove(int dx, int dy)
{
    if (g_bHudAdjustMode)
    {
        g_player_hud->tune(Ivector{dx, dy, 0});
        return;
    }

    PIItem iitem = inventory().ActiveItem();
    if (iitem && iitem->cast_hud_item())
        iitem->cast_hud_item()->ResetSubStateTime();

    if (Remote())
        return;
    //	if (conditions().IsSleeping())	return;

    //	if (psCallbackFlags.test(CF_MOUSE_MOVE))
    //		this->callback(GameObject::eOnMouseMove)(dx, dy);

    if (m_holder)
    {
        m_holder->OnMouseMove(dx, dy);
        return;
    }

    const float loose = !m_input_external_handler && cam_Active() == cam_FirstEye() && IsFocused() ?
        pipads::LookWeight(this) : 0.f;
    // Keep binocular FOV scaling. Only interpolate the gain when switching
    // ownership, never the mouse displacement or the control direction.
    const float gain = (loose < 1.f ? (1.f-loose)/GetLookFactor() : 0.f) +
        loose*pipads::UnarmedSensitivity(g_unarmed_sens);

    extern int ps_r_3dss_pip;
    extern float ps_r_3dss_pip_zoom_sens;
    extern float g_3dss_pip_input_fov;
    CCameraBase* C = cameras[cam_active];
    extern float g_3dss_pip_aim_k; // [PiP okular v4] czulosc zmienia sie plynnie razem z ruchem broni do oka
    const float pip_fov = g_fov + (g_3dss_pip_input_fov - g_fov) * ps_r_3dss_pip_zoom_sens * g_3dss_pip_aim_k;
    const float eff_fov = (ps_r_3dss_pip && g_3dss_pip_input_fov > 1.f) ? pip_fov : C->f_fov;
    const float scale = (eff_fov / g_fov) * psMouseSens * psMouseSensScale / 50.f * gain;
    const float beforeYaw = C->yaw, beforePitch = C->pitch;
    if (dx)
    {
        float d = float(dx) * scale;
        cam_Active()->Move((d < 0) ? kLEFT : kRIGHT, _abs(d));
    }
    if (dy)
    {
        float d = ((psMouseInvert.test(1)) ? -1 : 1) * float(dy) * scale * 3.f / 4.f;
        cam_Active()->Move((d > 0) ? kUP : kDOWN, _abs(d));
    }
    // Observe the actual angle after clamping. Never hold or rescale input.
    if (C == cam_FirstEye() && IsFocused())
        pipads::Mouse(dx,dy,std::remainder(C->yaw-beforeYaw,float(PI_MUL_2)),C->pitch-beforePitch);
}

bool CActor::use_Holder(CHolderCustom* holder)
{
    if (m_holder)
    {
        bool b = false;
        CGameObject* holderGO = smart_cast<CGameObject*>(m_holder);

        if (smart_cast<CCar*>(holderGO))
            b = use_Vehicle(0);
        else if (holderGO->CLS_ID == CLSID_OBJECT_W_MOUNTED || holderGO->CLS_ID == CLSID_OBJECT_W_STATMGUN)
            b = use_MountedWeapon(0);

        if (inventory().ActiveItem())
        {
            CHudItem* hi = smart_cast<CHudItem*>(inventory().ActiveItem());
            if (hi)
                hi->OnAnimationEnd(hi->GetState());
        }

        return b;
    }
    else
    {
        bool b = false;
        CGameObject* holderGO = smart_cast<CGameObject*>(holder);
        if (smart_cast<CCar*>(holder))
            b = use_Vehicle(holder);

        if (holderGO->CLS_ID == CLSID_OBJECT_W_MOUNTED || holderGO->CLS_ID == CLSID_OBJECT_W_STATMGUN)
            b = use_MountedWeapon(holder);

        if (b)
        { // used succesfully
            // switch off torch...
            CAttachableItem* I = CAttachmentOwner::attachedItem(CLSID_DEVICE_TORCH);
            if (I)
            {
                CTorch* torch = smart_cast<CTorch*>(I);
                if (torch)
                    torch->Switch(false);
            }
        }

        if (inventory().ActiveItem())
        {
            CHudItem* hi = smart_cast<CHudItem*>(inventory().ActiveItem());
            if (hi)
                hi->OnAnimationEnd(hi->GetState());
        }

        return b;
    }
}

extern bool g_bDisableAllInput;

void CActor::ActorUse()
{
    auto pGameSP = smart_cast<CUIGameSP*>(HUD().GetUI()->UIGame());
    if (auto Pda = GetPDA(); Pda && Pda->Is3DPDA() && psActorFlags.test(AF_3D_PDA) && pGameSP->PdaMenu->IsShown())
        return;

    auto active_hud = smart_cast<CHudItem*>(inventory().ActiveItem());
    if (active_hud && active_hud->GetState() != CHudItem::eIdle && Core.Features.test(xrCore::Feature::busy_actor_restrictions))
        return;

    if (g_bDisableAllInput || HUD().GetUI()->MainInputReceiver())
        return;

    if (m_holder)
    {
        CGameObject* GO = smart_cast<CGameObject*>(m_holder);
        NET_Packet P;
        CGameObject::u_EventGen(P, GEG_PLAYER_DETACH_HOLDER, ID());
        P.w_u32(GO->ID());
        CGameObject::u_EventSend(P);
        return;
    }

    if (character_physics_support()->movement()->PHCapture())
    {
        character_physics_support()->movement()->PHReleaseObject();
        return;
    }

    if (m_pUsableObject)
    {
        m_pUsableObject->use(this);
        if (g_bDisableAllInput || HUD().GetUI()->MainInputReceiver())
            return;
    }

    if (m_pInvBoxWeLookingAt && m_pInvBoxWeLookingAt->object().nonscript_usable() && m_pInvBoxWeLookingAt->IsOpened())
    {
        // если контейнер открыт
        CUIGameSP* pGameSP = smart_cast<CUIGameSP*>(HUD().GetUI()->UIGame());
        if (pGameSP)
            pGameSP->StartCarBody(this, m_pInvBoxWeLookingAt);
        return;
    }

    else if (!m_pUsableObject || m_pUsableObject->nonscript_usable())
    {
        if (m_pPersonWeLookingAt)
        {
            CEntityAlive* pEntityAliveWeLookingAt = smart_cast<CEntityAlive*>(m_pPersonWeLookingAt);
            VERIFY(pEntityAliveWeLookingAt);
            if (pEntityAliveWeLookingAt->g_Alive())
            {
                TryToTalk();
                return;
            }
            //обыск трупа
            else if (!pInput->iGetAsyncKeyState(DIK_LSHIFT))
            {
                //только если находимся в режиме single
                CUIGameSP* pGameSP = smart_cast<CUIGameSP*>(HUD().GetUI()->UIGame());
                if (pGameSP)
                    pGameSP->StartCarBody(this, m_pPersonWeLookingAt);
                return;
            }
        }

        collide::rq_result& RQ = HUD().GetCurrentRayQuery();
        CPhysicsShellHolder* object = smart_cast<CPhysicsShellHolder*>(RQ.O);
        if (object && object->getVisible())
        {
            if (pInput->iGetAsyncKeyState(DIK_LSHIFT))
            {
                if (object->ActorCanCapture())
                {
                    // Msg("--[%s] Actor Captured object: [%s]", __FUNCTION__, object->cName().c_str());
                    character_physics_support()->movement()->PHCaptureObject(object, (u16)RQ.element);

                    return;
                }
            }
            else if (smart_cast<CHolderCustom*>(object) && RQ.range < inventory().GetTakeDist())
            {
                NET_Packet P;
                CGameObject::u_EventGen(P, GEG_PLAYER_ATTACH_HOLDER, ID());
                P.w_u32(object->ID());
                CGameObject::u_EventSend(P);

                return;
            }
        }
    }

    PickupModeOn();

    /*if (g_Alive())
        PickupModeUpdate();*/

    PickupModeUpdate_COD();
}

BOOL CActor::HUDview() const { return IsFocused() && (cam_active == eacFirstEye) && ((!m_holder) || (m_holder && m_holder->allowWeapon() && m_holder->HUDView())); }

// void CActor::IR_OnMousePress(int btn)
constexpr u32 SlotsToCheck[] = {
    KNIFE_SLOT, // 0
    FIRST_WEAPON_SLOT, // 1
    SECOND_WEAPON_SLOT, // 2
    GRENADE_SLOT, // 3
    APPARATUS_SLOT, // 4
    BOLT_SLOT, // 5
    PDA_SLOT,
};

void CActor::OnNextWeaponSlot()
{
    u32 ActiveSlot = inventory().GetActiveSlot();
    if (ActiveSlot == NO_ACTIVE_SLOT)
        ActiveSlot = inventory().GetPrevActiveSlot();

    if (ActiveSlot == NO_ACTIVE_SLOT)
        ActiveSlot = KNIFE_SLOT;

    constexpr u32 NumSlotsToCheck = sizeof(SlotsToCheck) / sizeof(u32);
    u32 CurSlot = 0;

    for (; CurSlot < NumSlotsToCheck; CurSlot++)
        if (SlotsToCheck[CurSlot] == ActiveSlot)
            break;

    if (CurSlot >= NumSlotsToCheck)
        return;

    for (u32 i = CurSlot + 1; i < NumSlotsToCheck; i++)
    {
        if (inventory().ItemFromSlot(SlotsToCheck[i]))
        {
            if (SlotsToCheck[i] == PDA_SLOT)
                IR_OnKeyboardPress(kACTIVE_JOBS);
            else
                IR_OnKeyboardPress(kWPN_1 + i);
            return;
        }
    }
}

void CActor::OnPrevWeaponSlot()
{
    u32 ActiveSlot = inventory().GetActiveSlot();
    if (ActiveSlot == NO_ACTIVE_SLOT)
        ActiveSlot = inventory().GetPrevActiveSlot();

    if (ActiveSlot == NO_ACTIVE_SLOT)
        ActiveSlot = KNIFE_SLOT;

    constexpr u32 NumSlotsToCheck = sizeof(SlotsToCheck) / sizeof(u32);
    u32 CurSlot = 0;

    for (; CurSlot < NumSlotsToCheck; CurSlot++)
        if (SlotsToCheck[CurSlot] == ActiveSlot)
            break;

    if (CurSlot >= NumSlotsToCheck)
        return;

    for (s32 i = s32(CurSlot - 1); i >= 0; i--)
    {
        if (inventory().ItemFromSlot(SlotsToCheck[i]))
        {
            if (SlotsToCheck[i] == PDA_SLOT)
                IR_OnKeyboardPress(kACTIVE_JOBS);
            else
                IR_OnKeyboardPress(kWPN_1 + i);
            return;
        }
    }
}

float CActor::GetLookFactor()
{
    if (m_input_external_handler)
        return m_input_external_handler->mouse_scale_factor();

    float factor = 1.f;

    PIItem pItem = inventory().ActiveItem();

    if (pItem)
        factor *= pItem->GetControlInertionFactor();

    VERIFY(!fis_zero(factor));

    return factor;
}

void CActor::set_input_external_handler(CActorInputHandler* handler)
{
    // clear state
    if (handler)
        mstate_wishful = 0;

    // release fire button
    if (handler)
        IR_OnKeyboardRelease(kWPN_FIRE);

    // set handler
    m_input_external_handler = handler;
}
