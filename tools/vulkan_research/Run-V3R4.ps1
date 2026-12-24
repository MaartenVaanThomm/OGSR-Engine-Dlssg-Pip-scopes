#Requires -Version 7.0
<#
V3 comparison runs on one vanilla install: the Vulkan capture and the R4 controls with the same exe,
save, replay, frames and resolution, AA off, grass off (except the report-only grass-on run).
The lead launches; every launch takes the shared test lock.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
#>
param(
    [Parameter(Mandatory)][string]$Exe,       # built from this branch: it records the matrices
    [Parameter(Mandatory)][string]$Module,    # Vulkan module that draws and captures
    [string]$Play = 'D:\VKN7\V3\play',
    [string]$OutRoot = 'D:\VKN7\o',
    [string]$Prefix = 'c',
    [string]$Frames = '80,250,800',
    [string]$Monitor = 'DELA1EB',
    [string[]]$Only = @('vk', 'still-a', 'still-b', 'wind', 'sunless', 'grass'),
    [switch]$DryRun
)
$ErrorActionPreference = 'Stop'
$archive = 'V:\BzExcluded\R5-Archive\Vulkan\N7-V0-20261223'
$ltxDir = 'D:\VKN7\V3\reg\ltx'
New-Item -ItemType Directory -Force $ltxDir | Out-Null

# The engine rewrites the ltx on exit, so every launch copies a fresh one.
function New-Ltx($name, [string[]]$settings) {
    $keys = $settings | ForEach-Object { ($_ -split ' ')[0] }
    $lines = Get-Content -LiteralPath "$archive\frozen\p.ltx" | Where-Object { ($_ -split ' ')[0] -notin $keys }
    Set-Content -LiteralPath "$ltxDir\$name" -Value (@($lines) + $settings)
}
New-Ltx 'n.ltx' 'r_aa_mode st_opt_off', 'rs_detail off'
New-Ltx 's.ltx' 'r_aa_mode st_opt_off', 'rs_detail off', 'r2_sun_lumscale 0'
New-Ltx 'g.ltx' 'r_aa_mode st_opt_off', 'rs_detail on'

if ('vk' -in $Only) {
    Copy-Item "$archive\frozen\vis_prefetch.ltx" "$Play\_appdata_\vis_prefetch.ltx" -Force
    & "$PSScriptRoot\Start-VulkanCollect.ps1" -Play $Play -Exe $Exe -Module $Module -Name "$Prefix-vk" -OutRoot $OutRoot `
        -Ltx n.ltx -LtxSource "$ltxDir\n.ltx" -Frame $Frames -Monitor $Monitor -DryRun:$DryRun
}

$runs = @(
    @{ Name = 'still-a'; Ltx = 'n.ltx'; Wind = '-r4_still_wind ' }
    @{ Name = 'still-b'; Ltx = 'n.ltx'; Wind = '-r4_still_wind ' }
    @{ Name = 'wind';    Ltx = 'n.ltx'; Wind = '' }
    @{ Name = 'sunless'; Ltx = 's.ltx'; Wind = '-r4_still_wind ' }
    @{ Name = 'grass';   Ltx = 'g.ltx'; Wind = '-r4_still_wind ' }
) | Where-Object { $_.Name -in $Only }
. "$archive\movewin.ps1"
foreach ($r in $runs) {
    $outDir = "$OutRoot\$Prefix-$($r.Name)"
    $game = "$Play\bin_x64\xrEngine.exe"
    $argLine = "-ltx $($r.Ltx) -bg_window -nodlssg -immersion_sim -immersion_reference -immersion_replay b.imr " +
        "-r4_reference_pose $($r.Wind)-r4_attach_dump_frames $Frames -r4_attach_dump_dir $outDir\dump " +
        "-start server(all/single/alife/load) client(localhost)"
    if ($argLine.Length + $game.Length + 3 -ge 511) { throw 'argument line too long' }
    if ($DryRun) { "$($r.Name): $argLine"; continue }
    if (Test-Path -LiteralPath $outDir) { throw "$outDir already exists" }
    $bounds = Get-R5Monitor $Monitor
    if (-not $bounds) { throw "monitor $Monitor not found" }
    & "$HOME/agent-mutex/Invoke-AgentMutex.ps1" -Owner "Vulkan N7 V3 R4 / $($r.Name)" -WaitSeconds 600 -Run {
        if (Get-Process xrEngine, cdb -ErrorAction SilentlyContinue) { throw 'xrEngine or cdb already running' }
        New-Item -ItemType Directory $outDir | Out-Null
        Copy-Item -LiteralPath $Exe -Destination $game -Force
        Copy-Item "$ltxDir\$($r.Ltx)" "$Play\_appdata_\$($r.Ltx)" -Force
        Copy-Item "$archive\frozen\vis_prefetch.ltx" "$Play\_appdata_\vis_prefetch.ltx" -Force
        Remove-Item "$Play\_appdata_\logs", "$Play\_appdata_\immersion_replay" -Recurse -Force -ErrorAction SilentlyContinue
        New-Item -ItemType Directory -Force "$Play\_appdata_\logs", "$Play\_appdata_\immersion_replay" | Out-Null
        @($game, "$Play\_appdata_\b.imr", "$Play\_appdata_\$($r.Ltx)", "$Play\_appdata_\savedgames\all.sav") |
            ForEach-Object { Get-FileHash -LiteralPath $_ } | Select-Object Path, Hash | ConvertTo-Json |
            Set-Content "$outDir\hashes.json"
        $argLine | Set-Content "$outDir\args.txt"
        $p = Start-Process -FilePath $game -ArgumentList $argLine -WorkingDirectory $Play -PassThru
        $null = $p.Handle
        $timedOut = Wait-R5OnMonitor $p 900 $bounds "$outDir\window.txt"
        if ($timedOut) { taskkill /PID $p.Id /T /F | Out-Null; $p.WaitForExit(30000) | Out-Null }
        $log = Get-ChildItem "$Play\_appdata_\logs" -Filter *.log -ErrorAction SilentlyContinue |
            Sort-Object LastWriteTime | Select-Object -Last 1
        if ($log) { Copy-Item $log.FullName "$outDir\game.log" }
        if ($timedOut -or $p.ExitCode -or -not (Test-Path "$outDir\dump\manifest.jsonl")) { throw "$($r.Name) failed; see $outDir" }
        "$($r.Name) done"
    }
}
