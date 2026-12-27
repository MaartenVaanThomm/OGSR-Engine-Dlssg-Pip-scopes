#Requires -Version 7.0
<#
.SYNOPSIS
    V5 capture runs of one or more viewpoints: the R4 references and the real-exe Vulkan runs.

.DESCRIPTION
    Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D. The Vulkan
    argument line is Start-VulkanCollect.ps1's.

    Frames, faults and the control run come from v5_r4_limits.json. -Stage r4 makes the reference
    runs (score them with --r4-only before any Vulkan run), -Stage vk the vk, vk-b, control and
    fault runs.

    Everything that touches a play folder happens inside the shared test lock. The pond view runs in
    its own play folder, where the bind_stalker override exists only while its run holds the lock;
    a run refuses to start if the override is already in its play folder. hashes.json is taken just
    before the launch, exit.txt holds the process exit code (or "timeout"). All OGSR_VK_* and
    OGSR_N7_* variables are cleared, then only the run's own are set.

    A run whose folder has exit.txt 0, this exe (and module) and no failed.txt is skipped; any other
    folder of that name is renamed to <name>.old-<time>. While another engine runs or the lock is
    busy, the run is retried every 60 s for up to 8 h. Any other failure stops.
#>
param(
    [Parameter(Mandatory)][string]$Exe,       # one exe for R4 and Vulkan runs
    [Parameter(Mandatory)][ValidateSet('r4', 'vk')][string]$Stage,
    [string]$Module,                          # release renderer_r5_vk.dll: vk, vk-b, no_grass
    [string]$TestModule,                      # test DLL: control and the other faults
    [ValidateSet('stock', 'torch', 'pond', 'fire', 'shots', 'sun')][string[]]$Viewpoints = @('torch', 'pond', 'stock', 'fire', 'shots', 'sun'),
    [string[]]$Only,                          # run names, for example vk or fault-no_water
    [string]$Play = 'D:\V4R',
    [string]$PondPlay = 'D:\V5Q',
    [string]$OutRoot = 'D:\VKN7\v5',
    [string]$Monitor = 'DELA252',
    [ValidateRange(1800, 7200)][int]$TimeoutSec = 1800,
    [switch]$DryRun
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\R5Game.ps1"
$archive = 'V:\BzExcluded\R5-Archive\Vulkan\N7-V0-20261223'
$repo = "$PSScriptRoot\..\renderer_research"
$pinnedSave = '7BD26E8808CD0A81D2CE005F40715968FC89279173359CA079CEED5B1E471799'
if ($Stage -eq 'vk' -and (-not $Module -or -not $TestModule)) { throw '-Stage vk needs -Module and -TestModule' }
if ($Play.TrimEnd('\') -ieq $PondPlay.TrimEnd('\')) { throw 'the pond view needs its own play folder' }
$limits = Get-Content -LiteralPath "$PSScriptRoot\v5_r4_limits.json" -Raw | ConvertFrom-Json -AsHashtable

$replays = @{
    stock = "$repo\route\fixtures\cordon.imr"; torch = "$PSScriptRoot\v5\torch-r9.imr"
    pond  = "$PSScriptRoot\v5\pond-v5.imr"; fire = "$PSScriptRoot\v5\fire-r9.imr"
    shots = "$PSScriptRoot\v5\shots-r9.imr"; sun = "$PSScriptRoot\v5\sun.imr"
}
# Viewpoints that move the actor with a generated bind_stalker override, in their own play folder.
$placed = 'pond', 'sun'

$base = @(Get-Content -LiteralPath "$archive\frozen\p.ltx" |
        Where-Object { ($_ -split ' ')[0] -notin 'r_aa_mode', 'rs_detail' }) + 'r_aa_mode st_opt_off'
function Get-Value($key) { @($base | Where-Object { ($_ -split ' ')[0] -eq $key } | ForEach-Object { ($_ -split ' ', 2)[1].Trim() }) }
# As V4: passes neither side draws stay off, and the engine refuses Vulkan without R4's height fog.
foreach ($key in 'ssfx_shadows_enable', 'ssfx_sss_enable') {
    $values = Get-Value $key
    if (-not $values -or ($values | Where-Object { $_ -ne 'off' })) { throw "$key must be off in the run ltx" }
}
if ((Get-Value 'ssfx_height_fog') -ne 'on') { throw 'ssfx_height_fog must be on in the run ltx' }
if (Get-Value 'g_actor_shadow' | Where-Object { $_ -in 'on', '1' }) { throw 'g_actor_shadow must be off in the run ltx' }
function Set-Key($lines, $key, $value) { @($lines | Where-Object { ($_ -split ' ')[0] -ne $key }) + "$key $value" }

function Get-Hash($path) { if (Test-Path -LiteralPath $path) { (Get-FileHash -LiteralPath $path).Hash } }
$exeHash = Get-Hash $Exe
$moduleHash = if ($Module) { Get-Hash $Module }
$testHash = if ($TestModule) { Get-Hash $TestModule }
if (-not $DryRun) {
    if (-not $exeHash) { throw "$Exe not found" }
    if ($Stage -eq 'vk' -and (-not $moduleHash -or -not $testHash)) { throw '-Module or -TestModule not found' }
    if ($Stage -eq 'vk' -and $moduleHash -eq $testHash) { throw '-TestModule is the release DLL' }
    . "$archive\movewin.ps1"
    $bounds = Get-R5Monitor $Monitor
    if (-not $bounds) { throw "monitor $Monitor not found" }
    New-Item -ItemType Directory -Force $OutRoot | Out-Null
}

function Test-Complete($dir, $dll) {
    if (-not (Test-Path -LiteralPath "$dir\exit.txt") -or (Test-Path -LiteralPath "$dir\failed.txt")) { return $false }
    if ("$(Get-Content -LiteralPath "$dir\exit.txt")" -ne '0' -or -not (Test-Path -LiteralPath "$dir\hashes.json")) { return $false }
    $ran = @(Get-Content -LiteralPath "$dir\hashes.json" -Raw | ConvertFrom-Json)
    if (-not $exeHash -or ($ran | Where-Object Path -Like '*\xrEngine.exe').Hash -ne $exeHash) { return $false }
    if ($dll -and ($ran | Where-Object Path -Like '*\renderer_r5_vk.dll').Hash -ne $dll) { return $false }
    # The inputs too: this view's replay, the ltx this run would write, the pinned save (Claude Sonnet 5.6).
    foreach ($pair in @(@('*\p.imr', (Get-Hash $replays[$view])), @('*\v4.ltx', (Get-LtxHash $ltx)), @('*\test.sav', $pinnedSave))) {
        if (-not $pair[1] -or ($ran | Where-Object Path -Like $pair[0]).Hash -ne $pair[1]) { return $false }
    }
    return Test-Run $dir
}

# The hash of v4.ltx as the run writes it (same cmdlet, so the same bytes).
function Get-LtxHash($lines) {
    $file = New-TemporaryFile
    try { Set-Content -LiteralPath $file $lines; return Get-Hash $file }
    finally { Remove-Item -LiteralPath $file }
}

# The run did what it was launched to do (check_run.py): a stopped collection still exits 0.
function Test-Run($dir) {
    $switches = @($set.Keys | ForEach-Object { "--expect-switch=$_=$($set[$_])" })
    python -B "$PSScriptRoot\check_run.py" --replay $replays[$view] --captured $frames @switches $dir | Out-Host
    return $LASTEXITCODE -eq 0
}

foreach ($view in $Viewpoints) {
    $spec = $limits.viewpoints.$view
    $frames = $spec.frames -join ','
    $names = if ($Stage -eq 'r4') {
        @('r4-a', 'r4-b', 'r4-sunless', 'r4-nograss')
    }
    else {
        @('vk', 'vk-b') + $(if ($spec.control) { 'control' }) + @($spec.faults.Keys | Sort-Object | ForEach-Object { "fault-$_" })
    }
    if ($Only) { $names = @($names | Where-Object { $_ -in $Only }) }
    $playDir = if ($view -in $placed) { $PondPlay } else { $Play }

    foreach ($name in $names) {
        $vk = $Stage -eq 'vk'
        $outDir = "$OutRoot\$view-$name"
        $game = "$playDir\bin_x64\xrEngine.exe"
        $override = "$playDir\gamedata\scripts\bind_stalker.script"
        $dll = if ($vk) { if ($name -in 'vk', 'vk-b', 'fault-no_grass') { $Module } else { $TestModule } }
        $dllHash = if ($dll -eq $Module) { $moduleHash } else { $testHash }
        if (-not $vk) { $dllHash = $null }
        $ltx = switch ($name) {
            'r4-sunless' { Set-Key $base 'r2_sun_lumscale' '0' }
            default { $base }
        }
        $set = [ordered]@{}
        if ($vk) {
            $set.OGSR_VK_WORLD_CAPTURE = "$outDir\m"
            $set.OGSR_VK_OUTPUT = "$outDir\ui"
            if ($name -eq 'fault-no_grass') { $set.OGSR_VK_NO_GRASS = '1' }
            elseif ($name -like 'fault-*') { $set.OGSR_VK_V5_FAULT = $name.Substring(6) }
            $chain = '-level_live -level_live_no_import -level_grade_present -level_materials -level_surface ' +
                '-level_foliage -level_atmosphere -level_rigid -level_skin -level_light_inputs -level_hands ' +
                '-level_deferred -level_sun -level_fx -level_ui'
            $argLine = "-ltx v4.ltx -bg_window -renderer_r5_vk -vk_validation -vk_live -vk_world -vk_collect $chain " +
                "-immersion_sim -immersion_reference -immersion_replay p.imr " +
                "-start server(test/single/alife/load) client(localhost) -level_live_dir l -level_live_frames $frames"
        }
        else {
            $noGrass = if ($name -eq 'r4-nograss') { '-r4_no_grass ' }
            $argLine = "-ltx v4.ltx -bg_window -nodlssg -immersion_sim -immersion_reference -immersion_replay p.imr " +
                "-r4_reference_pose $noGrass-r4_attach_dump_frames $frames -r4_attach_dump_max_mb 4096 " +
                "-r4_attach_dump_dir $outDir\dump -start server(test/single/alife/load) client(localhost)"
        }
        if ($argLine.Length + $game.Length + 3 -ge 511) { throw "argument line too long: $($argLine.Length + $game.Length + 3)" }

        $state = if (Test-Complete $outDir $dllHash) { 'complete, skipped' }
            elseif (Test-Path -LiteralPath $outDir) { 'incomplete or other binaries, moved aside and rerun' }
            else { 'to run' }
        if ($DryRun) {
            "$view-$name ($state) play=$playDir dll=$dll env=$(($set.Keys | ForEach-Object { "$_=$($set[$_])" }) -join ';')"
            "  $argLine"
            continue
        }
        "$view-${name}: $state"
        $deadline = (Get-Date).AddHours(8)
        while ($state -ne 'complete, skipped') {
            try {
                & "$HOME/agent-mutex/Invoke-AgentMutex.ps1" -Owner "Vulkan N7 V5 / $view-$name" -WaitSeconds 7000 -Run {
                    Assert-R5NoGame
                    try {
                        if (Test-Path -LiteralPath $override) { throw "$override is present: refusing to run in $playDir" }
                        if (Test-Path -LiteralPath $outDir) {
                            Rename-Item -LiteralPath $outDir -NewName "$view-$name.old-$(Get-Date -Format yyyyMMdd-HHmmss-fff)"
                        }
                        $save = "$playDir\_appdata_\savedgames\test.sav"
                        if ($view -in $placed) {
                            New-Item -ItemType Directory -Force (Split-Path $save) | Out-Null
                            Copy-Item -LiteralPath "$Play\_appdata_\savedgames\test.sav" $save -Force
                        }
                        if ((Get-FileHash -LiteralPath $save).Hash -ne $pinnedSave) { throw "$save is not the pinned route save" }
                        New-Item -ItemType Directory $outDir | Out-Null
                        $done = $false
                        try {
                            if ($view -in $placed) {
                                $env:PYTHONDONTWRITEBYTECODE = '1'
                                if ($view -eq 'pond') {
                                    python "$PSScriptRoot\pond\make_pond_script.py" "$playDir\gamedata.sq_configs" "$outDir\bind_stalker.script"
                                }
                                else {
                                    python "$PSScriptRoot\place\make_place_script.py" "$playDir\gamedata.sq_configs" "$outDir\bind_stalker.script" --yaw 85.2 --time 08:00 --weather default_np_clear3
                                }
                                if ($LASTEXITCODE) { throw "making the $view script failed" }
                                New-Item -ItemType Directory -Force (Split-Path $override) | Out-Null
                                Copy-Item -LiteralPath "$outDir\bind_stalker.script" $override
                            }
                            Copy-Item -LiteralPath $Exe -Destination $game -Force
                            if ($dll) { Copy-Item -LiteralPath $dll -Destination "$playDir\bin_x64\renderer_r5_vk.dll" -Force }
                            Remove-Item "$playDir\_appdata_\logs", "$playDir\_appdata_\immersion_replay", "$playDir\l" -Recurse -Force -ErrorAction SilentlyContinue
                            New-Item -ItemType Directory -Force "$playDir\_appdata_\logs", "$playDir\_appdata_\immersion_replay" | Out-Null
                            Set-Content -LiteralPath "$playDir\_appdata_\v4.ltx" $ltx
                            Copy-Item "$archive\frozen\vis_prefetch.ltx" "$playDir\_appdata_\vis_prefetch.ltx" -Force
                            Copy-Item -LiteralPath $replays[$view] "$playDir\_appdata_\p.imr" -Force
                            $argLine | Set-Content "$outDir\args.txt"
                            if ($vk) { New-Item -ItemType Directory "$outDir\m", "$outDir\ui" | Out-Null }
                            Get-ChildItem Env: | Where-Object Name -Match '^OGSR_(VK|N7)_' | ForEach-Object { Remove-Item "Env:$($_.Name)" }
                            try {
                                foreach ($key in $set.Keys) { Set-Item "Env:$key" $set[$key] }
                                # The inputs as the game is about to read them.
                                $inputs = @($game, "$playDir\_appdata_\p.imr", "$playDir\_appdata_\v4.ltx", $save)
                                if ($dll) { $inputs += "$playDir\bin_x64\renderer_r5_vk.dll" }
                                if ($view -in $placed) { $inputs += $override }
                                $inputs | ForEach-Object { Get-FileHash -LiteralPath $_ } | Select-Object Path, Hash |
                                    ConvertTo-Json | Set-Content "$outDir\hashes.json"
                                $p = Start-Process -FilePath $game -ArgumentList $argLine -WorkingDirectory $playDir -PassThru `
                                    -RedirectStandardOutput "$outDir\stdout.txt" -RedirectStandardError "$outDir\stderr.txt"
                                Register-R5Game $p
                            }
                            finally {
                                foreach ($key in $set.Keys) { Remove-Item "Env:$key" -ErrorAction SilentlyContinue }
                            }
                            $null = $p.Handle
                            $timedOut = Wait-R5OnMonitor $p $TimeoutSec $bounds "$outDir\window.txt"
                            if ($timedOut) { taskkill /PID $p.Id /T /F | Out-Null; $p.WaitForExit(30000) | Out-Null }
                            $exit = if ($timedOut) { 'timeout' } else { $p.ExitCode }
                            "$exit" | Set-Content "$outDir\exit.txt"
                            Copy-Item -LiteralPath "$playDir\_appdata_\v4.ltx" "$outDir\run.ltx"   # as the engine rewrote it
                            if (Test-Path -LiteralPath "$playDir\l") { Move-Item -LiteralPath "$playDir\l" -Destination "$outDir\l" }
                            $log = Get-ChildItem "$playDir\_appdata_\logs" -Filter *.log -ErrorAction SilentlyContinue |
                                Sort-Object LastWriteTime | Select-Object -Last 1
                            if ($log) { Copy-Item $log.FullName "$outDir\game.log" }
                            if ("$exit" -ne '0' -or -not $log) { throw "$view-$name exit=$exit; see $outDir" }
                            if (-not $vk -and -not (Test-Path "$outDir\dump\manifest.jsonl")) { throw "$view-$name dumped nothing" }
                            foreach ($key in 'r2_sun_lumscale', 'r_aa_mode') {
                                if (Select-String -LiteralPath "$outDir\game.log" -SimpleMatch "Unknown command: $key" -Quiet) {
                                    throw "$view-$name did not accept $key"
                                }
                            }
                            if (-not (Test-Run $outDir)) { throw "$view-$name is refused; see $outDir" }
                            $done = $true
                            "$view-$name done, exit 0"
                        }
                        finally {
                            if ($view -in $placed) { Remove-Item -LiteralPath $override -Force -ErrorAction SilentlyContinue }
                            if (-not $done) { Set-Content -LiteralPath "$outDir\failed.txt" "$view-$name did not finish" }
                        }
                    }
                    finally { Close-R5Game }
                }
                break
            }
            catch {
                if ("$_" -notmatch 'xrEngine or cdb already running|busy after \d+ s' -or (Get-Date) -gt $deadline) { throw }
                "$view-${name}: $_ Retrying in 60 s."
                Start-Sleep -Seconds 60
            }
        }
    }
}
