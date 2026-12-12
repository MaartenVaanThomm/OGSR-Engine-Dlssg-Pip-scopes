#requires -Version 7.0
param([Parameter(Mandatory)][string]$Cold, [Parameter(Mandatory)][string]$Warm,
      [Parameter(Mandatory)][string]$Evidence,
      [switch]$Dump,
      [ValidateSet(101,217,273)][int]$PreciseOffset,
      [string]$Exe='D:/Build/OGSR-vulkan-research/standalone/frozen/Release/frozen11.exe')
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if ($env:OGSR_COLOUR_DUMP_BASE) { throw 'Unexpected colour dump override' }
$gs=7276
if ($PreciseOffset) {
    $base="D:/Build/OGSR-vulkan-research/precise-$PreciseOffset"
    if ([IO.Path]::GetFullPath($Cold) -ne [IO.Path]::GetFullPath("$base-cold") -or
        [IO.Path]::GetFullPath($Warm) -ne [IO.Path]::GetFullPath("$base-warm")) { throw 'Wrong precision capture path' }
    $gs=7572
    python -B "$PSScriptRoot/verify_precise.py" $PreciseOffset
} else {
    python -B "$PSScriptRoot/verify_linked.py" $Cold $Warm
}
if ($LASTEXITCODE) { throw 'Linked proof failed' }
New-Item -ItemType Directory -Path $Evidence | Out-Null
Get-FileHash $Exe | ConvertTo-Json | Set-Content "$Evidence/binary.json"
foreach ($mode in 'cold','warm') {
    $directory = if ($mode -eq 'cold') { $Cold } else { $Warm }
    $archive = Join-Path $directory 'draw.bin'
    foreach ($case in 'strict','repeat','linked-colour','skip-draw','poison-source') {
        $options = @($archive,'--source',"$archive.source",'--slot','5')
        $fault = $case -in 'skip-draw','poison-source'
        if ($fault -or $case -eq 'linked-colour') { $options += '--linked-colour' }
        if ($fault) { $options += "--$case" }
        $output = "$Evidence/$mode-$case.txt"
        & "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "OGSR Vulkan / linked11 $mode $case" -WaitSeconds 600 -Run {
            if (Get-Process -Name xrEngine,frozen11,frozen12,nativevk_linked,nativevk_opaque,nativevk_fixture -ErrorAction SilentlyContinue) { throw 'Renderer still running' }
            try {
                if ($Dump -and $case -eq 'linked-colour') {
                    $env:OGSR_COLOUR_DUMP_BASE = [IO.Path]::GetFullPath("$Evidence/$mode")
                }
                & $Exe @options 2>&1 | Set-Content $output
            } finally {
                Remove-Item Env:OGSR_COLOUR_DUMP_BASE -ErrorAction SilentlyContinue
            }
            if ($LASTEXITCODE -notin 0,1) { throw "Unexpected exit $LASTEXITCODE" }
            Add-Content $output "exit=$LASTEXITCODE"
        }
        $lines = Get-Content $output
        $targets = @($lines -match '^target 0:')
        if ($targets.Count -ne 2 -or $targets[0] -notmatch 'changed pixels [1-9]\d*, original changed pixels [1-9]\d*, mismatched bytes 0$' -or
            $lines -match 'debug error|D3D11 error' -or "draw ordinal 4294967294, view 1, GS bytes $gs" -notin $lines) { throw "Invalid linked replay $output" }
        # PowerShell can interleave stderr anywhere in stdout.
        $errors = @($lines -match '^replay failed:')
        if ($fault) {
            $reason = if ($case -eq 'skip-draw') { 'no replay target pixels changed' } else { 'linked colour output mismatch' }
            if ($errors.Count -ne 1 -or $lines[-1] -ne 'exit=1' -or $errors[0] -ne "replay failed: $reason" -or $targets[1] -notmatch 'mismatched bytes [1-9]') { throw "Fault escaped $output" }
        } elseif ($case -eq 'linked-colour') {
            if ($lines[-1] -ne 'exit=0') { throw "Outside DX12 colour bounds $output" }
        } elseif ($lines[-1] -ne 'exit=0' -and ($lines[-1] -ne 'exit=1' -or $errors.Count -ne 1 -or $errors[0] -ne 'replay failed: output mismatch')) { throw "Unexpected strict result $output" }
        Write-Host "$mode $case $($targets[1]) $($lines[-1])"
    }
    $first = (Get-Content "$Evidence/$mode-strict.txt") -notmatch '^replay failed:'
    $second = (Get-Content "$Evidence/$mode-repeat.txt") -notmatch '^replay failed:'
    if (($first -join [Environment]::NewLine) -cne ($second -join [Environment]::NewLine)) { throw 'Strict transcript changed' }
}
