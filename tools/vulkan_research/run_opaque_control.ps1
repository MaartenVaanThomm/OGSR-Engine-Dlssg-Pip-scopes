# GPT-6.3 Astra (Codex). Historical opaque control only. PowerShell 7.
#Requires -Version 7.0
param(
    [string]$InputRoot = 'D:/Build/OGSR-vulkan-research/handoff-cd3c4f40f',
    [string]$Build = 'D:/Build/OGSR-vulkan-research/standalone',
    [string]$Evidence = "D:/Build/OGSR-vulkan-research/control-$(Get-Date -Format yyyyMMdd-HHmmss)"
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$exe = (Resolve-Path "$Build/frozen/Release/frozen11.exe").Path
$archive = (Resolve-Path "$InputRoot/draw.bin").Path
$log = (Resolve-Path "$InputRoot/game.log").Path
$ledger = python -B "$PSScriptRoot/../renderer_research/overlap/freeze.py" $log $archive
if ($LASTEXITCODE) { throw 'Issue validation failed' }
$expected = Get-Content "$PSScriptRoot/opaque_control.json" -Raw | ConvertFrom-Json
if (($ledger | ConvertFrom-Json | ConvertTo-Json -Compress) -cne ($expected.issue | ConvertTo-Json -Compress)) {
    throw 'Wrong historical draw or ledger'
}
$digests = & "$Build/Release/vulkan_opaque_digest.exe" $archive
if ($LASTEXITCODE -or ($digests -join "`n") -cne ((Get-Content "$PSScriptRoot/opaque.sha256") -join "`n")) {
    throw 'Frozen attachment or shader digest mismatch'
}
if ((Get-FileHash $log).Hash -ne '97A3E2D94384493232B537108B66C7AEEC6F7684DB17E18FDCD849A74CEC98F2') {
    throw 'Unexpected capture log'
}
New-Item -ItemType Directory -Path $Evidence | Out-Null
$digests | Set-Content "$Evidence/opaque.sha256"
$ledger | Set-Content "$Evidence/ledger.json"
Get-FileHash $exe,$archive,$log | Select-Object Path,Hash | ConvertTo-Json | Set-Content "$Evidence/inputs.json"
foreach ($case in 'draw','repeat','skip-draw','current-as-history') {
    $fault = $case -in 'skip-draw','current-as-history'
    $options = @(if ($fault) { "--$case" })
    $output = "$Evidence/$case.txt"
    & "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "OGSR Vulkan / frozen11 $case" -WaitSeconds 600 -Run {
        if (Get-Process xrEngine,frozen11,frozen12,nativevk_fixture,reference11_replay -ErrorAction SilentlyContinue) {
            throw 'Renderer already running'
        }
        & $exe $archive @options 2>&1 | Set-Content $output
        if ($LASTEXITCODE -ne [int]$fault) { throw "Unexpected exit $LASTEXITCODE for $case" }
    }
    $key = if ($fault) { $case } else { 'draw' }
    $lines = Get-Content $output
    if (($lines -join "`n") -cne ($expected.transcripts.$key -join "`n")) {
        throw "Unexpected replay transcript in $output"
    }
    Write-Host "Verified $output"
}
