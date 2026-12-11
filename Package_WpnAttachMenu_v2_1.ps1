# Package_WpnAttachMenu_v2_1.ps1
# Pakuje warstwe gamedata moda "OGSR Weapon Attachment Menu (v2.1 - Crysis 2 Style)" bez pliku EXE
# jako gotowa, bezkonfliktowa paczke do wrzucenia na build moddingowy (recznie, MO2/JSGME/OvGME lub w build-skrypcie).
#
# Uzycie domyslne (zalecane - 0 konfliktow plikow z innymi modami):
#   powershell -NoProfile -ExecutionPolicy Bypass -File "C:\Users\Maarten\OGSR-Fork\Package_WpnAttachMenu_v2_1.ps1"
#
# Opcjonalne przelaczniki:
#   -IncludeHookFile         Dolacza rowniez obecny _custom_ext.script bezposrednio do gamedata\scripts\
#                            (nadpisuje ten plik w docelowym buildzie; bez przelacznika uzywasz bezkonfliktowego
#                             Hook_WpnAttachMenu.bat / .ps1 zawartego w paczce).
#   -ResetConfigToDefaults   Zapisuje w paczce czysty domyslny misc\wpn_attach_menu.ltx (DIK_B, Trzymaj, show_empty=false)
#                            zamiast Twojego biezacego pliku z gry.

param(
    [switch]$IncludeHookFile,
    [switch]$ResetConfigToDefaults
)

$ErrorActionPreference = "Stop"

$repo     = "C:\Users\Maarten\OGSR-Fork"
$gameRoot = "E:\SteamLibrary\steamapps\common\STALKER Shadow of Chernobyl"
$scrDir   = Join-Path $gameRoot "gamedata\scripts"
$miscDir  = Join-Path $gameRoot "gamedata\config\misc"

$modPath  = Join-Path $scrDir "wpn_attach_menu.script"
$cfgPath  = Join-Path $miscDir "wpn_attach_menu.ltx"
$extPath  = Join-Path $scrDir "_custom_ext.script"

if (-not (Test-Path -LiteralPath $modPath)) {
    throw "Brak zainstalowanego skryptu moda: $modPath"
}
if (-not (Test-Path -LiteralPath $cfgPath)) {
    throw "Brak pliku konfiguracji moda: $cfgPath"
}

$modInfo = Get-Item -LiteralPath $modPath
if ($modInfo.Length -lt 1000) {
    throw "Plik $modPath wyglada na pusty lub uszkodzony ($($modInfo.Length) B)."
}

# Wykryj wersje z pierwszej linii skryptu (np. v2.1)
$firstLine = (Get-Content -LiteralPath $modPath -TotalCount 1) -join ""
$verTag    = "v2_1"
$verPretty = "v2.1"
if ($firstLine -match "\(v(\d+)\.(\d+)") {
    $verTag    = "v$($Matches[1])_$($Matches[2])"
    $verPretty = "v$($Matches[1]).$($Matches[2])"
}

$stamp    = Get-Date -Format "yyyyMMdd_HHmm"
$relRoot  = Join-Path $repo "Releases"
$pkgName  = "OGSR_WpnAttachMenu_${verTag}_gamedata_${stamp}"
$stageDir = Join-Path $relRoot $pkgName
$zipPath  = Join-Path $relRoot ($pkgName + ".zip")

if (Test-Path -LiteralPath $stageDir) { Remove-Item -LiteralPath $stageDir -Recurse -Force }
if (Test-Path -LiteralPath $zipPath)  { Remove-Item -LiteralPath $zipPath -Force }

$stageScr  = Join-Path $stageDir "gamedata\scripts"
$stageMisc = Join-Path $stageDir "gamedata\config\misc"
New-Item -ItemType Directory -Path $stageScr  -Force | Out-Null
New-Item -ItemType Directory -Path $stageMisc -Force | Out-Null

