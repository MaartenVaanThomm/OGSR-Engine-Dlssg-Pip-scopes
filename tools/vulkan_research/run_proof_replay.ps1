#requires -Version 7.0
# R4 proof pair. CPU verification precedes each series. Never nest the shared lock.
param(
    [Parameter(Mandatory)][string]$Cold,
    [Parameter(Mandatory)][string]$Warm,
    [Parameter(Mandatory)][string]$Evidence
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$exe = 'D:/Build/OGSR-vulkan-research/standalone/frozen/Release/frozen11.exe'
python -B "$PSScriptRoot/verify_proof.py" $Cold $Warm
if ($LASTEXITCODE) { throw 'Unverified capture pair' }
New-Item -ItemType Directory -Path $Evidence -ErrorAction Stop | Out-Null
$pin = Get-Content "$PSScriptRoot/opaque_proof.json" -Raw | ConvertFrom-Json
foreach ($mode in 'cold','warm') {
    $directory = if ($mode -eq 'cold') { $Cold } else { $Warm }
    $archive = (Resolve-Path "$directory/draw.bin").Path
    foreach ($case in 'draw','repeat','skip-draw','current-as-history') {
        $fault = $case -in 'skip-draw','current-as-history'
        $options = @(if ($fault) { "--$case" })
        $output = "$Evidence/$mode-$case.txt"
        if ((Get-FileHash $archive).Hash -ne $pin.$mode.issue.archive_sha256) { throw 'Archive changed' }
        & "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "OGSR Vulkan / proof $mode $case" -WaitSeconds 600 -Run {
            if (Get-Process xrEngine,frozen11,frozen12,nativevk_fixture,reference11_replay -ErrorAction SilentlyContinue) {
                throw 'Renderer already running'
            }
            & $exe $archive @options 2>&1 | Set-Content $output
            if ($LASTEXITCODE -ne [int]$fault) { throw "Unexpected exit $LASTEXITCODE for $case" }
        }
        $lines = Get-Content $output
        $mismatches = @($lines | Where-Object { $_ -match 'mismatched bytes [1-9]' })
        if (!$fault) {
            if (@($lines | Where-Object { $_ -match '^(target [0-3]|depth): changed pixels \d+, mismatched bytes 0$' }).Count -ne 5) { throw "Readback failure in $output" }
            if ($case -eq 'repeat' -and (Get-FileHash $output).Hash -ne (Get-FileHash "$Evidence/$mode-draw.txt").Hash) { throw 'Unstable repeat' }
        } elseif ($case -eq 'skip-draw') {
            if ($mismatches.Count -ne 4 -or 'replay failed: no output pixels changed' -cnotin $lines) { throw "Missing skip effect in $output" }
        } elseif ($mismatches.Count -ne 1 -or $mismatches[0] -notmatch '^target 2:' -or $lines[0] -notmatch '^current-as-history applied: VS slot 0, m_WVP offset 0, m_WVP_old offset 208$') {
            throw "Unexpected velocity effect in $output"
        }
        Write-Host "Verified $output"
    }
}
Get-FileHash $exe,"$Evidence/*.txt" | Select-Object Path,Hash | ConvertTo-Json | Set-Content "$Evidence/replays.json"
