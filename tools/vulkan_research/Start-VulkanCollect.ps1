#Requires -Version 7.0
<#
.SYNOPSIS
    One -vk_collect reference replay run (N7 V3a). Coordinator only; takes the shared test lock.

.DESCRIPTION
    Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code). Adapted from the N7 V0 run.ps1.

    The DX12 collector keeps its own -level_* switches; the launcher passes the whole chain
    (-level_live, -level_live_no_import, -level_grade_present, -level_materials, -level_surface,
    -level_foliage, -level_atmosphere, -level_rigid, -level_skin, -level_light_inputs,
    -level_hands, -level_deferred, -level_sun, -level_fx) next to -vk_collect.
    A V3a run has no UI capture unless -LevelUi adds -level_ui.

    Output in <OutRoot>\<Name>: args.txt, exit.txt, game.log, hashes.json and l\f<Frame>\ with
    main.sun{0,1,2}.{issued,trees,models}; module captures go to m\.

    The engine copies the whole command line into 512 bytes (xrCore.cpp), so it must stay
    under 511 characters; keep the install path short. The engine gets -level_live_dir l
    (relative to Play); the launcher moves it to <OutRoot>\<Name>\l after the run.

.PARAMETER Play
    Prepared game install: bin_x64 (with the Vulkan module), _appdata_ with the replay.

.PARAMETER DropCascade
    0, 1 or 2 runs the removed-caster control for that cascade; -1 (default) is a normal run.

.PARAMETER Loads
    Save loads of a reload pass (a test exe with OGSR_VK_RELOAD_AT set by the caller): 2. Default 1
    keeps the strict frame count.

.PARAMETER PlayFrames
    With -Loads: play frames of the replay the reload cuts, OGSR_VK_RELOAD_AT + 2.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Play,
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][string]$Name,
    [string]$OutRoot = 'D:\VKN7\o',
    [string]$Module,                 # Vulkan module DLL to copy next to the exe
    [string]$Replay = 'b.imr',       # file name in _appdata_
    [string]$Ltx = 'p.ltx',          # file name in _appdata_
    [string]$Start = 'server(all/single/alife/load) client(localhost)',
    [ValidatePattern('^\d+(,\d+)*$')][string]$Frame = '250',   # play frames, comma separated
    [string]$LtxSource,              # copied over _appdata_\$Ltx before the run (the engine rewrites it)
    [ValidateRange(-1, 2)][int]$DropCascade = -1,
    [ValidatePattern('^(|offview|cutout|(visual|tree)=\d{1,7})$')][string]$DropKind = '',
    [string]$MonitorScript = 'V:\BzExcluded\R5-Archive\Vulkan\N7-V0-20261223\movewin.ps1',
    [string]$Monitor = 'DELA1EB',
    [int]$TimeoutSec = 600,
    [string[]]$ExpectSwitch = @(),   # NAME=VALUE the caller set in the environment (RESIZE_AT, PLANT_EMIT)
    [ValidateRange(1, 8)][int]$Loads = 1,
    [int]$PlayFrames,
    [switch]$LevelUi,
    [switch]$NoGrass,
    [switch]$DryRun
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\R5Game.ps1"
if (($Loads -gt 1) -ne ($PlayFrames -gt 0)) { throw '-Loads and -PlayFrames go together' }
$outDir = Join-Path $OutRoot $Name
if (Test-Path -LiteralPath $outDir) { throw "$outDir already exists" }
if ($Start -notmatch 'server\(([^/]+)/') { throw '-Start names no save' }
$save = "$($Matches[1]).sav"
$game = Join-Path $Play 'bin_x64\xrEngine.exe'

$chain = '-level_live -level_live_no_import -level_grade_present -level_materials -level_surface -level_foliage ' +
    '-level_atmosphere -level_rigid -level_skin -level_light_inputs -level_hands -level_deferred -level_sun -level_fx'
$ui = if ($LevelUi) { '-level_ui ' } else { '' }
$argLine = "-ltx $Ltx -bg_window -renderer_r5_vk -vk_validation -vk_live -vk_world -vk_collect $ui$chain " +
    "-immersion_sim -immersion_reference -immersion_replay $Replay -start $Start " +
    "-level_live_dir l -level_live_frames $Frame"
$length = $argLine.Length + $game.Length + 3   # quotes and the space after the exe
if ($length -ge 511) { throw "argument line too long: $length; use a shorter -Play or file names" }
if ($DryRun) { "length=$length"; $argLine; return }

. $MonitorScript
$bounds = Get-R5Monitor $Monitor
if (-not $bounds) { throw "monitor $Monitor not found" }