# 1. Kopiuj warstwe gamedata moda (bez EXE)
Copy-Item -LiteralPath $modPath -Destination (Join-Path $stageScr "wpn_attach_menu.script") -Force
$modHash = (Get-FileHash -LiteralPath $modPath -Algorithm SHA256).Hash
Write-Host "[OK] Dodano gamedata\scripts\wpn_attach_menu.script ($verPretty, $([math]::Round($modInfo.Length / 1KB, 1)) KB)" -ForegroundColor Green

if ($ResetConfigToDefaults) {
    $defaultCfg = @'
; Konfiguracja menu dodatkow broni w locie (wpn_attach_menu.script)
; Mozesz zmieniac klawisz i tryb tutaj albo przez ikonke zebatki w prawym dolnym rogu.
[wpn_attach_menu]
key         = DIK_B
hold_mode   = true
play_sounds = true
show_empty  = false
'@
    [System.IO.File]::WriteAllText((Join-Path $stageMisc "wpn_attach_menu.ltx"), ($defaultCfg -replace "`r?`n", "`r`n") + "`r`n", [System.Text.Encoding]::ASCII)
    Write-Host "[OK] Dodano domyslny gamedata\config\misc\wpn_attach_menu.ltx (DIK_B, Trzymaj, show_empty=false)" -ForegroundColor Green
} else {
    Copy-Item -LiteralPath $cfgPath -Destination (Join-Path $stageMisc "wpn_attach_menu.ltx") -Force
    Write-Host "[OK] Dodano biezacy gamedata\config\misc\wpn_attach_menu.ltx" -ForegroundColor Green
}

if ($IncludeHookFile) {
    if (-not (Test-Path -LiteralPath $extPath)) {
        throw "Uzyto -IncludeHookFile, ale brak pliku: $extPath"
    }
    Copy-Item -LiteralPath $extPath -Destination (Join-Path $stageScr "_custom_ext.script") -Force
    Write-Host "[UWAGA] Dolaczono _custom_ext.script do gamedata\scripts\ (nadpisze plik w docelowym buildzie)" -ForegroundColor Yellow
}

# 2. Wygeneruj bezkonfliktowy, idempotentny skrypt dopinajacy hook (Hook_WpnAttachMenu.ps1)
$hookPs1 = @'
# Hook_WpnAttachMenu.ps1
# Bezkonfliktowo podpina 1 linijke startowa wpn_attach_menu.start() w docelowym buildzie moddingowym
# (bez nadpisywania cudzych skryptow!). Obsluguje zarowno _custom_ext.script, jak i bind_stalker.script.
#
# Uzycie reczne lub ze skryptu budujacego modpack:
#   powershell -NoProfile -ExecutionPolicy Bypass -File "Hook_WpnAttachMenu.ps1" -GameRoot "X:\Sciezka\Do\Gry"
# Jesli wypakowales paczke do glownego katalogu gry, wystarczy odpalic Hook_WpnAttachMenu.bat.

param(
    [string]$GameRoot = ""
)

$ErrorActionPreference = "Stop"

