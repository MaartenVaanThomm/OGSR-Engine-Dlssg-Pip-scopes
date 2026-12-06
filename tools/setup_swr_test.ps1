<#
.SYNOPSIS
  Builds a second scope-test install: vanilla SoC data + this fork (engine, gamedata) + SWR 1.5 (Stalker Weapon Reanimation).

.DESCRIPTION
  The OGSR GA install (prepare_scope_test.ps1's default) covers GA's own dynamic-zoom scopes. This install covers
  s3dss.script (fixed-zoom) 3D scopes on SWR's weapons. No ZRP and no other mods.

  1. Finds 7-Zip (needed for the .rar), the vanilla SoC 1.0006 install and the SWR archive.
  2. Creates <Install>: gamedata.db* from SoC (hard links on the same drive, copies otherwise), the repo's
     Game\Resources_SoC_1.0006\gamedata and bin_x64, and an fsgame.ltx with loose gamedata + _appdata_.
  3. Extracts the SWR archive and copies its gamedata over. SWR's own engine files and fsgame.ltx are skipped.
     Then lays the 3D-scope pack (HUD models with lens meshes, weapon configs with 3dss_enabled, bind_stalker.script
     calling s3dss.update()) over it, downloaded from the maintainer repo's "scopes" release (-LensPack overrides).
  4. Lists the weapons with "3dss_enabled = true" (with their scope and ammo) and checks that bind_stalker.script
     still calls s3dss.update().
  5. Runs prepare_scope_test.ps1 on the install with those weapons as the spawn list.
  Re-running skips steps 2-3 (marker file .swr_test_setup) except a scope pack not applied yet; -Force rebuilds.

  SWR is on ModDB, which blocks scripted downloads: download SWR_SoC_1.5.rar in a browser from
  https://www.moddb.com/games/stalker/addons/stalker-weapon-reanimation-soc-ogsr
  The script looks for it in your Downloads folder, or pass -SwrArchive.

  Needs: PowerShell 7 or 5.1, 7-Zip, a built engine (bin_x64\xrEngine.exe in the repo).

.EXAMPLE
  pwsh tools\setup_swr_test.ps1
  pwsh tools\setup_swr_test.ps1 -Install D:\Games\OGSR-SWR -SocDir "D:\GOG\STALKER SoC" -SwrArchive D:\dl\SWR_SoC_1.5.rar -Launch
  pwsh tools\setup_swr_test.ps1 -LensPack D:\dl\scopes_swr.zip # scope pack from a local file instead of the release
#>
[CmdletBinding()]
param(
    # Target folder. Pass -Install or set $env:OGSR_SWR_INSTALL.
    [string]$Install = $(if ($env:OGSR_SWR_INSTALL) { $env:OGSR_SWR_INSTALL } else { '' }),
    # Vanilla S.T.A.L.K.E.R. SoC 1.0006 folder (with gamedata.db0..dbd). Default: $env:OGSR_SOC_DIR, then Steam/GOG paths.
    [string]$SocDir = $env:OGSR_SOC_DIR,
    # SWR archive (.rar/.7z/.zip) or an already extracted folder. Default: $env:OGSR_SWR_ARCHIVE, then Downloads\SWR*.
    [string]$SwrArchive = $env:OGSR_SWR_ARCHIVE,
    # 3D-scope pack: a .zip/.7z, an extracted folder or a URL. Default: $env:OGSR_SWR_LENS_PACK, then the release
    # asset below (downloaded once to %LOCALAPPDATA%\OGSR-scope-test, fetched again when its size changes).
    [string]$LensPack = $(if ($env:OGSR_SWR_LENS_PACK) { $env:OGSR_SWR_LENS_PACK } else { 'https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/releases/download/scopes/scopes_swr.zip' }),
    # Plain SWR without the scope pack (2D scopes only).
    [switch]$NoLensPack,
    # Delete and rebuild an install made by this script.
    [switch]$Force,
    # Passed on to prepare_scope_test.ps1.
    [switch]$Launch,
    [string]$Save
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$latin1 = [System.Text.Encoding]::GetEncoding(28591)
$swrUrl = 'https://www.moddb.com/games/stalker/addons/stalker-weapon-reanimation-soc-ogsr'
$dbFiles = '0123456789abcd'.ToCharArray() | ForEach-Object { "gamedata.db$_" }

function Info($msg) { Write-Host "  $msg" }
function Step($msg) { Write-Host "`n== $msg" -ForegroundColor Cyan }
function Warn($msg) { Write-Host "  WARNING: $msg" -ForegroundColor Yellow }
function Ask($prompt) {
    if (-not [Environment]::UserInteractive -or [Console]::IsInputRedirected) { throw "$prompt (non-interactive: pass it as a parameter)" }
    (Read-Host $prompt).Trim().Trim('"')
}
# Copies the gamedata of an archive or folder over $Install\gamedata. The source may have gamedata\ at any depth
# (only the shallowest is used; siblings such as bin_x64 are skipped and listed). Returns nothing.
function Copy-GamedataFrom($source, $label) {
    $tmp = $null
    if (Test-Path -LiteralPath $source -PathType Container) { $root = $source }
    else {
        $tmp = Join-Path $Install "_extract_$label"
        & $sevenZip x -y "-o$tmp" -bso0 -bsp0 -- $source
        if ($LASTEXITCODE -ne 0) { throw "7-Zip failed on $source (exit $LASTEXITCODE)" }
        $root = $tmp
    }
    try {
        $gd = Get-ChildItem -LiteralPath $root -Recurse -Directory -Filter gamedata | Sort-Object { $_.FullName.Length } | Select-Object -First 1
        # A folder holding the gamedata contents directly (config\, meshes\, ...) is used as is.
        if (-not $gd -and (Get-ChildItem -LiteralPath $root -Directory | Where-Object Name -in 'config', 'meshes', 'scripts', 'textures')) {
            $gd = Get-Item -LiteralPath $root
        }
        if (-not $gd) { throw "No gamedata folder in $source" }
        $other = if ($gd.FullName -ne (Get-Item -LiteralPath $root).FullName) {
            Get-ChildItem -LiteralPath $gd.Parent.FullName | Where-Object { $_.Name -ne 'gamedata' } | ForEach-Object Name
        }
        if ($other) { Info "Skipped from $label (engine and settings come from this fork): $($other -join ', ')" }
        # File by file, skipping Explorer files: SWR ships a hidden+system desktop.ini, which Copy-Item cannot overwrite.
        $dstRoot = Join-Path $Install 'gamedata'; $n = 0
        foreach ($f in Get-ChildItem -LiteralPath $gd.FullName -Recurse -File -Force) {
            if ($f.Name -in 'desktop.ini', 'Thumbs.db') { continue }
            $dst = Join-Path $dstRoot $f.FullName.Substring($gd.FullName.Length + 1)
            $dir = Split-Path -Parent $dst
            if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Force -Path $dir | Out-Null }
            Copy-Item -Force -LiteralPath $f.FullName -Destination $dst; $n++
        }
        Info "$label gamedata copied ($n files)"
    } finally { if ($tmp) { Remove-Item -LiteralPath $tmp -Recurse -Force } }
}

# --- 1. dependencies ---------------------------------------------------------------------------------------------
Step 'Dependencies'
$sevenZip = @((Get-Command 7z.exe -ErrorAction SilentlyContinue).Source,
    "$env:ProgramFiles\7-Zip\7z.exe", "${env:ProgramFiles(x86)}\7-Zip\7z.exe") |
    Where-Object { $_ -and (Test-Path -LiteralPath $_) } | Select-Object -First 1
if (-not $sevenZip) { throw '7-Zip not found. Install it (winget install 7zip.7zip) and run again.' }
Info "7-Zip: $sevenZip"

$exe = Join-Path $repo 'bin_x64\xrEngine.exe'
if (-not (Test-Path -LiteralPath $exe)) { throw "Missing $exe - build the engine first (docs/BUILDING_AND_TESTING.md)." }

function Test-SocDir($dir) { $dir -and ($dbFiles | Where-Object { -not (Test-Path -LiteralPath (Join-Path $dir $_)) }).Count -eq 0 }
if (-not $SocDir) {
    $SocDir = @(
        "${env:ProgramFiles(x86)}\Steam\steamapps\common\STALKER Shadow of Chernobyl",
        "${env:ProgramFiles(x86)}\GOG Galaxy\Games\STALKER Shadow of Chernobyl",
        'C:\GOG Games\S.T.A.L.K.E.R. Shadow of Chernobyl',
        (Join-Path (Split-Path -Parent $Install) 'S.T.A.L.K.E.R. Shadow of Chernobyl')
    ) | Where-Object { Test-SocDir $_ } | Select-Object -First 1
}
while (-not (Test-SocDir $SocDir)) {
    if ($SocDir) { Warn "No gamedata.db0..dbd in $SocDir" }
    $SocDir = Ask 'Path to vanilla S.T.A.L.K.E.R. Shadow of Chernobyl 1.0006 (folder with gamedata.db0)'
}
$SocDir = (Resolve-Path -LiteralPath $SocDir).Path
Info "SoC: $SocDir"

# --- 2. base install ---------------------------------------------------------------------------------------------
if (-not $Install) { throw 'No target folder specified. Pass -Install <game folder> or set $env:OGSR_SWR_INSTALL.' }
$marker = Join-Path $Install '.swr_test_setup'
if ((Test-Path -LiteralPath $Install) -and $Force) {
    if (-not (Test-Path -LiteralPath $marker)) { throw "$Install was not made by this script; delete it yourself or pick another -Install." }
    $running = Get-Process -Name xrEngine -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith($Install.TrimEnd('\') + '\', 'OrdinalIgnoreCase') }
    if ($running) { throw 'Close the game first.' }
    # $Install will be deleted below: refuse anything that is not clearly a disposable test folder.
    $full = (Resolve-Path -LiteralPath $Install).Path.TrimEnd('\')
    if ($full -eq [IO.Path]::GetPathRoot($full).TrimEnd('\')) { throw "Refusing to delete $full (-Force): it is a drive root. Pick another -Install." }
    $socFull = (Resolve-Path -LiteralPath $SocDir).Path.TrimEnd('\')
    if ($socFull -eq $full -or $socFull.StartsWith($full + '\', [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "Refusing to delete $full (-Force): it is or contains the vanilla SoC install ($socFull). Pick another -Install."
    }
    $repoFull = (Resolve-Path -LiteralPath $repo).Path.TrimEnd('\')
    if ($repoFull -eq $full -or $repoFull.StartsWith($full + '\', [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "Refusing to delete $full (-Force): it is or contains this repo ($repoFull). Pick another -Install."
    }
    if ($full -eq $env:USERPROFILE.TrimEnd('\')) { throw "Refusing to delete $full (-Force): it is your user profile. Pick another -Install." }
    Step "Removing $Install (-Force)"
    Remove-Item -LiteralPath $Install -Recurse -Force # db files are hard links: the SoC originals stay
}

if (Test-Path -LiteralPath $marker) {
    Step 'Install'
    Info "Already set up ($((Get-Content -LiteralPath $marker) -join '; ')). -Force rebuilds it."
} else {
    if ((Test-Path -LiteralPath $Install) -and (Get-ChildItem -LiteralPath $Install -Force | Select-Object -First 1)) {
        throw "$Install exists and is not empty. Pick another -Install or empty it."
    }
    # Resolve the archive before writing anything, so a missing download does not leave a half-built install.
    if (-not $SwrArchive) {
        $dl = Join-Path $env:USERPROFILE 'Downloads'
        $SwrArchive = Get-ChildItem -LiteralPath $dl -File -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -like 'SWR*' -and $_.Extension -in '.rar', '.7z', '.zip' } |
            Sort-Object LastWriteTime -Descending | Select-Object -First 1 -ExpandProperty FullName
    }
    while (-not $SwrArchive -or -not (Test-Path -LiteralPath $SwrArchive)) {
        Write-Host "`n  SWR not found. Download SWR_SoC_1.5.rar in a browser from:`n  $swrUrl" -ForegroundColor Yellow
        $SwrArchive = Ask 'Path to the downloaded SWR archive (or extracted folder)'
    }
    $SwrArchive = (Resolve-Path -LiteralPath $SwrArchive).Path
    Info "SWR: $SwrArchive"

    Step "Creating $Install"
    New-Item -ItemType Directory -Force -Path $Install | Out-Null
    $sameDrive = [IO.Path]::GetPathRoot($Install) -eq [IO.Path]::GetPathRoot($SocDir)
    foreach ($f in $dbFiles) {
        $src = Join-Path $SocDir $f; $dst = Join-Path $Install $f
        if ($sameDrive) { New-Item -ItemType HardLink -Path $dst -Target $src | Out-Null } else { Copy-Item -LiteralPath $src $dst }
    }
    Info "$($dbFiles.Count) db files $(if ($sameDrive) { 'hard-linked' } else { 'copied' })"
    Copy-Item -Recurse -LiteralPath (Join-Path $repo 'Game\Resources_SoC_1.0006\gamedata') $Install
    Info 'Fork gamedata copied'
    New-Item -ItemType Directory -Force -Path (Join-Path $Install 'bin_x64'), (Join-Path $Install '_appdata_') | Out-Null
    # The exe/pdb are deployed by prepare_scope_test.ps1 (step 5, with -NoBackup: there is no older exe to keep).
    Get-ChildItem -LiteralPath (Join-Path $repo 'bin_x64') -File -Filter *.dll | Copy-Item -Destination (Join-Path $Install 'bin_x64')
    Info 'bin_x64 DLLs copied from the repo build'
    # Like a plain vanilla test install: loose gamedata, appdata inside the install.
    $fsgame = @'
$app_data_root$		= true|		false|	$fs_root$|		_appdata_\
$game_data$   		= false|	true|	$fs_root$|		gamedata\
$game_ai$    		= true|		false|	$game_data$|		ai\
$game_spawn$    	= true|		false|	$game_data$|		spawns\
$game_anims$   		= true|		true|	$game_data$|		anims\
$game_levels$   	= true|		false|	$game_data$|		levels\
$game_meshes$    	= true|		true|	$game_data$|		meshes\
$game_dm$    		= true|		true|	$game_data$|		meshes\
$game_shaders$    	= true|		true|	$game_data$|		shaders\
$game_sounds$    	= true|		true|	$game_data$|		sounds\
$game_textures$    	= true|		true|	$game_data$|		textures\
$game_scripts$    	= true|		false|	$game_data$|		scripts\
$game_config$    	= true|		false|	$game_data$|		config\
$level$      		= false|	false|	$game_levels$
$game_saves$    	= true|		false|	$app_data_root$|	savedgames\
$logs$      		= true|		false|	$app_data_root$|	logs\
$screenshots$    	= true|		false|	$app_data_root$|	screenshots\
$mod_dir$ 		= false|	false|	$fs_root$|		mods\
'@
    [IO.File]::WriteAllText((Join-Path $Install 'fsgame.ltx'), (($fsgame -split "`r?`n") -join "`r`n") + "`r`n", $latin1)

    # --- 3. SWR ---------------------------------------------------------------------------------------------------
    Step 'SWR'
    Copy-GamedataFrom $SwrArchive 'SWR'
    Set-Content -LiteralPath $marker -Value "SoC=$SocDir", "SWR=$SwrArchive", "created=$(Get-Date -Format s)"
}

# --- 3b. 3D-scope pack -------------------------------------------------------------------------------------------
# Applied once per install (Lens= line in the marker), also to an install made before the pack existed.
if (-not $NoLensPack -and -not (Select-String -LiteralPath $marker -Pattern '^Lens=' -Quiet)) {
    Step '3D-scope pack'
    $pack = $LensPack
    if ($pack -match '^https?://') {
        $cache = Join-Path $env:LOCALAPPDATA 'OGSR-scope-test'
        $local = Join-Path $cache ([IO.Path]::GetFileName(([uri]$pack).AbsolutePath))
        New-Item -ItemType Directory -Force -Path $cache | Out-Null
        $oldPref = $ProgressPreference; $ProgressPreference = 'SilentlyContinue' # the progress bar slows downloads ~10x
        try {
            $remoteSize = [long]((Invoke-WebRequest -Uri $pack -Method Head -UseBasicParsing).Headers['Content-Length'] | Select-Object -First 1)
            if ((Test-Path -LiteralPath $local) -and (Get-Item -LiteralPath $local).Length -eq $remoteSize) { Info "Cached: $local" }
            else {
                Info "Downloading $pack ($([math]::Round($remoteSize / 1MB)) MB)"
                Invoke-WebRequest -Uri $pack -OutFile "$local.part" -UseBasicParsing
                Move-Item -Force -LiteralPath "$local.part" $local
            }
            $pack = $local
        } catch {
            Warn "Download failed: $($_.Exception.Message)"
            $pack = if (Test-Path -LiteralPath $local) { Info "Using the cached copy $local"; $local } else { $null }
        } finally { $ProgressPreference = $oldPref }
    }
    while ($pack -and -not (Test-Path -LiteralPath $pack)) {
        Warn "Scope pack not found: $pack"
        $pack = Ask 'Path to the 3D-scope pack (scopes_swr.zip or extracted folder; empty = skip, scopes stay 2D)'
    }
    if ($pack) {
        $pack = (Resolve-Path -LiteralPath $pack).Path
        Info "Pack: $pack"
        Copy-GamedataFrom $pack 'scope pack'
        Add-Content -LiteralPath $marker -Value "Lens=$pack"
    } else { Warn 'No scope pack applied: SWR scopes stay 2D.' }
}

# --- 4. 3D-scope weapons -----------------------------------------------------------------------------------------
Step '3D-scope weapons'
# Minimal .ltx reader: [section]:parent1,parent2 headers and key = value lines; #include is not followed (sections
# are collected from every file anyway). Enough to find 3dss_enabled through inheritance.
$sections = @{}
Get-ChildItem -LiteralPath (Join-Path $Install 'gamedata\config') -Recurse -File -Include *.ltx | ForEach-Object {
    $cur = $null
    foreach ($line in [IO.File]::ReadAllLines($_.FullName, $latin1)) {
        $l = ($line -replace ';.*$', '').Trim()
        if ($l -match '^\[([^\]]+)\]\s*(?::\s*(.+))?$') {
            $cur = @{ parents = @(if ($Matches[2]) { $Matches[2] -split ',' | ForEach-Object Trim }); keys = @{} }
            $sections[$Matches[1].Trim()] = $cur
        } elseif ($cur -and $l -match '^([^=]+?)\s*=\s*(.*)$') { $cur.keys[$Matches[1]] = $Matches[2].Trim() }
    }
}
function Get-Key($sec, $key, $depth = 0) {
    $s = $sections[$sec]
    if (-not $s -or $depth -gt 16) { return $null }
    if ($s.keys.ContainsKey($key)) { return $s.keys[$key] }
    foreach ($p in $s.parents) { $v = Get-Key $p $key ($depth + 1); if ($null -ne $v) { return $v } }
    $null
}
$spawn = [System.Collections.Generic.List[string]]::new()
$weapons = $sections.Keys | Where-Object { $_ -like 'wpn_*' -and (Get-Key $_ '3dss_enabled') -match '^(true|on|1)$' } | Sort-Object
# Variants (_m1, _arena, _coll, ...) share the base weapon's HUD model and lens; spawning them all fills the
# inventory, so only weapons without a variant suffix go into the kit. All are listed.
foreach ($w in $weapons) {
    $scope = if ((Get-Key $w 'scope_status') -eq '2') { Get-Key $w 'scope_name' }
    $ammo = ((Get-Key $w 'ammo_class') -split ',')[0]
    $variant = $w -match '_(m\d+|arena|coll|luckygun)$'
    Info "$w  scope: $(if ($scope) { $scope } else { 'built-in' })  ammo: $ammo$(if ($variant) { '  (variant, not spawned)' })"
    if ($variant) { continue }
    foreach ($s in $w, $scope, $ammo) { if ($s -and $s.Trim() -and -not $spawn.Contains($s.Trim())) { $spawn.Add($s.Trim()) } }
}
if (-not $weapons) {
    Warn 'No weapon section has 3dss_enabled = true: plain SWR has no 3D scope lenses, so every scope stays 2D.'
    Warn 'Run again without -NoLensPack (or with -LensPack <scopes_swr.zip>) to add the 3D-scope pack.'
}
$bind = Join-Path $Install 'gamedata\scripts\bind_stalker.script'
if (-not (Test-Path -LiteralPath $bind) -or -not (Select-String -LiteralPath $bind -Pattern 's3dss\.update' -Quiet)) {
    # The fork ships s3dss.script but no bind_stalker.script; vanilla's (inside the db files) never calls it.
    Warn 'No gamedata\scripts\bind_stalker.script calling s3dss.update(): 3D scopes stay 2D. Add the call (docs/MODDING.md).'
}

# --- 5. engine, shaders, settings, test kit ----------------------------------------------------------------------
$prep = @{ Install = $Install; NoBackup = $true }
if ($spawn.Count) { $prep.Spawn = [string[]]$spawn }
if ($Launch) { $prep.Launch = $true }
if ($Save) { $prep.Save = $Save }
& (Join-Path $PSScriptRoot 'prepare_scope_test.ps1') @prep
