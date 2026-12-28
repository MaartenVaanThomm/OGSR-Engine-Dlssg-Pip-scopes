#Requires -Version 7.0
# CPU-only checks of V6R4Fixed.ps1 on a made-up play folder under -Scratch. No game, no real install.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker E
param([Parameter(Mandatory)][string]$Scratch)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\V6R4Fixed.ps1"
$dir = Join-Path (Resolve-Path -LiteralPath $Scratch).Path ([guid]::NewGuid().ToString())
$play = "$dir\play"; $test = "$dir\test"; $out = "$dir\out"
$p = Get-V6R4Paths $play
$latin = [Text.Encoding]::Latin1

function New-Install {
    Remove-Item -LiteralPath $dir -Recurse -Force -ErrorAction SilentlyContinue
    New-Item -ItemType Directory -Force (Split-Path $p.Shader), "$play\gamedata\scripts", $out | Out-Null
    [IO.File]::WriteAllText($p.Shader, "a`r`n`t$V6R4Line`r`nb`r`n", $latin)
    foreach ($name in $V6R4Shadows) {
        New-Item -ItemType Directory -Force "$($p.Cache)\$name.ps" | Out-Null
        Set-Content -LiteralPath "$($p.Cache)\$name.ps\main" "shipped $name"
    }
    Set-Content -LiteralPath "$out\hashes.json" '[{"Path":"x.exe","Hash":"AA"}]'
}
function Get-Pins {
    $fixed = "$dir\expected.ps"
    [IO.File]::WriteAllText($fixed, [IO.File]::ReadAllText($p.Shader, $latin).Replace($V6R4Line, $V6R4Corrected), $latin)
    $blobs = @{}
    foreach ($name in $V6R4Shadows) { $blobs[$name] = Get-V6R4Sha "$($p.Cache)\$name.ps\main" }
    @{ accum_base_sha256 = Get-V6R4Sha $p.Shader; accum_base_fixed_sha256 = Get-V6R4Sha $fixed; shadow_blob_sha256 = $blobs }
}
function Assert-Throws([string]$Word, [scriptblock]$Block) {
    try { & $Block } catch { if ("$_" -notlike "*$Word*") { throw "wrong refusal, want '$Word': $_" }; "refused: $Word"; return }
    throw "not refused: $Word"
}

try {
    New-Install; $pins = Get-Pins
    $before = @(Get-V6R4Snapshot $play)
    Enter-V6R4Fixed $play $pins $test
    if ((Get-V6R4Sha $p.Shader) -ne $pins.accum_base_fixed_sha256) { throw 'the corrected shader is not in place' }
    if (Test-Path -LiteralPath $p.Cache) { throw 'the cache was not set aside' }
    Assert-Throws 'was not restored' { Assert-V6R4Clean $play $pins }
    foreach ($name in $V6R4Shadows) {   # the run compiles its own cache
        New-Item -ItemType Directory -Force "$($p.Cache)\$name.ps" | Out-Null
        Set-Content -LiteralPath "$($p.Cache)\$name.ps\main" "fixed $name"
    }
    Add-V6R4Blobs $out $play
    $entries = @(Get-Content -LiteralPath "$out\hashes.json" -Raw | ConvertFrom-Json)
    $kinds = @($entries | ForEach-Object { ($_.Path -split '\.')[-1] })
    if ($entries.Count -ne 4 -or @($kinds | Sort-Object -Unique).Count -ne 4) { throw "blob entries: $kinds" }
    Exit-V6R4Fixed $play "$out\shaders_cache_fixed"
    if (Compare-Object $before @(Get-V6R4Snapshot $play)) { throw 'the install was not restored' }
    Assert-V6R4Clean $play $pins
    Exit-V6R4Fixed $play   # without a marker: nothing
    'round trip restored'

    New-Install; $pins = Get-Pins
    Add-Content -LiteralPath $p.Shader 'x'
    Assert-Throws 'not the pinned shipped shader' { Assert-V6R4Clean $play $pins }
    New-Install; $pins = Get-Pins
    Set-Content -LiteralPath "$($p.Cache)\accum_spot_normal.ps\main" 'other'
    Assert-Throws 'not the pinned shipped blob' { Assert-V6R4Clean $play $pins }
    New-Install; $pins = Get-Pins
    $pins.accum_base_fixed_sha256 = '0' * 64
    Assert-Throws 'not the pinned corrected shader' { Enter-V6R4Fixed $play $pins $test }
    Assert-V6R4Clean $play $pins   # refused before anything was touched
    New-Install
    [IO.File]::WriteAllText($p.Shader, "$V6R4Line $V6R4Line", $latin)
    $pins = Get-Pins
    Assert-Throws 'times, want 1' { Enter-V6R4Fixed $play $pins $test }
    New-Install; $pins = Get-Pins
    Enter-V6R4Fixed $play $pins $test
    Set-Content -LiteralPath "$play\gamedata\scripts\new.script" 'left by the run'
    Assert-Throws 'differs after' { Exit-V6R4Fixed $play }
    Assert-Throws 'was not restored' { Assert-V6R4Clean $play $pins }
    New-Install; $pins = Get-Pins
    New-Item -ItemType Directory -Force "$($p.Cache)\accum_omni_normal.ps" | Out-Null
    Set-Content -LiteralPath "$($p.Cache)\accum_omni_normal.ps\second" 'x'
    Assert-Throws 'holds 2 blobs' { Add-V6R4Blobs $out $play }
    'all passed'
}
finally { Remove-Item -LiteralPath $dir -Recurse -Force -ErrorAction SilentlyContinue }
