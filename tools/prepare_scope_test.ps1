<#
.SYNOPSIS
  Prepares a game install for human testing of the PiP scopes / DLSS-G bridge.

.DESCRIPTION
  1. Refuses to run while the install's xrEngine.exe is running (Windows locks the file).
  2. Copies bin_x64\xrEngine.exe/.pdb from this repo into <Install>\bin_x64 (keeps xrEngine.orig.exe if absent, unless -NoBackup).
  3. Mirrors the repo's gamedata\shaders into <Install>\gamedata\shaders; clears _appdata_\shaders_cache when any file changed.
  4. Copies pip_scopes.ltx only when the install has none (an existing one holds your tuned per-weapon values).
  5. Forces the settings a scope test needs into _appdata_\user_ogsr.ltx (skip with -KeepSettings).
  6. Writes _appdata_\pip_test.ltx: console commands that set the same settings and put test weapons in the inventory.
     In game, open the console and run:  cfg_load pip_test
  7. With -Launch, starts the game (optionally straight into a save).

  Needs: PowerShell 5.1 or 7, nothing else. Build the engine first (build.bat or docs/BUILDING_AND_TESTING.md).

.EXAMPLE
  pwsh tools\prepare_scope_test.ps1 -Launch -Save <save_name>
#>
[CmdletBinding()]
param(
    # Target install (needs bin_x64\, gamedata\, _appdata_\). Pass -Install or set $env:OGSR_TEST_INSTALL.
    [string]$Install = $(if ($env:OGSR_TEST_INSTALL) { $env:OGSR_TEST_INSTALL } else { '' }),
    # Saved game to load at startup (name without extension, as shown in the load menu). Omit for the main menu.
    [string]$Save,
    # Extra sections to spawn into the inventory (written into pip_test.ltx).
    [string[]]$ExtraSpawn = @(),
    # Replaces the default spawn list (AK-74 + PSO + ammo, the GA test kit).
    [string[]]$Spawn,
    # Start the game after preparing.
    [switch]$Launch,
    # Do not touch _appdata_\user_ogsr.ltx.
    [switch]$KeepSettings,
    # Do not keep the install's exe as xrEngine.orig.exe (an install whose only exe is this fork's has no "old" one).
    [switch]$NoBackup,
    # Arguments for xrEngine.exe. The RTX 30xx has no native frame generation; -forcedlssgbridge keeps the bridge on.
    # -xr_log writes the log file that check_scope_test_log.ps1 reads (the engine is quiet by default).
    [string]$GameArgs = '-forcedlssgbridge -xr_log'
)

$ErrorActionPreference = 'Stop'
$Spawn = @($Spawn | ForEach-Object { $_ -split ',' } | Where-Object { $_ -and $_.Trim() } | ForEach-Object { $_.Trim() })
$ExtraSpawn = @($ExtraSpawn | ForEach-Object { $_ -split ',' } | Where-Object { $_.Trim() } | ForEach-Object { $_.Trim() }) # "a,b" arrives as one string via pwsh -File
$repo = Split-Path -Parent $PSScriptRoot
$latin1 = [System.Text.Encoding]::GetEncoding(28591) # round-trips any byte; the game's text files are ANSI

function Info($msg) { Write-Host "  $msg" }
function Step($msg) { Write-Host "`n== $msg" -ForegroundColor Cyan }
function Warn($msg) { Write-Host "  WARNING: $msg" -ForegroundColor Yellow }

# --- preflight ---------------------------------------------------------------------------------------------------
if (-not $Install) { throw 'No test install specified. Pass -Install <game folder> or set $env:OGSR_TEST_INSTALL.' }
$Install = (Resolve-Path -LiteralPath $Install).Path
foreach ($sub in 'bin_x64', 'gamedata') {
    if (-not (Test-Path -LiteralPath (Join-Path $Install $sub))) { throw "Not a game install (missing $sub): $Install" }
}
New-Item -ItemType Directory -Force -Path (Join-Path $Install '_appdata_') | Out-Null # a fresh install has none until the first start
$exeSrc = Join-Path $repo 'bin_x64\xrEngine.exe'
if (-not (Test-Path -LiteralPath $exeSrc)) { throw "Missing $exeSrc - build the engine first (docs/BUILDING_AND_TESTING.md)." }

