#Requires -Version 7.0
<#
V4 captures for one viewpoint: R4 references and the Vulkan runs with the same install, exe, save,
replay, frames and resolution, no temporal AA, live wind on both sides. Grass is on unless -NoGrass,
which turns it off on both sides (-r4_no_grass; rs_detail is a Debug-only command); a -NoGrass
Vulkan run that logs any grass draw fails, a grass-on run fails if a captured frame draws none.
The Vulkan side's section draw counts (sent by the engine, recorded by the module) must agree. The lead launches; every
launch takes the shared test lock. Run r4-a,r4-b first (the default) and score that repeat before
any Vulkan run. r4-sunless (sun at zero) gives the scorer's unlit class. Every run's wind values are
checked against r4-a's. score_v4.py scores the folders.

-Route stock or torch is one of the plan's two routes (N7.md M1): the repo's replay, the pinned
test save and the frames below. It needs a disposable OGSR+GA install with savedgames\test.sav as
-Play; the save does not load on vanilla. Keep -Play short (E:\Gry\V4R fits, 19 characters at most).
-HeightFogOffTest (test only, with -Only vk) turns ssfx_height_fog off for one Vulkan run of the
first frame and passes only if the engine rejects the views as height_fog_off and no frame is
submitted. Its folder, <Prefix>-fogoff, is not a capture for the scorer.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
#>
param(
    [Parameter(Mandatory)][string]$Exe,       # built from this branch: it logs the wind
    [string]$Module,                          # Vulkan module; needed for the vk runs
    [Parameter(Mandatory)][string]$Prefix,    # names the viewpoint, for example trees
    [ValidateSet('', 'stock', 'torch')][string]$Route = '',
    [string]$Replay = 'b.imr',                # file name in _appdata_
    [string]$Start = 'server(all/single/alife/load) client(localhost)',
    [string]$Frames = '80,250',   # b.imr ends before play 800
    [string]$Play = 'D:\VKN7\V3\play',
    [string]$OutRoot = 'D:\VKN7\o',
    [string]$Monitor = 'DELA1EB',
    [ValidateRange(0, 2)][int]$DropCascade = 0,
    [ValidateSet('r4-a', 'r4-b', 'r4-sunless', 'vk', 'vk-b', 'vk-offview', 'vk-cutout')][string[]]$Only = @('r4-a', 'r4-b', 'r4-sunless'),
    [int]$TimeoutSec = 600,                   # per Vulkan run; a limit, not a criterion
    # The casters predict_casters.py chose; -1 keeps the first offview or cutout caster.
    [int]$OffviewVisual = -1,
    [int]$CutoutVisual = -1,
    [int]$CutoutTreeVisual = -1,              # a tree record; wins over CutoutVisual
    [ValidateRange(-1, 2)][int]$CutoutCascade = -1,   # -1: DropCascade
    [switch]$HeightFogOffTest,
    [switch]$NoGrass,                         # grass off on both sides; for a comparison that needs it
    [switch]$DryRun
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\R5Game.ps1"
$archive = 'V:\BzExcluded\R5-Archive\Vulkan\N7-V0-20261223'
if ($HeightFogOffTest -and "$Only" -cne 'vk') { throw '-HeightFogOffTest takes -Only vk' }
if (($Only -like 'vk*') -and -not $Module) { throw '-Module is needed for the Vulkan runs' }
$fixture = $null
if ($Route) {
    if (-not $PSBoundParameters.ContainsKey('Play')) { throw '-Route needs -Play: an OGSR+GA copy with test.sav' }
    $repo = "$PSScriptRoot\..\renderer_research"
    $fixture, $digest, $frameList = if ($Route -eq 'stock') {
        "$repo\route\fixtures\cordon.imr", 'CE35BB79D0CD6DED20C2296E851A6E7087D9458B1E94C3067765E6E79E18C296', '250,800,1769'
    } else {
        # The torch is on for plays 490 through 759.
        "$repo\level_action\cordon-hands.imr", '90A97DE7300E906F45EE9556BDC6A660DD312432887E0EB91AF8B062FC2D8466', '250,490,710,759'
    }
    if ((Get-FileHash -LiteralPath $fixture).Hash -ne $digest) { throw "$fixture is not the recorded $Route replay" }
    $Replay = "$($Route[0]).imr" # s.imr, t.imr: the engine command line is close to its limit
    if (-not $PSBoundParameters.ContainsKey('Start')) { $Start = 'server(test/single/alife/load) client(localhost)' }
    if (-not $PSBoundParameters.ContainsKey('Frames')) { $Frames = $frameList }
}
if ($Start -notmatch 'server\(([^/]+)/') { throw '-Start names no save' }
$save = "$($Matches[1]).sav"
if ($Route -and -not $DryRun -and (Get-FileHash -LiteralPath "$Play\_appdata_\savedgames\$save").Hash -ne
    '7BD26E8808CD0A81D2CE005F40715968FC89279173359CA079CEED5B1E471799') { throw "$save is not the pinned route save" }

$set = @('r_aa_mode st_opt_off')
$added = $set | ForEach-Object { ($_ -split ' ')[0] }
$keys = @($added) + 'rs_detail' # unknown to Release builds
$ltx = @(Get-Content -LiteralPath "$archive\frozen\p.ltx" | Where-Object { ($_ -split ' ')[0] -notin $keys }) + $set
# Neither side draws these two passes, so R4 must not either. A missing key means the engine default: refuse.
foreach ($key in 'ssfx_shadows_enable', 'ssfx_sss_enable') {
    $values = @($ltx | Where-Object { ($_ -split ' ')[0] -eq $key } | ForEach-Object { ($_ -split ' ', 2)[1].Trim() })
    if (-not $values -or ($values | Where-Object { $_ -ne 'off' })) { throw "$key must be off in the run ltx" }
}
# The engine refuses the Vulkan run without R4's height fog, which the module always applies.
$values = @($ltx | Where-Object { ($_ -split ' ')[0] -eq 'ssfx_height_fog' } | ForEach-Object { ($_ -split ' ', 2)[1].Trim() })
if (-not $values -or ($values | Where-Object { $_ -ne 'on' })) { throw 'ssfx_height_fog must be on in the run ltx' }
$ltxFile = "$OutRoot\$Prefix.ltx"
if ($HeightFogOffTest) {
    $ltx = @($ltx | ForEach-Object { if (($_ -split ' ')[0] -eq 'ssfx_height_fog') { 'ssfx_height_fog off' } else { $_ } })
    $ltxFile = "$OutRoot\$Prefix-fogoff.ltx"
}
$sunlessFile = "$OutRoot\$Prefix-sunless.ltx"
$sunless = @($ltx | Where-Object { ($_ -split ' ')[0] -ne 'r2_sun_lumscale' }) + 'r2_sun_lumscale 0'

# A setting the engine did not take makes the run worthless.
function Assert-Log($log, $name, [string]$required) {
    if (-not (Test-Path -LiteralPath $log)) { throw "$name has no game.log" }
    $keys = @($added) + $(if ($name -eq 'r4-sunless') { 'r2_sun_lumscale' })
    foreach ($key in $keys) {
        if (Select-String -LiteralPath $log -SimpleMatch "Unknown command: $key" -Quiet) { throw "$name did not accept $key" }
    }
    if ($required -and -not (Select-String -LiteralPath $log -SimpleMatch $required -Quiet)) {
        throw "$name log lacks '$required'"
    }
}

# No grass draw in any frame, and for each captured play the module recorded what the engine sent.
function Assert-Sections($log, $name, $frames) {
    $sent = $null
    $checked = @{}
    foreach ($line in Get-Content -LiteralPath $log) {
        if ($line -match 'R5VK collect sent play=(\d+) (.*\S)') { $sent = @($Matches[1], $Matches[2]) }
        elseif ($line -match 'R5VK sections recorded (.*\S)') {
            $recorded = $Matches[1]
            if ($NoGrass -and $recorded -notmatch ' grass=0 ') { throw "$name drew grass: $recorded" }
            if ($sent) {
                if ($recorded -cne $sent[1]) { throw "$name play $($sent[0]): sent '$($sent[1])', recorded '$recorded'" }
                $checked[$sent[0]] = $recorded
                $sent = $null
            }
        }
    }
    foreach ($f in $frames) {
        if (-not $checked[$f]) { throw "$name play $f has no sent and recorded section counts" }
        if (-not $NoGrass -and $checked[$f] -notmatch ' grass=[1-9]') { throw "$name play $f drew no grass: $($checked[$f])" }
        "$name play $f $($checked[$f])"
    }
}

# Wind of each captured play frame, as logged by the engine.
function Get-Wind($log) {
    $wind = @{}
    Select-String -LiteralPath $log -Pattern '(R4DUMP|R5VK collect) wind play=(\d+) v=(\S+)' | ForEach-Object {
        $wind[$_.Matches[0].Groups[2].Value] = $_.Matches[0].Groups[3].Value
    }
    $wind
}

foreach ($name in $Only) {
    $outDir = "$OutRoot\$Prefix-$name"
    $runLtx = if ($name -eq 'r4-sunless') { $sunlessFile } else { $ltxFile }
    if (-not $DryRun) {
        if (Test-Path -LiteralPath $outDir) { throw "$outDir already exists" }
        New-Item -ItemType Directory -Force $OutRoot | Out-Null
        Set-Content -LiteralPath $ltxFile -Value $ltx    # the engine rewrites the run copy on exit
        Set-Content -LiteralPath $sunlessFile -Value $sunless
        if ($fixture) { Copy-Item -LiteralPath $fixture -Destination "$Play\_appdata_\$Replay" -Force }
    }
    if ($name -like 'vk*') {
        if (-not $DryRun) { Copy-Item "$archive\frozen\vis_prefetch.ltx" "$Play\_appdata_\vis_prefetch.ltx" -Force }
        $drop = @{}
        if ($name -in 'vk-offview', 'vk-cutout') { $visual = if ($name -eq 'vk-offview') { $OffviewVisual } else { $CutoutVisual }
            $kind = if ($visual -ge 0) { "visual=$visual" } else { $name.Substring(3) }
            $cascade = $DropCascade
            if ($name -eq 'vk-cutout') {
                if ($CutoutTreeVisual -ge 0) { $kind = "tree=$CutoutTreeVisual" }
                if ($CutoutCascade -ge 0) { $cascade = $CutoutCascade } }
            $drop = @{ DropCascade = $cascade; DropKind = $kind } }
        if ($HeightFogOffTest) {
            $first = ($Frames -split ',')[0]
            $outDir = "$OutRoot\$Prefix-fogoff"
            try {
                & "$PSScriptRoot\Start-VulkanCollect.ps1" -Play $Play -Exe $Exe -Module $Module -Name "$Prefix-fogoff" `
                    -OutRoot $OutRoot -Replay $Replay -Start $Start -Ltx v4.ltx -LtxSource $ltxFile -Frame $first `
                    -Monitor $Monitor -TimeoutSec $TimeoutSec -NoGrass:$NoGrass -DryRun:$DryRun
            }
            catch {
                # No frame is captured: that is the expected end of this run.
                if ("$_" -notlike "play $first was not captured*") { throw }
            }
            if ($DryRun) { continue }
            $log = "$outDir\game.log"
            if ((Get-Content -LiteralPath "$outDir\exit.txt") -ne '0') { throw "$name fog off: the game did not exit cleanly" }
            if (-not (Select-String -LiteralPath $log -Quiet -Pattern 'R5VK collect validate result=FAIL .*token=height_fog_off .*fatal=1')) {
                throw "no fatal height_fog_off line in $log"
            }
            if (Select-String -LiteralPath $log -Quiet -Pattern 'R5VK collect capture play=|R5VK deferred lighting recorded') {
                throw "a frame was submitted with the height fog off; see $log"
            }
            if (Get-ChildItem "$outDir\m" -Filter 'f*' -Directory) { throw "the module captured a frame; see $outDir\m" }
            "height_fog_off: rejected, no frame submitted"
            continue
        }
        & "$PSScriptRoot\Start-VulkanCollect.ps1" -Play $Play -Exe $Exe -Module $Module -Name "$Prefix-$name" `
            -OutRoot $OutRoot -Replay $Replay -Start $Start -Ltx v4.ltx -LtxSource $ltxFile -Frame $Frames `
            -Monitor $Monitor -TimeoutSec $TimeoutSec -NoGrass:$NoGrass -DryRun:$DryRun @drop
        if ($DryRun) { continue }
        if ($drop.Count -and -not (Select-String -LiteralPath "$outDir\game.log" -Quiet -Pattern 'drop_caster .* applied=1')) {
            throw "$name removed no caster; choose another cascade or frame"
        }
    }
    else {
        $game = "$Play\bin_x64\xrEngine.exe"
        $argLine = "-ltx v4.ltx -bg_window -nodlssg -immersion_sim -immersion_reference -immersion_replay $Replay " +
            "-r4_reference_pose $(if ($NoGrass) { '-r4_no_grass ' })-r4_attach_dump_frames $Frames -r4_attach_dump_dir $outDir\dump -start $Start"
        if ($argLine.Length + $game.Length + 3 -ge 511) { throw 'argument line too long' }
        if ($DryRun) { "${name}: $argLine"; continue }
        . "$archive\movewin.ps1"
        $bounds = Get-R5Monitor $Monitor
        if (-not $bounds) { throw "monitor $Monitor not found" }
        & "$HOME/agent-mutex/Invoke-AgentMutex.ps1" -Owner "Vulkan N7 V4 R4 / $Prefix-$name" -WaitSeconds 600 -Run {
            Assert-R5NoGame
            try {
                New-Item -ItemType Directory $outDir | Out-Null
                Copy-Item -LiteralPath $Exe -Destination $game -Force
                Copy-Item -LiteralPath $runLtx "$Play\_appdata_\v4.ltx" -Force
                Copy-Item "$archive\frozen\vis_prefetch.ltx" "$Play\_appdata_\vis_prefetch.ltx" -Force
                Remove-Item "$Play\_appdata_\logs", "$Play\_appdata_\immersion_replay" -Recurse -Force -ErrorAction SilentlyContinue
                New-Item -ItemType Directory -Force "$Play\_appdata_\logs", "$Play\_appdata_\immersion_replay" | Out-Null
                @($game, "$Play\_appdata_\$Replay", "$Play\_appdata_\v4.ltx", "$Play\_appdata_\savedgames\$save") |
                    ForEach-Object { Get-FileHash -LiteralPath $_ } | Select-Object Path, Hash | ConvertTo-Json |
                    Set-Content "$outDir\hashes.json"
                $argLine | Set-Content "$outDir\args.txt"
                $p = Start-Process -FilePath $game -ArgumentList $argLine -WorkingDirectory $Play -PassThru
                Register-R5Game $p
                $null = $p.Handle
                $timedOut = Wait-R5OnMonitor $p 900 $bounds "$outDir\window.txt"
                if ($timedOut) { taskkill /PID $p.Id /T /F | Out-Null; $p.WaitForExit(30000) | Out-Null }
                $log = Get-ChildItem "$Play\_appdata_\logs" -Filter *.log -ErrorAction SilentlyContinue |
                    Sort-Object LastWriteTime | Select-Object -Last 1
                if ($log) { Copy-Item $log.FullName "$outDir\game.log" }
                if ($timedOut -or $p.ExitCode -or -not (Test-Path "$outDir\dump\manifest.jsonl")) { throw "$name failed; see $outDir" }
            }
            finally { Close-R5Game }
        }
    }
    Assert-Log "$outDir\game.log" $name $(if ($NoGrass) { 'R4 no_grass on: rsDetails cleared' })
    if (-not $NoGrass -and (Select-String -LiteralPath "$outDir\game.log" -Quiet -SimpleMatch 'R4 no_grass on')) { throw "$name ran with grass off" }
    if ($name -like 'vk*') { Assert-Sections "$outDir\game.log" $name @($Frames -split ',') }
    # The values the run had, from the ltx the engine rewrote on exit.
    $recorded = 'r2_light_details', 'r2_sun_details', 'r__tf_aniso_smap', 'r__tf_mipbias_smap'
    Get-Content -LiteralPath "$Play\_appdata_\v4.ltx" | Where-Object { ($_ -split ' ')[0] -in $recorded } |
        Set-Content "$outDir\settings.txt"
    $reference = "$OutRoot\$Prefix-r4-a\game.log"
    if (-not (Test-Path -LiteralPath $reference)) { throw "no r4-a run to check the wind against" }
    $want = Get-Wind $reference
    $got = Get-Wind "$outDir\game.log"
    foreach ($f in $Frames -split ',') {
        if (-not $want[$f] -or $got[$f] -cne $want[$f]) {
            throw "wind differs at play ${f}: r4-a '$($want[$f])', $name '$($got[$f])'"
        }
    }
    "$name done, wind matches r4-a"
}
