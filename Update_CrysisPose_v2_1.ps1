# Update_CrysisPose_v2_1.ps1
# Aktualizacja C++ v2.1 (nakladana na Apply_CrysisPose_WalkableMenu.ps1 - tylko 3 pliki w xrGame!):
#   1) Poza Crysis 2 (1:1): bron wysunieta dalej do przodu (widac czesc kolby i caly profil),
#      ostrzejszy skos na godz. 11 oraz trzymanie W JEDNEJ (prawej) RECE (lewa reka plynnie schodzi w dol poza kadr!).
#      Nowa komenda konsoli: g_attach_pose_onehand 0/1 (domyslnie 1).
#   2) Sledzenie 3D modelu broni przez kafelki UI:
#      Nowa funkcja Lua get_hud_attach_anchor(slot_idx) w UIWindow_script.cpp / player_hud.cpp
#      rzutuje fizyczne punkty 3D broni HUD (1=koniec lufy, 2=srodek lufy, 3=okolice spustu/kolby)
#      do ukladu ekranu 1024x768 z dokladna macierza projekcji psHUD_FOV!
#
# Tworzy automatyczny, datowany backup 3 modyfikowanych plikow z Restore_Backup.ps1.

$ErrorActionPreference = "Stop"

$repo = "C:\Users\Maarten\OGSR-Fork"
if (-not (Test-Path -LiteralPath (Join-Path $repo "ogsr_engine\xrGame"))) {
    throw "Nie znaleziono katalogu repozytorium: $repo"
}

$enc = [System.Text.Encoding]::GetEncoding(28591)

$patches = @(
    @{
        File = "ogsr_engine\xrGame\player_hud.cpp"
        Edits = @(
            @{
                Name = "Update Crysis 2 pose defaults (pushed forward + steeper diagonal + one-handed left-hand drop)"
                Find = @'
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
                Replace = @'
int g_attach_pose_enable{1};
int g_attach_pose_onehand{1};
bool g_attach_pose_active{false};
float g_attach_pose_blend{0.f};
float g_attach_pose_yaw{-44.f};
float g_attach_pose_pitch{-34.f};
float g_attach_pose_roll{-24.f};
float g_attach_pose_x{0.06f};
float g_attach_pose_y{0.09f};
float g_attach_pose_z{0.22f};
float g_attach_pose_pivot_z{0.38f};
float g_attach_pose_speed{8.0f};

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
'@
            },
            @{
                Name = "Smoothly lower left hand out of frame during Crysis 2 pose (one-handed hold)"
                Find = @'
        trans.mulB_43(M_pose);
        trans_2.mulB_43(M_pose);
    }
'@
                Replace = @'
        trans.mulB_43(M_pose);

        if (g_attach_pose_onehand && !m_attached_items[1])
        {
            // Plynne zejscie lewej reki z loza broni w dol poza kadr (bron trzymana jedna reka jak w Crysis 2)
            Fmatrix M_lhand, ltmp;
            M_lhand.rotateZ(deg2rad(16.f * t));
            ltmp.rotateX(deg2rad(32.f * t));
            M_lhand.mulA_43(ltmp);
            M_lhand.c.set(-0.18f * t, -0.44f * t, -0.14f * t);
            trans_2.mulB_43(M_lhand);
        }
        else
        {
            trans_2.mulB_43(M_pose);
        }
    }
'@
            }
        )
    },
    @{
        File = "ogsr_engine\xrGame\console_commands.cpp"
        Edits = @(
            @{
                Name = "Register g_attach_pose_onehand console command"
                Find = @'
    extern int g_attach_pose_enable;
    extern float g_attach_pose_yaw;
'@
                Replace = @'
    extern int g_attach_pose_enable;
    extern int g_attach_pose_onehand;
    extern float g_attach_pose_yaw;
'@
            },
            @{
                Name = "Add CMD4 for g_attach_pose_onehand"
                Find = '    CMD4(CCC_Integer, "g_attach_pose_enable", &g_attach_pose_enable, 0, 1);'
                Replace = @'
    CMD4(CCC_Integer, "g_attach_pose_enable", &g_attach_pose_enable, 0, 1);
    CMD4(CCC_Integer, "g_attach_pose_onehand", &g_attach_pose_onehand, 0, 1);
'@
            }
        )
    },
    @{
        File = "ogsr_engine\xrGame\ui\UIWindow_script.cpp"
        Edits = @(
            @{
                Name = "Declare GetHudAttachAnchorScreen helper in UIWindow_script.cpp"
                Find = 'int GetARGB(u16 a, u16 r, u16 g, u16 b) { return color_argb(a, r, g, b); }'
                Replace = @'
int GetARGB(u16 a, u16 r, u16 g, u16 b) { return color_argb(a, r, g, b); }

extern Fvector2 GetHudAttachAnchorScreen(int slot_idx);
'@
            },
            @{
                Name = "Export get_hud_attach_anchor to Lua"
                Find = 'module(L)[(def("GetARGB", &GetARGB),'
                Replace = 'module(L)[(def("GetARGB", &GetARGB), def("get_hud_attach_anchor", &GetHudAttachAnchorScreen),'
            }
        )
    }
)