if ([string]::IsNullOrWhiteSpace($GameRoot)) {
    $GameRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
}
$GameRoot = $GameRoot.TrimEnd("\")

$scrDir = Join-Path $GameRoot "gamedata\scripts"
if (-not (Test-Path -LiteralPath $scrDir)) {
    throw "Nie znaleziono katalogu gamedata\scripts w: $GameRoot. Podaj poprawny -GameRoot lub wypakuj paczke do glownego katalogu gry."
}

$modFile = Join-Path $scrDir "wpn_attach_menu.script"
if (-not (Test-Path -LiteralPath $modFile)) {
    throw "Brak pliku $modFile. Najpierw skopiuj folder gamedata z tej paczki do katalogu gry."
}

$enc = [System.Text.Encoding]::GetEncoding(28591)

$extPath  = Join-Path $scrDir "_custom_ext.script"
$bindPath = Join-Path $scrDir "bind_stalker.script"

foreach ($cand in @($extPath, $bindPath)) {
    if (Test-Path -LiteralPath $cand) {
        $t = [System.IO.File]::ReadAllText($cand, $enc)
        if ($t.Contains("wpn_attach_menu.start()")) {
            Write-Host "[OK] Hook wpn_attach_menu.start() jest juz obecny w: $cand" -ForegroundColor Cyan
            exit 0
        }
    }
}

# Sciezka 1 (preferowana w ZRP/OGSR): _custom_ext.script -> on_add_actor(actor)
if (Test-Path -LiteralPath $extPath) {
    $text = [System.IO.File]::ReadAllText($extPath, $enc)
    $anchor = "function on_add_actor(actor)"
    $idx = $text.IndexOf($anchor, [System.StringComparison]::Ordinal)
    if ($idx -ge 0) {
        $eol = if ($text.Contains("`r`n")) { "`r`n" } else { "`n" }
        $bak = $extPath + ".pre_wpn_attach.bak"
        if (-not (Test-Path -LiteralPath $bak)) { Copy-Item -LiteralPath $extPath -Destination $bak -Force }
        $ins = $idx + $anchor.Length
        $line = $eol + "`tif wpn_attach_menu then wpn_attach_menu.start() end -- menu dodatkow broni w locie (wpn_attach_menu.script)"
        $newText = $text.Substring(0, $ins) + $line + $text.Substring($ins)
        [System.IO.File]::WriteAllText($extPath, $newText, $enc)
        Write-Host "[OK] Podpieto hook w _custom_ext.script (backup: $(Split-Path -Leaf $bak))" -ForegroundColor Green
        exit 0
    }
}

# Sciezka 2 (fallback dla buildow OGSR/SoC bez _custom_ext.script): bind_stalker.script -> db.add_actor(self.object)
if (Test-Path -LiteralPath $bindPath) {
    $text = [System.IO.File]::ReadAllText($bindPath, $enc)
    $anchor = "db.add_actor(self.object)"
    $idx = $text.IndexOf($anchor, [System.StringComparison]::Ordinal)
    if ($idx -ge 0) {
        $eol = if ($text.Contains("`r`n")) { "`r`n" } else { "`n" }
        $bak = $bindPath + ".pre_wpn_attach.bak"
        if (-not (Test-Path -LiteralPath $bak)) { Copy-Item -LiteralPath $bindPath -Destination $bak -Force }
        $ins = $idx + $anchor.Length
        $line = $eol + "`tif wpn_attach_menu then wpn_attach_menu.start() end -- menu dodatkow broni w locie (wpn_attach_menu.script)"
        $newText = $text.Substring(0, $ins) + $line + $text.Substring($ins)
        [System.IO.File]::WriteAllText($bindPath, $newText, $enc)
        Write-Host "[OK] Podpieto hook w bind_stalker.script (backup: $(Split-Path -Leaf $bak))" -ForegroundColor Green
        exit 0
    }
}

throw "Nie znaleziono kotwicy startowej (ani on_add_actor w _custom_ext.script, ani db.add_actor(self.object) w bind_stalker.script). Dopisz recznie: if wpn_attach_menu then wpn_attach_menu.start() end"
'@
[System.IO.File]::WriteAllText((Join-Path $stageDir "Hook_WpnAttachMenu.ps1"), ($hookPs1 -replace "`r?`n", "`r`n") + "`r`n", [System.Text.Encoding]::ASCII)

# 3. Skrypt 1-klikowego podpiecia (Hook_WpnAttachMenu.bat)
$hookBat = @'
@echo off
echo Podpinanie hooka wpn_attach_menu.start() w biezacym katalogu gry...
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Hook_WpnAttachMenu.ps1" -GameRoot "%~dp0"
if errorlevel 1 (
    echo [BLAD] Nie udalo sie podpiac hooka. Sprawdz komunikat powyzej.
)
pause
'@
[System.IO.File]::WriteAllText((Join-Path $stageDir "Hook_WpnAttachMenu.bat"), ($hookBat -replace "`r?`n", "`r`n") + "`r`n", [System.Text.Encoding]::ASCII)

# 4. Skrypt czystego wypiecia hooka (Unhook_WpnAttachMenu.ps1)
$unhookPs1 = @'
# Unhook_WpnAttachMenu.ps1
# Usuwa linijke startowa wpn_attach_menu.start() z _custom_ext.script lub bind_stalker.script.

param(
    [string]$GameRoot = ""
)

$ErrorActionPreference = "Stop"

if ([string]::IsNullOrWhiteSpace($GameRoot)) {
    $GameRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
}
$GameRoot = $GameRoot.TrimEnd("\")
$scrDir   = Join-Path $GameRoot "gamedata\scripts"
$enc      = [System.Text.Encoding]::GetEncoding(28591)

$removed = 0
foreach ($fn in @("_custom_ext.script", "bind_stalker.script")) {
    $p = Join-Path $scrDir $fn
    if (-not (Test-Path -LiteralPath $p)) { continue }
    $text = [System.IO.File]::ReadAllText($p, $enc)
    if (-not $text.Contains("wpn_attach_menu.start()")) { continue }
    $eol = if ($text.Contains("`r`n")) { "`r`n" } else { "`n" }
    $lines = $text -split "`r?`n"
    $filtered = @($lines | Where-Object { $_ -notmatch "wpn_attach_menu\.start\(\)" })
    [System.IO.File]::WriteAllText($p, ($filtered -join $eol), $enc)
    Write-Host "[OK] Usunieto hook wpn_attach_menu.start() z: $fn" -ForegroundColor Yellow
    $removed++
}

if ($removed -eq 0) {
    Write-Host "[INFO] Nie znaleziono aktywnego hooka wpn_attach_menu.start() w $scrDir" -ForegroundColor Cyan
}
'@
[System.IO.File]::WriteAllText((Join-Path $stageDir "Unhook_WpnAttachMenu.ps1"), ($unhookPs1 -replace "`r?`n", "`r`n") + "`r`n", [System.Text.Encoding]::ASCII)

# 5. Instrukcja README_WpnAttachMenu.txt (zaktualizowana pod v2.1 Crysis 2 Style + komendy konsoli silnika)
$hookModeNote = if ($IncludeHookFile) {
    "UWAGA: Paczka zbudowana z przelacznikiem -IncludeHookFile (zawiera gotowy _custom_ext.script)."
} else {
    "TRYB BEZKONFLIKTOWY (CZYSTA WARSTWA GAMEDATA): brak EXE, zero nadpisywania plikow bazowych."
}

$readmeTemplate = @'
=====================================================================
  S.T.A.L.K.E.R. OGSR - Weapon Attachment Menu (__VER__ - Crysis 2 Style)
  Szybka wymiana dodatkow broni w locie z 3D sledzeniem punktow broni
=====================================================================

__HOOK_NOTE__

ZAWARTOSC PACZKI (TYLKO GAMEDATA):
  gamedata\scripts\wpn_attach_menu.script   - glowny modul UI Crysis 2 + logika montazu/demontazu
  gamedata\config\misc\wpn_attach_menu.ltx  - konfiguracja (klawisz, tryb, dzwieki, puste sloty)
  Hook_WpnAttachMenu.ps1 / .bat             - bezpieczny, bezkonfliktowy instalator 1-linijkowego hooka
  Unhook_WpnAttachMenu.ps1                  - czyste usuniecie hooka przy odinstalowaniu warstwy

WSPOLPRACA Z SILNIKIEM (OGSR-Fork C++):
  Paczka nie zawiera XR_3DA.exe. Z silnikiem posiadajacym patch CrysisPose + WalkableMenu (v2.2)
  automatycznie aktywuje:
    - Chodzenie, kucanie, skok i sprint (WASD) podczas otwartego menu (kamera i strzal zablokowane),
    - Plynna jednoreczna poze broni w stylu Crysis 2,
    - Dynamiczne sledzenie 3D modelu broni przez kafelki (get_hud_attach_anchor).
  Na czystym OGSR bez patcha C++ skrypt nadal dziala poprawnie w trybie statycznym (bezpieczny fallback).

INSTALACJA JAKO WARSTWA NA BUILD MODDINGOWY:
  1. Skopiuj folder "gamedata" na wierzch swojego buildu moddingowego
     (lub dodaj folder jako warstwe w Mod Organizer 2 / JSGME / OvGME).
  2. Podepnij 1-linijkowy hook startowy (WYBIERZ JEDNA Z METOD):
     a) Automatycznie (1 klik): wypakuj paczke do katalogu gry i uruchom Hook_WpnAttachMenu.bat.
     b) Z wlasnego skryptu budujacego modpack:
        powershell -NoProfile -ExecutionPolicy Bypass -File "Hook_WpnAttachMenu.ps1" -GameRoot "<KATALOG_GRY>"
     c) Recznie: dopisz w on_add_actor(actor) w _custom_ext.script
        (lub po db.add_actor(self.object) w bind_stalker.script):
        if wpn_attach_menu then wpn_attach_menu.start() end

