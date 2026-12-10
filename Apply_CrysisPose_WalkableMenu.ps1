# Apply_CrysisPose_WalkableMenu.ps1
# Dodaje do silnika OGSR-Fork (6 plikow C++ w xrGame):
#   1) Walkable Dialog (CUIDialogWnd::SetAllowMovement):
#      - Odblokowuje WYLACZNIE ruch postaci (WASD, kucanie, chod, sprint, skok, wychylenie) przy otwartym menu z kursorem.
#      - Obracanie kamery mysza, strzelanie (LPM), celowanie (PPM), zmiana broni (1-6), przeladowanie i inne akcje sa zablokowane.
#   2) Proceduralna poza broni w stylu Crysis 2 (CUIDialogWnd::SetWeaponInspectPose):
#      - Plynne (cubic smoothstep) przekrecenie broni i obu rak wokol komory zamkowej (lufa po skosie w gore-lewo na godz. 11).
#      - Wygaszenie kolizji nearwall i animacji sprintu broni podczas inspekcji (mozna biec/sprintowac z uniesiona bronia!).
#      - Pelna regulacja w locie przez komendy konsoli (~):
#        g_attach_pose_enable (0/1), g_attach_pose_yaw (-38), g_attach_pose_pitch (-26), g_attach_pose_roll (-20),
#        g_attach_pose_x (0.01), g_attach_pose_y (0.07), g_attach_pose_z (0.11),
#        g_attach_pose_pivot_z (0.40), g_attach_pose_speed (8.0)
#
# W 100% bezkonfliktowy z True PiP Scopes oraz DLSS-G!
# Tworzy automatyczny, datowany backup 6 plikow z Restore_Backup.ps1 przed wprowadzeniem jakichkolwiek zmian.

$ErrorActionPreference = "Stop"

$repo = "C:\Users\Maarten\OGSR-Fork"
if (-not (Test-Path -LiteralPath (Join-Path $repo "ogsr_engine\xrGame"))) {
    throw "Nie znaleziono katalogu repozytorium: $repo"
}

$enc = [System.Text.Encoding]::GetEncoding(28591)

