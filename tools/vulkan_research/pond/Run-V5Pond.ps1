#Requires -Version 7.0
<#
One short R4 replay: can the player stand at the V5 pond viewpoint, and is water visible there?
Uses the V4 route install (never its files in the repo or its routes). The only install change is a
loose gamedata\scripts\bind_stalker.script, written and removed inside the shared test lock.
-Monitor: DELA252 (AW2725DF) normally; DELA1EB (DELL) while D:\N8M2\use-dell.txt exists.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D
#>
param(
    [Parameter(Mandatory)][string]$Exe,     # an R4 build that logs view_projection in the attachment dump
    [string]$Play = 'D:\V4R',
    [string]$OutDir = 'D:\VKN7\o\v5-pond-r4',
    [string]$Level = 'D:\Build\OGSR-vulkan-native\n4\N42-raw\level.geom',
    [string[]]$DrawLogs = @('D:\VKN7\o\stock-vk\game.log', 'D:\VKN7\o\torch-vk\game.log'),
    [string]$Monitor = $(if (Test-Path 'D:\N8M2\use-dell.txt') { 'DELA1EB' } else { 'DELA252' }),
    [switch]$DryRun
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\..\R5Game.ps1"
$archive = 'V:\BzExcluded\R5-Archive\Vulkan\N7-V0-20261223'
$game = "$Play\bin_x64\xrEngine.exe"
$save = "$Play\_appdata_\savedgames\test.sav"
$override = "$Play\gamedata\scripts\bind_stalker.script"
$argLine = "-ltx v4.ltx -bg_window -nodlssg -immersion_sim -immersion_reference -immersion_replay p.imr " +
    "-r4_reference_pose -r4_no_grass -r4_attach_dump_frames 200,700 -r4_attach_dump_dir $OutDir\dump " +
    "-start server(test/single/alife/load) client(localhost)"
if ($argLine.Length + $game.Length + 3 -ge 511) { throw 'argument line too long' }
if ($DryRun) { "monitor=$Monitor"; $argLine; return }
if (Test-Path -LiteralPath $OutDir) { throw "$OutDir already exists" }
if ((Get-FileHash -LiteralPath $save).Hash -ne '7BD26E8808CD0A81D2CE005F40715968FC89279173359CA079CEED5B1E471799') {
    throw 'test.sav is not the pinned route save'
}
. "$archive\movewin.ps1"
$bounds = Get-R5Monitor $Monitor
if (-not $bounds) { throw "monitor $Monitor not found" }
New-Item -ItemType Directory $OutDir | Out-Null
$env:PYTHONDONTWRITEBYTECODE = '1'
python "$PSScriptRoot\make_pond_script.py" "$Play\gamedata.sq_configs" "$OutDir\bind_stalker.script"
if ($LASTEXITCODE) { throw 'make_pond_script.py failed' }

& "$HOME/agent-mutex/Invoke-AgentMutex.ps1" -Owner 'Vulkan N7 V5 pond check' -WaitSeconds 600 -Run {
    Assert-R5NoGame
    try {
        if (Test-Path -LiteralPath $override) { throw "$override already exists" }
        try {
            New-Item -ItemType Directory -Force (Split-Path $override) | Out-Null
            Copy-Item -LiteralPath "$OutDir\bind_stalker.script" $override
            Copy-Item -LiteralPath $Exe $game -Force
            $ltx = @(Get-Content -LiteralPath "$archive\frozen\p.ltx" |
                    Where-Object { ($_ -split ' ')[0] -notin 'r_aa_mode', 'rs_detail' }) + 'r_aa_mode st_opt_off'
            Set-Content "$Play\_appdata_\v4.ltx" $ltx
            Copy-Item "$archive\frozen\vis_prefetch.ltx" "$Play\_appdata_\vis_prefetch.ltx" -Force
            Copy-Item "$PSScriptRoot\pond.imr" "$Play\_appdata_\p.imr" -Force
            Remove-Item "$Play\_appdata_\logs", "$Play\_appdata_\immersion_replay" -Recurse -Force -ErrorAction SilentlyContinue
            New-Item -ItemType Directory -Force "$Play\_appdata_\logs", "$Play\_appdata_\immersion_replay" | Out-Null
            $argLine | Set-Content "$OutDir\args.txt"
            @($game, $save, $override) | ForEach-Object { Get-FileHash -LiteralPath $_ } | Select-Object Path, Hash |
                ConvertTo-Json | Set-Content "$OutDir\hashes.json"
            $p = Start-Process -FilePath $game -ArgumentList $argLine -WorkingDirectory $Play -PassThru
            Register-R5Game $p
            $null = $p.Handle
            $timedOut = Wait-R5OnMonitor $p 900 $bounds "$OutDir\window.txt"
            if ($timedOut) { taskkill /PID $p.Id /T /F | Out-Null; $p.WaitForExit(30000) | Out-Null }
            $log = Get-ChildItem "$Play\_appdata_\logs" -Filter *.log -ErrorAction SilentlyContinue |
                Sort-Object LastWriteTime | Select-Object -Last 1
            if ($log) { Copy-Item $log.FullName "$OutDir\game.log" }
            "$(if ($timedOut) { 'timeout' } else { $p.ExitCode })" | Set-Content "$OutDir\exit.txt"
            if ($timedOut -or $p.ExitCode -or -not (Test-Path "$OutDir\dump\manifest.jsonl")) { throw "the run failed; see $OutDir" }
        }
        finally {
            Remove-Item -LiteralPath $override -Force -ErrorAction SilentlyContinue
        }
    }
    finally { Close-R5Game }
}
python -B "$PSScriptRoot\..\check_run.py" --replay "$PSScriptRoot\pond.imr" --captured 200,700 $OutDir
if ($LASTEXITCODE) { throw "the run is refused; see $OutDir" }
python "$PSScriptRoot\pond_check.py" $OutDir $Level @DrawLogs
if ($LASTEXITCODE) { throw 'pond check failed' }