STEROWANIE I FUNKCJE W GRZE:
  - Przytrzymaj [B] z bronia w rekach -> otwiera kompaktowe paski podpiete do modelu 3D broni:
      [1] TLUMIK    - koniec lufy (ikona rowniez dla zintegrowanych tlumikow)
      [2] GRANATNIK - srodek lufy (dla zintegrowanych: NATO = M203, Uklad Warszawski = GP-25 Koster)
      [3] CELOWNIK  - okolice spustu/komory (strzalki < / > lub klawisze lewo/prawo przy wielu lunetach)
  - LPM na kafelku lub klawisze 1 / 2 / 3 -> montaz / demontaz / podmiana dodatku z plecaka.
  - Ikonka zebatki w prawym dolnym rogu -> rozwija ustawienia (zmiana klawisza, Trzymaj/Przelacz,
    ukrywanie pustych slotow); ponowne klikniecie zebatki zapisuje ustawienia i zamyka panel.

KOMENDY KONSOLI SILNIKA (STROJENIE POZY W LOCIE):
  g_attach_pose_enable   (0/1, domyslnie 1)
  g_attach_pose_onehand  (0/1, domyslnie 1 - lewa reka schodzi poza kadr)
  g_attach_pose_yaw      (domyslnie -44)
  g_attach_pose_pitch    (domyslnie -34)
  g_attach_pose_roll     (domyslnie -24)
  g_attach_pose_x / y / z (domyslnie 0.00 / 0.09 / 0.26)
  g_attach_pose_pivot_z  (domyslnie 0.38)
  g_attach_pose_speed    (domyslnie 8.0)

