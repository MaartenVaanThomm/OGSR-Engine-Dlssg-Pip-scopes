#Requires -Version 7.0
<#
R4-only scouting for V5: plays the viewpoints, dumps candidate frames and prints class sizes,
the R4 repeat, what sun shafts, the lens flare and a weakened bloom change, and the pond water mask
(scout_v5.py). No Vulkan run and no Vulkan colour. The lead runs it; every launch takes the shared
test lock. Frames are fixed from its numbers before the first Vulkan score.

Runs per viewpoint: r4-a, r4-b, r4-sunless (r2_sun_lumscale 0), r4-nograss (-r4_no_grass); stock
and sun add r4-noshafts (r_sunshafts_mode st_opt_off), r4-noflare (r_lens_flare off) and r4-weakbloom
(ssfx_bloom_1 (10, 1, 0, 0), ssfx_bloom_2 (1, 0, 0, 0)); shots adds r4-weakbloom; marks adds
r4-nomarks (r__wallmark_ttl 1).
sun and marks move the actor with a generated bind_stalker.script (place\make_place_script.py):
sun sets -SunTime and -SunWeather and faces -SunYaw; marks stands at -WallPos facing -WallYaw.
A run is skipped as complete only if it used the same exe and the same generated script; after any
other change (replay, ltx) use another -OutRoot.
-Exe: the R4 build with the pre_forward dump and drawcounts lines (worker A). Without them the
script still runs and reports effects and counts as not measured.
Resumable: a run whose folder has the dump manifest, game.log, no failed.txt and this exe's hash is
skipped; any other folder of that name is renamed to <name>.old-<time>, never overwritten. While
another engine runs or the test lock is busy, the run is retried every 60 s for up to 8 h.
-CountsOnly (with another -OutRoot): only the r4-a run of each viewpoint and only the log counts, for a
second pass with an exe that logs more.
Disk: about 0.3 GB per dumped frame and run, about 20 GB for everything.
-Monitor: DELA252 (AW2725DF) normally; DELA1EB (DELL) while D:\N8M2\use-dell.txt exists.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D
#>
param(
    [Parameter(Mandatory)][string]$Exe,
    [string]$Play = 'D:\V4R',
    [string]$OutRoot = 'D:\VKN7\s',
    [string]$Level = 'D:\Build\OGSR-vulkan-native\n4\N42-raw\level.geom',
    [string[]]$DrawLogs = @('D:\VKN7\o\stock-vk\game.log', 'D:\VKN7\o\torch-vk\game.log'),
    [ValidateSet('stock', 'torch', 'pond', 'fire', 'shots', 'sun', 'marks')][string[]]$Viewpoints = @('stock', 'torch', 'pond', 'fire', 'shots', 'sun', 'marks'),
    [double]$SunYaw = 85.2,
    [string]$SunTime = '08:00',
    [string]$SunWeather = 'default_np_clear3',
    [double[]]$WallPos = @(-158.5, -20.08, -138.68),
    [double]$WallYaw = -89.9,
    [string]$Monitor = $(if (Test-Path 'D:\N8M2\use-dell.txt') { 'DELA1EB' } else { 'DELA252' }),
    [switch]$CountsOnly,
    [switch]$DryRun
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\R5Game.ps1"
$env:PYTHONDONTWRITEBYTECODE = '1'
$archive = 'V:\BzExcluded\R5-Archive\Vulkan\N7-V0-20261223'
$repo = "$PSScriptRoot\..\renderer_research"
$game = "$Play\bin_x64\xrEngine.exe"
$save = "$Play\_appdata_\savedgames\test.sav"
$override = "$Play\gamedata\scripts\bind_stalker.script"
$views = @{
    stock = @{ Replay = "$repo\route\fixtures\cordon.imr"; Frames = '800,1000,1200,1400,1600,1769' }
    torch = @{ Replay = "$PSScriptRoot\v5\torch-hold.imr"; Frames = '800,1000,1200' }
    pond  = @{ Replay = "$PSScriptRoot\v5\pond-v5.imr"; Frames = '900,1100' }
    fire  = @{ Replay = "$repo\level_action\cordon-hands.imr"; Frames = '490' }
    shots = @{ Replay = "$PSScriptRoot\v5\shots-v5.imr"; Frames = '998,1004' }
    sun   = @{ Replay = "$PSScriptRoot\v5\sun.imr"; Frames = '900,1100' }
    marks = @{ Replay = "$PSScriptRoot\v5\marks-v5.imr"; Frames = '850,1200' }
}
$extra = @{
    stock = 'r4-noshafts', 'r4-noflare', 'r4-weakbloom'
    sun   = 'r4-noshafts', 'r4-noflare', 'r4-weakbloom'
    shots = @('r4-weakbloom')
    marks = @('r4-nomarks')
}

$base = @(Get-Content -LiteralPath "$archive\frozen\p.ltx" |
        Where-Object { ($_ -split ' ')[0] -notin 'r_aa_mode', 'rs_detail' }) + 'r_aa_mode st_opt_off'
foreach ($key in 'r_sunshafts_mode', 'r_lens_flare') {
    $line = @($base | Where-Object { ($_ -split ' ')[0] -eq $key })
    "base ltx: $(if ($line) { $line -join '; ' } else { "$key not set (engine default)" })"
    if ($line | Where-Object { $_ -match ' (st_opt_off|off)\s*$' }) { throw "$key is already off in the base ltx" }
}
function Set-Key($lines, $key, $value) { @($lines | Where-Object { ($_ -split ' ')[0] -ne $key }) + "$key $value" }

if (-not $DryRun) {
    if ((Get-FileHash -LiteralPath $save).Hash -ne '7BD26E8808CD0A81D2CE005F40715968FC89279173359CA079CEED5B1E471799') {
        throw 'test.sav is not the pinned route save'
    }
    . "$archive\movewin.ps1"
    $bounds = Get-R5Monitor $Monitor
    if (-not $bounds) { throw "monitor $Monitor not found" }
    New-Item -ItemType Directory -Force $OutRoot | Out-Null
}
"monitor=$Monitor"

$exeHash = if (Test-Path -LiteralPath $Exe) { (Get-FileHash -LiteralPath $Exe).Hash }
if (-not $DryRun -and -not $exeHash) { throw "$Exe not found" }
function Test-Complete($dir, $scriptHash) {
    foreach ($file in 'dump\manifest.jsonl', 'game.log', 'hashes.json') {
        if (-not (Test-Path -LiteralPath "$dir\$file")) { return $false }
    }
    if (Test-Path -LiteralPath "$dir\failed.txt") { return $false }
    $ran = @(Get-Content -LiteralPath "$dir\hashes.json" -Raw | ConvertFrom-Json) |
        Where-Object { $_.Path -like '*\xrEngine.exe' }
    $placed = @(Get-Content -LiteralPath "$dir\hashes.json" -Raw | ConvertFrom-Json) |
        Where-Object { $_.Path -like '*bind_stalker.script' }
    return $exeHash -and $ran.Hash -eq $exeHash -and $placed.Hash -eq $scriptHash
}
# The generated script that moves the actor, or $null for a viewpoint played from the save as it is.
function New-ViewScript($view) {
    if ($view -notin 'pond', 'sun', 'marks') { return }
    $out = "$OutRoot\$view-bind_stalker.script"
    if ($DryRun) { $out = "$env:TEMP\n7-$view-bind_stalker.script" }
    $configs = "$Play\gamedata.sq_configs"
    switch ($view) {
        'pond' { python "$PSScriptRoot\pond\make_pond_script.py" $configs $out }
        'sun' { python "$PSScriptRoot\place\make_place_script.py" $configs $out --yaw $SunYaw --time $SunTime --weather $SunWeather }
        'marks' { python "$PSScriptRoot\place\make_place_script.py" $configs $out --yaw $WallYaw --pos $WallPos }
    }
    if ($LASTEXITCODE) { throw "making the $view script failed" }
    $out
}

foreach ($view in $Viewpoints) {
    $names = @('r4-a', 'r4-b', 'r4-sunless', 'r4-nograss') + @($extra[$view] | Where-Object { $_ })
    $viewScript = New-ViewScript $view
    $scriptHash = if ($viewScript) { (Get-FileHash -LiteralPath $viewScript).Hash }
    if ($CountsOnly) { $names = @('r4-a') }
    foreach ($name in $names) {
        $outDir = "$OutRoot\$view-$name"
        $ltx = switch ($name) {
            'r4-sunless' { Set-Key $base 'r2_sun_lumscale' '0' }
            'r4-noshafts' { Set-Key $base 'r_sunshafts_mode' 'st_opt_off' }
            'r4-noflare' { Set-Key $base 'r_lens_flare' 'off' }
            'r4-nomarks' { Set-Key $base 'r__wallmark_ttl' '1' }
            'r4-weakbloom' { Set-Key (Set-Key $base 'ssfx_bloom_1' '(10, 1, 0, 0)') 'ssfx_bloom_2' '(1, 0, 0, 0)' }
            default { $base }
        }
        $noGrass = if ($name -eq 'r4-nograss') { '-r4_no_grass ' }
        $argLine = "-ltx v4.ltx -bg_window -nodlssg -immersion_sim -immersion_reference -immersion_replay p.imr " +
            "-r4_reference_pose $noGrass-r4_attach_dump_frames $($views[$view].Frames) -r4_attach_dump_max_mb 4096 " +
            "-r4_attach_dump_dir $outDir\dump -start server(test/single/alife/load) client(localhost)"
        if ($argLine.Length + $game.Length + 3 -ge 511) { throw 'argument line too long' }
        $state = if (Test-Complete $outDir $scriptHash) { 'complete, skipped' }
            elseif (Test-Path -LiteralPath $outDir) { 'incomplete or another exe, moved aside and rerun' }
            else { 'to run' }
        if ($DryRun) { "$view-$name ($state): $argLine"; continue }
        "$view-${name}: $state"
        $deadline = (Get-Date).AddHours(8)
        while ($state -ne 'complete, skipped') {
            if (Test-Path -LiteralPath $outDir) {
                Rename-Item -LiteralPath $outDir -NewName "$view-$name.old-$(Get-Date -Format yyyyMMdd-HHmmss-fff)"
            }
            try {
                & "$HOME/agent-mutex/Invoke-AgentMutex.ps1" -Owner "Vulkan N7 V5 scout / $view-$name" -WaitSeconds 7000 -Run {
                    Assert-R5NoGame
                    try {
                        if (Test-Path -LiteralPath $override) { throw "$override already exists" }
                        New-Item -ItemType Directory $outDir | Out-Null
                        $done = $false
                        try {
                            if ($viewScript) {
                                New-Item -ItemType Directory -Force (Split-Path $override) | Out-Null
                                Copy-Item -LiteralPath $viewScript $override
                            }
                            Copy-Item -LiteralPath $Exe -Destination $game -Force
                            Set-Content "$Play\_appdata_\v4.ltx" $ltx
                            Copy-Item "$archive\frozen\vis_prefetch.ltx" "$Play\_appdata_\vis_prefetch.ltx" -Force
                            Copy-Item -LiteralPath $views[$view].Replay "$Play\_appdata_\p.imr" -Force
                            Remove-Item "$Play\_appdata_\logs", "$Play\_appdata_\immersion_replay" -Recurse -Force -ErrorAction SilentlyContinue
                            New-Item -ItemType Directory -Force "$Play\_appdata_\logs", "$Play\_appdata_\immersion_replay" | Out-Null
                            $argLine | Set-Content "$outDir\args.txt"
                            @($game, "$Play\_appdata_\p.imr", "$Play\_appdata_\v4.ltx", $save) + @(if ($viewScript) { $override }) |
                                ForEach-Object { Get-FileHash -LiteralPath $_ } | Select-Object Path, Hash | ConvertTo-Json |
                                Set-Content "$outDir\hashes.json"
                            $p = Start-Process -FilePath $game -ArgumentList $argLine -WorkingDirectory $Play -PassThru
                            Register-R5Game $p
                            $null = $p.Handle
                            $timedOut = Wait-R5OnMonitor $p 900 $bounds "$outDir\window.txt"
                            if ($timedOut) { taskkill /PID $p.Id /T /F | Out-Null; $p.WaitForExit(30000) | Out-Null }
                            $log = Get-ChildItem "$Play\_appdata_\logs" -Filter *.log -ErrorAction SilentlyContinue |
                                Sort-Object LastWriteTime | Select-Object -Last 1
                            if ($log) { Copy-Item $log.FullName "$outDir\game.log" }
                            if ($timedOut -or $p.ExitCode -or -not (Test-Path "$outDir\dump\manifest.jsonl")) {
                                throw "$view-$name failed; see $outDir"
                            }
                            $done = $true
                        }
                        finally {
                            if (-not $done) { Set-Content -LiteralPath "$outDir\failed.txt" "$view-$name did not finish" }
                            if ($viewScript) { Remove-Item -LiteralPath $override -Force -ErrorAction SilentlyContinue }
                        }
                    }
                    finally { Close-R5Game }
                }
                break
            }
            catch {
                # Someone else has the machine: wait. Anything else stops the script.
                if ("$_" -notmatch 'xrEngine or cdb already running|busy after \d+ s' -or (Get-Date) -gt $deadline) { throw }
                "$view-${name}: $_ Retrying in 60 s."
                Start-Sleep -Seconds 60
            }
        }
        foreach ($key in 'r_sunshafts_mode', 'r_lens_flare', 'r2_sun_lumscale', 'r__wallmark_ttl', 'ssfx_bloom_1', 'ssfx_bloom_2') {
            if (Select-String -LiteralPath "$outDir\game.log" -SimpleMatch "Unknown command: $key" -Quiet) {
                throw "$view-$name did not accept $key"
            }
        }
    }
    if ($DryRun) { continue }
    if ($CountsOnly) {
        python "$PSScriptRoot\scout_v5.py" $OutRoot --viewpoints $view --counts-only --out "$OutRoot\counts-$view.json"
        if ($LASTEXITCODE) { throw "scout_v5.py failed for $view" }
        continue
    }
    if ($view -eq 'pond') {
        # Is the player at the viewpoint, looking the right way, with water visible?
        python "$PSScriptRoot\pond\pond_check.py" "$OutRoot\pond-r4-a" $Level @DrawLogs
        if ($LASTEXITCODE) { 'pond check failed; see the lines above' }
    }
    python "$PSScriptRoot\scout_v5.py" $OutRoot --viewpoints $view --images --level $Level `
        --draw-logs @DrawLogs --out "$OutRoot\scout-$view.json"
    if ($LASTEXITCODE) { throw "scout_v5.py failed for $view" }
}
