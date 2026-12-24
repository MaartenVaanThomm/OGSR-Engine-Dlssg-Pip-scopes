#Requires -Version 7.0
# V3 R4 control runs 1-3 (regression.md section 7). The lead launches; run-n6.ps1 takes the lock.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
param([string]$Build = 'v3head', [string]$Prefix = 'v3r4', [string]$Frames = '80,250,251,800,1775',
    [switch]$DryRun)
$ErrorActionPreference = 'Stop'
$n = 'D:/Build/OGSR-vulkan-native/n6'
$dumps = 'D:/VKN7/V3/reg/dump'
$work = 'D:/VKN7/V3/reg/fixtures'
$source = 'D:/Build/OGSR-vulkan-native/GA/_appdata_/immersion_replay/cordon.imr'
New-Item -ItemType Directory -Force $dumps, $work | Out-Null

# Control fixtures: cordon.imr with one console command added after "settle".
function New-Fixture($name, $command) {
    $path = "$work/$name.imr"
    $lines = foreach ($line in Get-Content -LiteralPath $source) { $line; if ($line -like 'settle *') { "cmd $command" } }
    Set-Content -LiteralPath $path -Value $lines
    $path
}
$fixtures = @{
    nograss = New-Fixture 'cordon-nograss' 'rs_detail off'
    sunless = New-Fixture 'cordon-sunless' 'r2_sun_lumscale 0'
}
$runs = @(
    @{ Tag = 'still-a'; Extra = '-r4_still_wind' }
    @{ Tag = 'still-b'; Extra = '-r4_still_wind' }
    @{ Tag = 'wind-a';  Extra = '' }
    @{ Tag = 'nograss'; Extra = '-r4_still_wind'; Fixture = 'nograss' }
    @{ Tag = 'sunless'; Extra = '-r4_still_wind'; Fixture = 'sunless' }
)
foreach ($r in $runs) {
    $tag = "$Prefix-$($r.Tag)"
    $fixture = if ($r.Fixture) { $fixtures[$r.Fixture] } else { '' }
    $replay = if ($fixture) { Split-Path -Leaf $fixture } else { 'cordon.imr' }
    $flags = "-nodlssg -immersion_sim -immersion_reference -start server(test/single/alife/load) client(localhost) " +
        "-immersion_replay immersion_replay\$replay -r4_reference_pose $($r.Extra) " +
        "-r4_attach_dump_frames $Frames -r4_attach_dump_dir $dumps/$tag"
    if ($DryRun) { "$tag : $flags"; continue }
    & "$n/run-n6.ps1" -Tag $tag -Build $Build -Module none -Limit 900 -Flags $flags -Fixture $fixture
}