Build stamp  : __STAMP__
Script SHA256: __SHA256__
'@

$readmeOut = $readmeTemplate.Replace("__VER__", $verPretty).Replace("__HOOK_NOTE__", $hookModeNote).Replace("__STAMP__", $stamp).Replace("__SHA256__", $modHash)
[System.IO.File]::WriteAllText((Join-Path $stageDir "README_WpnAttachMenu.txt"), ($readmeOut -replace "`r?`n", "`r`n") + "`r`n", [System.Text.Encoding]::ASCII)

# 6. Pakowanie do archiwum ZIP
Compress-Archive -Path (Join-Path $stageDir "*") -DestinationPath $zipPath -CompressionLevel Optimal -Force

$zipInfo  = Get-Item -LiteralPath $zipPath
$pkgFiles = @(Get-ChildItem -LiteralPath $stageDir -Recurse -File | Sort-Object FullName)

Write-Host "`n=== PACZKA GAMEDATA WpnAttachMenu ($verPretty) GOTOWA ===" -ForegroundColor Yellow
Write-Host "Folder warstwy : $stageDir" -ForegroundColor Cyan
Write-Host "Archiwum ZIP   : $zipPath ($([math]::Round($zipInfo.Length / 1KB, 1)) KB)" -ForegroundColor Cyan
Write-Host "Pliki w paczce ($($pkgFiles.Count)):" -ForegroundColor Gray
foreach ($pf in $pkgFiles) {
    $rel = $pf.FullName.Substring($stageDir.Length + 1)
    Write-Host "  - $rel" -ForegroundColor Gray
}