$patches = @(
    @{
        File = "ogsr_engine\xrGame\ui\UIDialogWnd.h"
        Edits = @(
            @{
                Name = "Add m_bAllowMovement and m_bWeaponInspectPose to CUIDialogWnd"
                Find = @'
    bool m_bWorkInPause;
    CUIDialogWnd();
'@
                Replace = @'
    bool m_bWorkInPause;
    bool m_bAllowMovement;
    bool m_bWeaponInspectPose;
    CUIDialogWnd();
'@
            },
            @{
                Name = "Expose StopAnyMove override + SetAllowMovement / SetWeaponInspectPose"
                Find = @'
    virtual bool StopAnyMove() { return true; }
    virtual bool NeedCursor() const { return true; }
'@
                Replace = @'
    virtual bool StopAnyMove() { return !m_bAllowMovement; }
    void SetAllowMovement(bool b) { m_bAllowMovement = b; }
    bool GetAllowMovement() const { return m_bAllowMovement; }
    void SetWeaponInspectPose(bool b) { m_bWeaponInspectPose = b; }
    bool UseWeaponInspectPose() const { return m_bWeaponInspectPose; }
    virtual bool NeedCursor() const { return true; }
'@
            }
        )
    },
    @{
        File = "ogsr_engine\xrGame\ui\UIDialogWnd.cpp"
        Edits = @(
            @{
                Name = "Init m_bAllowMovement/m_bWeaponInspectPose and add strict movement-only action whitelist"
                Find = @'
CUIDialogWnd::CUIDialogWnd()
{
    m_pHolder = NULL;
    m_bWorkInPause = false;
    Hide();
}
'@
                Replace = @'
static bool is_dialog_movement_action(EGameActions act)
{
    switch (act)
    {
    case kFWD:
    case kBACK:
    case kL_STRAFE:
    case kR_STRAFE:
    case kCROUCH:
    case kACCEL:
    case kSPRINT_TOGGLE:
    case kJUMP:
    case kL_LOOKOUT:
    case kR_LOOKOUT:
        return true;
    default:
        return false;
    }
}

CUIDialogWnd::CUIDialogWnd()
{
    m_pHolder = NULL;
    m_bWorkInPause = false;
    m_bAllowMovement = false;
    m_bWeaponInspectPose = false;
    Hide();
}
'@
            },
            @{
                Name = "Filter IR_OnKeyboardHold strictly to WASD/crouch/jump/sprint when m_bAllowMovement is set"
                Find = @'
    if (!StopAnyMove() && g_pGameLevel)
    {
        CObject* O = Level().CurrentEntity();
        if (O)
        {
            IInputReceiver* IR = smart_cast<IInputReceiver*>(smart_cast<CGameObject*>(O));
            if (!IR)
                return (false);
            IR->IR_OnKeyboardHold(get_binded_action(dik));
        }
    }
    return false;
'@
                Replace = @'
    if (!StopAnyMove() && g_pGameLevel)
    {
        const EGameActions act = get_binded_action(dik);
        if (!m_bAllowMovement || is_dialog_movement_action(act))
        {
            CObject* O = Level().CurrentEntity();
            if (O)
            {
                IInputReceiver* IR = smart_cast<IInputReceiver*>(smart_cast<CGameObject*>(O));
                if (!IR)
                    return (false);
                IR->IR_OnKeyboardHold(act);
            }
        }
    }
    return m_bAllowMovement;
'@
            },
            @{
                Name = "Filter IR_OnKeyboardPress: block mouse fire/zoom and allow strictly movement actions when m_bAllowMovement is set"
                Find = @'
    if (dik == MOUSE_1 || dik == MOUSE_2 || dik == MOUSE_3)
    {
        Fvector2 cp = GetUICursor()->GetCursorPosition();
        EUIMessages action = (dik == MOUSE_1) ? WINDOW_LBUTTON_DOWN : (dik == MOUSE_2) ? WINDOW_RBUTTON_DOWN : WINDOW_CBUTTON_DOWN;
        if (action == WINDOW_LBUTTON_DOWN)
        {
            u32 dwCurTime = Device.dwTimeContinual;
            if (dwCurTime - m_dwLastClickTime < DOUBLE_CLICK_TIME)
                action = WINDOW_LBUTTON_DB_CLICK;
            m_dwLastClickTime = dwCurTime;
        }
        if (OnMouse(cp.x, cp.y, action))
            return true;
    }

    if (OnKeyboard(dik, WINDOW_KEY_PRESSED))
        return true;

    if (!StopAnyMove() && g_pGameLevel)
    {
        CObject* O = Level().CurrentEntity();
        if (O)
        {
            IInputReceiver* IR = smart_cast<IInputReceiver*>(smart_cast<CGameObject*>(O));
            if (!IR)
                return (false);
            IR->IR_OnKeyboardPress(get_binded_action(dik));
        }
    }
    return false;
'@
                Replace = @'
    if (dik == MOUSE_1 || dik == MOUSE_2 || dik == MOUSE_3)
    {
        Fvector2 cp = GetUICursor()->GetCursorPosition();
        EUIMessages action = (dik == MOUSE_1) ? WINDOW_LBUTTON_DOWN : (dik == MOUSE_2) ? WINDOW_RBUTTON_DOWN : WINDOW_CBUTTON_DOWN;
        if (action == WINDOW_LBUTTON_DOWN)
        {
            u32 dwCurTime = Device.dwTimeContinual;
            if (dwCurTime - m_dwLastClickTime < DOUBLE_CLICK_TIME)
                action = WINDOW_LBUTTON_DB_CLICK;
            m_dwLastClickTime = dwCurTime;
        }
        if (OnMouse(cp.x, cp.y, action) || m_bAllowMovement)
            return true;
    }

    if (OnKeyboard(dik, WINDOW_KEY_PRESSED))
        return true;

    if (!StopAnyMove() && g_pGameLevel)
    {
        const EGameActions act = get_binded_action(dik);
        if (!m_bAllowMovement || is_dialog_movement_action(act))
        {
            CObject* O = Level().CurrentEntity();
            if (O)
            {
                IInputReceiver* IR = smart_cast<IInputReceiver*>(smart_cast<CGameObject*>(O));
                if (!IR)
                    return (false);
                IR->IR_OnKeyboardPress(act);
            }
        }
    }
    return m_bAllowMovement;
'@
            },
            @{
                Name = "Filter IR_OnKeyboardRelease strictly to movement actions when m_bAllowMovement is set"
                Find = @'
    if (dik == MOUSE_1 || dik == MOUSE_2 || dik == MOUSE_3)
    {
        Fvector2 cp = GetUICursor()->GetCursorPosition();
        EUIMessages action = (dik == MOUSE_1) ? WINDOW_LBUTTON_UP : (dik == MOUSE_2) ? WINDOW_RBUTTON_UP : WINDOW_CBUTTON_UP;
        if (OnMouse(cp.x, cp.y, action))
            return true;
    }

    if (OnKeyboard(dik, WINDOW_KEY_RELEASED))
        return true;

    if (!StopAnyMove() && g_pGameLevel)
    {
        CObject* O = Level().CurrentEntity();
        if (O)
        {
            IInputReceiver* IR = smart_cast<IInputReceiver*>(smart_cast<CGameObject*>(O));
            if (!IR)
                return (false);
            IR->IR_OnKeyboardRelease(get_binded_action(dik));
        }
    }
    return false;
'@
                Replace = @'
    if (dik == MOUSE_1 || dik == MOUSE_2 || dik == MOUSE_3)
    {
        Fvector2 cp = GetUICursor()->GetCursorPosition();
        EUIMessages action = (dik == MOUSE_1) ? WINDOW_LBUTTON_UP : (dik == MOUSE_2) ? WINDOW_RBUTTON_UP : WINDOW_CBUTTON_UP;
        if (OnMouse(cp.x, cp.y, action) || m_bAllowMovement)
            return true;
    }

    if (OnKeyboard(dik, WINDOW_KEY_RELEASED))
        return true;

    if (!StopAnyMove() && g_pGameLevel)
    {
        const EGameActions act = get_binded_action(dik);
        if (!m_bAllowMovement || is_dialog_movement_action(act))
        {
            CObject* O = Level().CurrentEntity();
            if (O)
            {
                IInputReceiver* IR = smart_cast<IInputReceiver*>(smart_cast<CGameObject*>(O));
                if (!IR)
                    return (false);
                IR->IR_OnKeyboardRelease(act);
            }
        }
    }
    return m_bAllowMovement;
'@
            }
        )
    },
    @{
        File = "ogsr_engine\xrGame\ui\UIWindow_script.cpp"
        Edits = @(
            @{
                Name = "Export SetAllowMovement and SetWeaponInspectPose to Lua CUIDialogWnd"
                Find = 'class_<CUIDialogWnd, CUIWindow>("CUIDialogWnd").def("GetHolder", &CUIDialogWnd::GetHolder).def("SetHolder", &CUIDialogWnd::SetHolder),'
                Replace = @'
class_<CUIDialogWnd, CUIWindow>("CUIDialogWnd")
                  .def("GetHolder", &CUIDialogWnd::GetHolder)
                  .def("SetHolder", &CUIDialogWnd::SetHolder)
                  .def("SetAllowMovement", &CUIDialogWnd::SetAllowMovement)
                  .def("GetAllowMovement", &CUIDialogWnd::GetAllowMovement)
                  .def("SetWeaponInspectPose", &CUIDialogWnd::SetWeaponInspectPose)
                  .def("UseWeaponInspectPose", &CUIDialogWnd::UseWeaponInspectPose),
'@
            }
        )
    },
    @{
        File = "ogsr_engine\xrGame\console_commands.cpp"
        Edits = @(
            @{
                Name = "Register Crysis 2 weapon inspect pose live-tuning console commands"
                Find = '    CMD3(CCC_Mask, "g_3d_scopes", &psActorFlags, AF_3D_SCOPES);'
                Replace = @'
    CMD3(CCC_Mask, "g_3d_scopes", &psActorFlags, AF_3D_SCOPES);

    extern int g_attach_pose_enable;
    extern float g_attach_pose_yaw;
    extern float g_attach_pose_pitch;
    extern float g_attach_pose_roll;
    extern float g_attach_pose_x;
    extern float g_attach_pose_y;
    extern float g_attach_pose_z;
    extern float g_attach_pose_pivot_z;
    extern float g_attach_pose_speed;
    CMD4(CCC_Integer, "g_attach_pose_enable", &g_attach_pose_enable, 0, 1);
    CMD4(CCC_Float, "g_attach_pose_yaw", &g_attach_pose_yaw, -90.f, 90.f);
    CMD4(CCC_Float, "g_attach_pose_pitch", &g_attach_pose_pitch, -90.f, 90.f);
    CMD4(CCC_Float, "g_attach_pose_roll", &g_attach_pose_roll, -90.f, 90.f);
    CMD4(CCC_Float, "g_attach_pose_x", &g_attach_pose_x, -0.5f, 0.5f);
    CMD4(CCC_Float, "g_attach_pose_y", &g_attach_pose_y, -0.5f, 0.5f);
    CMD4(CCC_Float, "g_attach_pose_z", &g_attach_pose_z, -0.5f, 0.5f);
    CMD4(CCC_Float, "g_attach_pose_pivot_z", &g_attach_pose_pivot_z, 0.0f, 1.0f);
    CMD4(CCC_Float, "g_attach_pose_speed", &g_attach_pose_speed, 1.0f, 25.0f);
'@
            }
        )
    },
    @{
        File = "ogsr_engine\xrGame\player_hud.cpp"
        Edits = @(
            @{
                Name = "Include HUDManager.h and UIDialogWnd.h + define Crysis 2 pose parameters"
                Find = @'
#include "level.h"
#include "weapon.h"

player_hud* g_player_hud{};
'@
                Replace = @'
#include "level.h"
#include "weapon.h"
#include "HUDManager.h"
#include "ui/UIDialogWnd.h"

player_hud* g_player_hud{};

int g_attach_pose_enable{1};
bool g_attach_pose_active{false};
float g_attach_pose_blend{0.f};
float g_attach_pose_yaw{-38.f};
float g_attach_pose_pitch{-26.f};
float g_attach_pose_roll{-20.f};
float g_attach_pose_x{0.01f};
float g_attach_pose_y{0.07f};
float g_attach_pose_z{0.11f};
float g_attach_pose_pivot_z{0.40f};
float g_attach_pose_speed{8.0f};
'@
            },
            @{
                Name = "Apply smooth procedural Crysis 2 weapon customization pose in player_hud::update"
                Find = @'
    m_transform.mul(trans, m_attach_offset);
    m_transform_2.mul(trans_2, m_attach_offset_2);
'@
                Replace = @'
    if (need_update_collision_local)
    {
        bool want_pose = false;
        if (g_attach_pose_enable && g_pGameLevel && g_hud && HUD().GetUI())
        {
            CUIDialogWnd* mir = HUD().GetUI()->MainInputReceiver();
            if (mir && mir->IsShown() && mir->UseWeaponInspectPose() && m_attached_items[0] && m_attached_items[0]->m_parent_hud_item)
            {
                if (auto* wpn = smart_cast<CWeapon*>(m_attached_items[0]->m_parent_hud_item); wpn && !wpn->IsZoomed())
                    want_pose = true;
            }
        }
        g_attach_pose_active = want_pose;

        const float step = Device.fTimeDelta * clampr(g_attach_pose_speed, 1.f, 25.f);
        if (want_pose)
            g_attach_pose_blend += step;
        else
            g_attach_pose_blend -= step;
        clamp(g_attach_pose_blend, 0.f, 1.f);
    }

    if (g_attach_pose_blend > EPS)
    {
        // Smooth cubic ease-in/out (Crysis 2 style rigid camera-space tilt around weapon receiver pivot)
        const float b = g_attach_pose_blend;
        const float t = b * b * (3.f - 2.f * b);

        Fmatrix M_pose, tmp;
        M_pose.rotateZ(deg2rad(g_attach_pose_roll * t));
        tmp.rotateX(deg2rad(g_attach_pose_pitch * t));
        M_pose.mulA_43(tmp);
        tmp.rotateY(deg2rad(g_attach_pose_yaw * t));
        M_pose.mulA_43(tmp);

        const Fvector pivot{0.10f, -0.10f, g_attach_pose_pivot_z};
        const Fvector pos_off{g_attach_pose_x * t, g_attach_pose_y * t, g_attach_pose_z * t};
        Fvector rP;
        M_pose.transform_dir(rP, pivot);
        M_pose.c.set(pivot).add(pos_off).sub(rP);

        trans.mulB_43(M_pose);
        trans_2.mulB_43(M_pose);
    }

    m_transform.mul(trans, m_attach_offset);
    m_transform_2.mul(trans_2, m_attach_offset_2);
'@
            }
        )
    },
    @{
        File = "ogsr_engine\xrGame\HudItem.cpp"
        Edits = @(
            @{
                Name = "Keep weapon raised in Crysis 2 pose even while sprinting"
                Find = @'
        if (auto pActor = smart_cast<CActor*>(object().H_Parent()))
        {
            const u32 State = pActor->get_state();
            if (State & mcSprint)
            {
                if (!SprintType)
                {
                    SwitchState(eSprintStart);
                    return true;
                }
                PlayAnimIdleSprint();
                return true;
            }
            else if (SprintType)
            {
                SwitchState(eSprintEnd);
                return true;
            }
'@
                Replace = @'
        if (auto pActor = smart_cast<CActor*>(object().H_Parent()))
        {
            extern bool g_attach_pose_active;
            const u32 State = g_attach_pose_active ? (pActor->get_state() & ~mcSprint) : pActor->get_state();
            if (State & mcSprint)
            {
                if (!SprintType)
                {
                    SwitchState(eSprintStart);
                    return true;
                }
                PlayAnimIdleSprint();
                return true;
            }
            else if (SprintType)
            {
                if (g_attach_pose_active)
                {
                    SprintType = false;
                    return false;
                }
                SwitchState(eSprintEnd);
                return true;
            }
'@
            },
            @{
                Name = "Suppress nearwall collision raise/drop while Crysis 2 inspect pose is active"
                Find = @'
    curr_offs.mul(!IsZoomed());
    curr_rot.mul(!IsZoomed());
'@
                Replace = @'
    extern bool g_attach_pose_active;
    const bool suppress_nw = IsZoomed() || g_attach_pose_active;
    curr_offs.mul(!suppress_nw);
    curr_rot.mul(!suppress_nw);
'@
            }
        )
    }
)

# =====================================================================
# Walidacja wszystkich kotwic w pamieci przed jakimkolwiek zapisem
# =====================================================================
$prepared = @()
foreach ($p in $patches) {
    $fullPath = Join-Path $repo $p.File
    if (-not (Test-Path -LiteralPath $fullPath)) {
        throw "Brak pliku: $fullPath"
    }
    $text = [System.IO.File]::ReadAllText($fullPath, $enc)
    $eol  = if ($text.Contains("`r`n")) { "`r`n" } else { "`n" }

    foreach ($e in $p.Edits) {
        $find = ($e.Find -replace "`r?`n", $eol)
        $repl = ($e.Replace -replace "`r?`n", $eol)

        $idx = $text.IndexOf($find, [System.StringComparison]::Ordinal)
        if ($idx -lt 0) {
            throw "Nie znaleziono kotwicy [$($e.Name)] w pliku $($p.File). Sprawdz czy patch nie byl juz nalozony."
        }
        $idx2 = $text.IndexOf($find, $idx + $find.Length, [System.StringComparison]::Ordinal)
        if ($idx2 -ge 0) {
            throw "Kotwica [$($e.Name)] wystapila wielokrotnie w pliku $($p.File) - przerwano."
        }
        $text = $text.Substring(0, $idx) + $repl + $text.Substring($idx + $find.Length)
    }
    $prepared += @{ Path = $fullPath; Rel = $p.File; Content = $text }
}

# =====================================================================
# Datowany backup 6 modyfikowanych plikow + skrypt Restore_Backup.ps1
# =====================================================================
$stamp     = Get-Date -Format "yyyyMMdd_HHmmss"
$backupDir = Join-Path $repo ("Backups\CrysisPose_WalkableMenu_" + $stamp)
New-Item -ItemType Directory -Path $backupDir -Force | Out-Null

foreach ($item in $prepared) {
    $dst = Join-Path $backupDir $item.Rel
    $dstDir = Split-Path -Parent $dst
    if (-not (Test-Path -LiteralPath $dstDir)) { New-Item -ItemType Directory -Path $dstDir -Force | Out-Null }
    Copy-Item -LiteralPath $item.Path -Destination $dst -Force
}

$restoreCode = @"
# Restore_Backup.ps1 - Cofniecie zmian C++ (Crysis 2 Pose + Walkable Menu z $stamp)
`$ErrorActionPreference = "Stop"
`$src = Split-Path -Parent `$MyInvocation.MyCommand.Path
`$dst = "$repo"
Get-ChildItem -LiteralPath `$src -Recurse -File | Where-Object { `$_.Name -ne "Restore_Backup.ps1" } | ForEach-Object {
    `$rel = `$_.FullName.Substring(`$src.Length + 1)
    Copy-Item -LiteralPath `$_.FullName -Destination (Join-Path `$dst `$rel) -Force
    Write-Host "[RESTORE] `$rel" -ForegroundColor Green
}
Write-Host "Przywrocono 6 plikow C++ sprzed patcha CrysisPose ($stamp)." -ForegroundColor Yellow
"@
[System.IO.File]::WriteAllText((Join-Path $backupDir "Restore_Backup.ps1"), ($restoreCode -replace "`r?`n", "`r`n"), [System.Text.Encoding]::ASCII)
Write-Host "[BACKUP] Zapisano 6 plikow C++ w: $backupDir" -ForegroundColor Cyan

# =====================================================================
# Zapis zmian na dysk
# =====================================================================
foreach ($item in $prepared) {
    [System.IO.File]::WriteAllText($item.Path, $item.Content, $enc)
    Write-Host "[OK] $($item.Rel)" -ForegroundColor Green
}

Write-Host "`n=== PATCH C++ (CRYSIS 2 POSE + WALKABLE MENU) NALOZONY POMYSLNIE (6 plikow) ===" -ForegroundColor Yellow
Write-Host "Teraz skompiluj w Visual Studio 2022 (Release | x64 -> Ctrl+Shift+B) i podmien bin_x64\XR_3DA.exe w grze." -ForegroundColor Cyan