# Walidacja wszystkich kotwic w pamieci przed zapisem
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
            throw "Nie znaleziono kotwicy [$($e.Name)] w pliku $($p.File). Upewnij sie, ze Apply_CrysisPose_WalkableMenu.ps1 byl juz nalozony."
        }
        $idx2 = $text.IndexOf($find, $idx + $find.Length, [System.StringComparison]::Ordinal)
        if ($idx2 -ge 0) {
            throw "Kotwica [$($e.Name)] wystapila wielokrotnie w pliku $($p.File) - przerwano."
        }
        $text = $text.Substring(0, $idx) + $repl + $text.Substring($idx + $find.Length)
    }
    $prepared += @{ Path = $fullPath; Rel = $p.File; Content = $text }
}

# Datowany backup 3 plikow + Restore_Backup.ps1
$stamp     = Get-Date -Format "yyyyMMdd_HHmmss"
$backupDir = Join-Path $repo ("Backups\CrysisPose_v2_1_" + $stamp)
New-Item -ItemType Directory -Path $backupDir -Force | Out-Null

foreach ($item in $prepared) {
    $dst = Join-Path $backupDir $item.Rel
    $dstDir = Split-Path -Parent $dst
    if (-not (Test-Path -LiteralPath $dstDir)) { New-Item -ItemType Directory -Path $dstDir -Force | Out-Null }
    Copy-Item -LiteralPath $item.Path -Destination $dst -Force
}

$restoreCode = @"
# Restore_Backup.ps1 - Cofniecie aktualizacji C++ v2.1 ($stamp)
`$ErrorActionPreference = "Stop"
`$src = Split-Path -Parent `$MyInvocation.MyCommand.Path
`$dst = "$repo"
Get-ChildItem -LiteralPath `$src -Recurse -File | Where-Object { `$_.Name -ne "Restore_Backup.ps1" } | ForEach-Object {
    `$rel = `$_.FullName.Substring(`$src.Length + 1)
    Copy-Item -LiteralPath `$_.FullName -Destination (Join-Path `$dst `$rel) -Force
    Write-Host "[RESTORE] `$rel" -ForegroundColor Green
}
Write-Host "Przywrocono 3 pliki C++ sprzed aktualizacji v2.1 ($stamp)." -ForegroundColor Yellow
"@
[System.IO.File]::WriteAllText((Join-Path $backupDir "Restore_Backup.ps1"), ($restoreCode -replace "`r?`n", "`r`n"), [System.Text.Encoding]::ASCII)
Write-Host "[BACKUP] Zapisano 3 pliki C++ w: $backupDir" -ForegroundColor Cyan

foreach ($item in $prepared) {
    [System.IO.File]::WriteAllText($item.Path, $item.Content, $enc)
    Write-Host "[OK] $($item.Rel)" -ForegroundColor Green
}

Write-Host "`n=== AKTUALIZACJA C++ v2.1 NALOZONA POMYSLNIE (3 pliki) ===" -ForegroundColor Yellow
Write-Host "Skompiluj w Visual Studio 2022 (Release | x64 -> Ctrl+Shift+B) i podmien XR_3DA.exe w grze." -ForegroundColor Cyan
