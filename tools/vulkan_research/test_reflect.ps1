# GPT-6.3 Astra (Codex). CPU only. No D3D device is created.
#Requires -Version 7.0
param(
    [string]$Archive = 'D:/Build/OGSR-vulkan-research/handoff-cd3c4f40f/draw.bin',
    [string]$Build = 'D:/Build/OGSR-vulkan-research/standalone'
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$exe = (Resolve-Path "$Build/Release/vulkan_reflect.exe").Path
$report = & $exe $Archive 2>&1
if ($LASTEXITCODE -or 'Reflection validation passed' -cnotin $report) { throw ($report -join "`n") }
$report
$cases = [ordered]@{
    'missing-texture' = 'PS texture: missing slot 0'
    'missing-sampler' = 'PS sampler: missing slot 0'
    'missing-constant' = 'VS constant: missing slot 0'
    'short-constant' = 'VS: constant buffer size mismatch'
    'dimension' = 'PS: texture dimension mismatch at slot 0'
    'stage' = 'VS: wrong shader stage'
    'linkage' = 'missing VS output for PS input: TEXCOORD'
}
foreach ($case in $cases.Keys) {
    $out = & $exe $Archive "--fault-$case" 2>&1
    if ($LASTEXITCODE -ne 1 -or "Reflection validation failed: $($cases[$case])" -cnotin [string[]]$out) {
        throw "Unexpected failure for $case`n$($out -join "`n")"
    }
    Write-Output "Detected $case"
}