& "$HOME/agent-mutex/Invoke-AgentMutex.ps1" -Owner "Vulkan N7 V3a / $Name" -WaitSeconds 600 -Run {
    Assert-R5NoGame
    try {
        New-Item -ItemType Directory -Force $outDir | Out-Null
        Copy-Item -LiteralPath $Exe -Destination $game -Force
        if ($Module) { Copy-Item -LiteralPath $Module -Destination (Join-Path $Play 'bin_x64\renderer_r5_vk.dll') -Force }
        Remove-Item "$Play\_appdata_\logs", "$Play\_appdata_\immersion_replay", "$Play\l" -Recurse -Force -ErrorAction SilentlyContinue
        if ($LtxSource) { Copy-Item -LiteralPath $LtxSource -Destination "$Play\_appdata_\$Ltx" -Force }
        New-Item -ItemType Directory -Force "$Play\_appdata_\logs", "$Play\_appdata_\immersion_replay" | Out-Null
        $inputs = @($game, "$Play\_appdata_\$Replay", "$Play\_appdata_\$Ltx", "$Play\_appdata_\savedgames\$save")
        if ($Module) { $inputs += Join-Path $Play 'bin_x64\renderer_r5_vk.dll' }
        $inputs |
            ForEach-Object { Get-FileHash -LiteralPath $_ } | Select-Object Path, Hash | ConvertTo-Json | Set-Content "$outDir\hashes.json"
        $argLine | Set-Content "$outDir\args.txt"
        # Module captures (world, f<play>) stay out of the engine's l\f<play>. The module needs an empty directory.
        New-Item -ItemType Directory "$outDir\m" | Out-Null
        $env:OGSR_VK_WORLD_CAPTURE = "$outDir\m"
        if ($DropCascade -ge 0) { $env:OGSR_VK_DROP_CASTER = "$DropCascade$(if ($DropKind) { ":$DropKind" })" }
        else { Remove-Item Env:OGSR_VK_DROP_CASTER -ErrorAction SilentlyContinue }
        # Not a switch: the argument line is at its limit.
        if ($NoGrass) { $env:OGSR_VK_NO_GRASS = '1' }
        else { Remove-Item Env:OGSR_VK_NO_GRASS -ErrorAction SilentlyContinue }
        $p = Start-Process -FilePath $game -ArgumentList $argLine -WorkingDirectory $Play -PassThru `
            -RedirectStandardOutput "$outDir\stdout.txt" -RedirectStandardError "$outDir\stderr.txt"
        Register-R5Game $p
        $null = $p.Handle
        $timedOut = Wait-R5OnMonitor $p $TimeoutSec $bounds "$outDir\window.txt"
        if ($timedOut) { taskkill /PID $p.Id /T /F | Out-Null; $p.WaitForExit(30000) | Out-Null }
        $exit = if ($timedOut) { 'timeout' } else { $p.ExitCode }
        "$exit" | Set-Content "$outDir\exit.txt"
        Copy-Item -LiteralPath "$Play\_appdata_\$Ltx" "$outDir\run.ltx"   # as the engine rewrote it
        # The engine writes its captures to <Play>\l: a relative path keeps the command line short.
        if (Test-Path -LiteralPath "$Play\l") { Move-Item -LiteralPath "$Play\l" -Destination "$outDir\l" }
        $log = Get-ChildItem "$Play\_appdata_\logs" -Filter *.log -ErrorAction SilentlyContinue |
            Sort-Object LastWriteTime | Select-Object -Last 1
        if ($log) {
            Copy-Item $log.FullName "$outDir\game.log"
            Select-String -LiteralPath "$outDir\game.log" -Pattern 'R5VK collect (validate|no_device|capture|control|submit|static)' |
                ForEach-Object Line
        }
        "name=$Name exit=$exit"
    }
    finally { Close-R5Game }
}

# A collection error stops the harvest but the replay still exits 0: check_run.py refuses such a run.
$count = if ($Loads -gt 1) { '--frames', $PlayFrames, '--loads', $Loads } else { '--replay', "$Play\_appdata_\$Replay" }
# The switches this run set, and those the caller declared: check_run.py refuses a missing or any other one.
$switches = @("OGSR_VK_WORLD_CAPTURE=$outDir\m") + $ExpectSwitch
if ($DropCascade -ge 0) { $switches += "OGSR_VK_DROP_CASTER=$DropCascade$(if ($DropKind) { ":$DropKind" })" }
if ($NoGrass) { $switches += 'OGSR_VK_NO_GRASS=1' }
if ($Loads -gt 1) { $switches += "OGSR_VK_RELOAD_AT=$($PlayFrames - 2)" }
python -B "$PSScriptRoot\check_run.py" @count --captured $Frame @($switches | ForEach-Object { "--expect-switch=$_" }) $outDir
if ($LASTEXITCODE) { throw "$Name is refused; see $outDir\game.log" }
# A view without a sun has nothing to write (sun=0 written=0).
foreach ($f in $Frame -split ',') {
    $captured = Select-String -LiteralPath "$outDir\game.log" -Quiet -Pattern "R5VK collect capture play=$f (sun=1 written=1|sun=0 )"
    if (-not $captured) { throw "play $f was not captured; see $outDir\game.log" }
}