$installPrefix = $Install.TrimEnd('\') + '\' # trailing separator: OGSR-GA2 must not match OGSR-GA
$running = Get-Process -Name xrEngine -ErrorAction SilentlyContinue |
    Where-Object { $_.Path -and $_.Path.StartsWith($installPrefix, [System.StringComparison]::OrdinalIgnoreCase) }
if ($running) { throw "xrEngine.exe is running from $Install (PID $($running.Id -join ', ')). Close the game first." }

# --- 1. engine ---------------------------------------------------------------------------------------------------
Step 'Engine'
$exeTime = (Get-Item -LiteralPath $exeSrc).LastWriteTime
$srcDirs = 'Layers', 'xrGame', 'xr_3da', 'Include' | ForEach-Object { Join-Path $repo "ogsr_engine\$_" }
$newest = Get-ChildItem -LiteralPath $srcDirs -Recurse -File -Include *.cpp, *.h, *.hpp |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
if ($newest -and $newest.LastWriteTime -gt $exeTime) {
    Warn "xrEngine.exe ($exeTime) is older than $($newest.FullName) ($($newest.LastWriteTime)). Rebuild before testing."
}
$binDst = Join-Path $Install 'bin_x64'
$orig = Join-Path $binDst 'xrEngine.orig.exe'
if (-not $NoBackup -and -not (Test-Path -LiteralPath $orig) -and (Test-Path -LiteralPath (Join-Path $binDst 'xrEngine.exe'))) {
    Copy-Item -LiteralPath (Join-Path $binDst 'xrEngine.exe') $orig
    Info 'Kept the original exe as xrEngine.orig.exe'
}
Copy-Item -LiteralPath $exeSrc $binDst -Force
$pdb = Join-Path (Split-Path -Parent $exeSrc) 'xrEngine.pdb'
if (Test-Path -LiteralPath $pdb) { Copy-Item -LiteralPath $pdb $binDst -Force }
Info "xrEngine.exe ($exeTime) -> $binDst"

$ngx = Join-Path $repo '3rd_party\Src\NVIDIA_DLSS\DLSS\lib\Windows_x86_64\rel'
foreach ($dll in 'nvngx_dlss.dll', 'nvngx_dlssg.dll') {
    $dst = Join-Path $binDst $dll
    if (Test-Path -LiteralPath $dst) { continue }
    if (Test-Path -LiteralPath (Join-Path $ngx $dll)) { Copy-Item -LiteralPath (Join-Path $ngx $dll) $dst; Info "Added missing $dll" }
    else { Warn "$dll is missing next to the exe and not found in 3rd_party (run Update_Components.cmd)." }
}

# --- 2. shaders and config ---------------------------------------------------------------------------------------
Step 'Shaders and config'
$gd = Join-Path $repo 'Game\Resources_SoC_1.0006\gamedata'
$shDst = Join-Path $Install 'gamedata\shaders'
# Compared by content, not timestamp: a plain copy would touch every file, clear the shader cache each run and force a
# full shader recompile. The install keeps files the repo does not have; the repo is the source of truth for the rest.
$shSrc = Join-Path $gd 'shaders'
$changed = 0
foreach ($f in Get-ChildItem -LiteralPath $shSrc -Recurse -File) {
    $rel = $f.FullName.Substring($shSrc.Length).TrimStart('\')
    $dst = Join-Path $shDst $rel
    $same = (Test-Path -LiteralPath $dst) -and
        ((Get-Item -LiteralPath $dst).Length -eq $f.Length) -and
        ((Get-FileHash -LiteralPath $dst -Algorithm SHA1).Hash -eq (Get-FileHash -LiteralPath $f.FullName -Algorithm SHA1).Hash)
    if ($same) { continue }
    New-Item -ItemType Directory -Force -Path (Split-Path $dst) | Out-Null
    Copy-Item -LiteralPath $f.FullName $dst -Force
    $changed++
    Info "updated shaders\$rel"
}
Info "Shader files updated: $changed"
$cache = Join-Path $Install '_appdata_\shaders_cache'
if ($changed -gt 0 -and (Test-Path -LiteralPath $cache)) {
    Remove-Item -LiteralPath $cache -Recurse -Force
    Info 'Cleared _appdata_\shaders_cache (first start will recompile shaders).'
}
$cfgDst = Join-Path $Install 'gamedata\config\pip_scopes.ltx'
if (-not (Test-Path -LiteralPath $cfgDst)) {
    New-Item -ItemType Directory -Force -Path (Split-Path $cfgDst) | Out-Null
    Copy-Item -LiteralPath (Join-Path $gd 'config\pip_scopes.ltx') $cfgDst
    Info 'Installed pip_scopes.ltx'
} else { Info 'pip_scopes.ltx already in the install - left untouched.' }

# --- 3. settings -------------------------------------------------------------------------------------------------
# Missing this once cost a whole test round: with g_3d_scopes off the game shows the old 2D overlay and
# r_3dss_pip does nothing.
$settings = [ordered]@{
    'g_3d_scopes'        = 'on'
    'r_3dss_pip'         = '1'
    'r_3dss_pip_3d_body' = '1'
    'r_3dss_pip_cfg'     = '1'
}
Step 'Settings'
$user = Join-Path $Install '_appdata_\user_ogsr.ltx'
if ($KeepSettings) { Info '-KeepSettings: user_ogsr.ltx untouched.' }
elseif (-not (Test-Path -LiteralPath $user)) {
    Warn 'No _appdata_\user_ogsr.ltx yet (start the game once). The settings are still applied by "cfg_load pip_test".'
} else {
    $raw = [System.IO.File]::ReadAllText($user, $latin1)
    $nl = if ($raw.Contains("`r`n")) { "`r`n" } else { "`n" }
    foreach ($k in $settings.Keys) {
        # (?=\r?$): in .NET multiline mode '$' does not match before '\r', and the files are CRLF.
        $pattern = '(?m)^' + [regex]::Escape($k) + '[ \t]+\S+[ \t]*(?=\r?$)'
        $line = "$k $($settings[$k])"
        if ($raw -match $pattern) {
            $old = [regex]::Match($raw, $pattern).Value.TrimEnd()
            if ($old -ne $line) { $raw = [regex]::Replace($raw, $pattern, $line); Info "$old -> $line" } else { Info "$line (already set)" }
        } else {
            $raw = $raw.TrimEnd("`r", "`n") + $nl + $line + $nl
            Info "$line (added)"
        }
    }
    [System.IO.File]::WriteAllText($user, $raw, $latin1)
}

# --- 4. spawn / command file -------------------------------------------------------------------------------------
Step 'Test kit'
# Sections wpn_ak74 and wpn_addon_scope_pso are confirmed by the OGSR GA logs. The ammo section is the vanilla SoC
# name and is unverified in GA: if it does not exist the game logs "! Can't find section", which the log checker reports.
if (-not $Spawn) { $Spawn = @('wpn_ak74', 'wpn_addon_scope_pso', 'ammo_5.45x39_fmj') }
$kit = @(
    'g_3d_scopes on', 'r_3dss_pip 1', 'r_3dss_pip_3d_body 1', 'r_3dss_pip_cfg 1',
    'g_god on', 'g_unlimitedammo on'
) + ($Spawn | ForEach-Object { "g_spawn_to_inventory $_" }) + ($ExtraSpawn | ForEach-Object { "g_spawn_to_inventory $_" })
$kitFile = Join-Path $Install '_appdata_\pip_test.ltx'
[System.IO.File]::WriteAllText($kitFile, (($kit -join "`r`n") + "`r`n"), $latin1)
Info "Wrote $kitFile ($($kit.Count) commands)"

Write-Host @"

Ready. In game:
  1. Load a save (or start a new game), open the console (~) and run:  cfg_load pip_test
  2. Inventory: attach each scope item to its weapon (drag it onto the weapon). Spawned: $($Spawn -join ', ')
  3. Follow docs/SCOPE_TEST_PLAN.md.
After closing the game:  pwsh tools\check_scope_test_log.ps1 -Install "$Install"
"@

# --- 5. launch ---------------------------------------------------------------------------------------------------
if ($Launch) {
    $argList = $GameArgs
    if ($Save) { $argList += " -start server($Save/single/alife/load) client(localhost)" } # not -load: crashes in luabind::open (script engine before the renderer)
    Step "Launching: xrEngine.exe $argList"
    Start-Process -FilePath (Join-Path $binDst 'xrEngine.exe') -ArgumentList $argList -WorkingDirectory $binDst
}
