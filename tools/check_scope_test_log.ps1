<#
.SYNOPSIS
  Scans the newest game log after a human test run for the problems listed in docs/BUILDING_AND_TESTING.md section 4.

.DESCRIPTION
  Prints, per check, how many log lines matched and the first few. Exit code = number of failed checks, so it can
  be used in a script. A passing result only means these specific lines are absent; it does not replace looking at
  the image (see docs/SCOPE_TEST_PLAN.md).

.EXAMPLE
  pwsh tools\check_scope_test_log.ps1 -Install <game folder>
#>
[CmdletBinding()]
param(
    # Log's game install. Pass -Install or set $env:OGSR_TEST_INSTALL.
    [string]$Install = $(if ($env:OGSR_TEST_INSTALL) { $env:OGSR_TEST_INSTALL } else { '' }),
    # A specific log file. Default: the newest xray_*.log in <Install>\_appdata_\logs.
    [string]$LogFile,
    # How many matching lines to print per failed check.
    [int]$Show = 3,
    # Use on RTX 40/50: "Frame Generation not available" is then a failure. Without it (RTX 20/30, forced bridge) it is expected.
    [switch]$ExpectFrameGen
)

$ErrorActionPreference = 'Stop'
if (-not $Install) { throw 'No test install specified. Pass -Install <game folder> or set $env:OGSR_TEST_INSTALL.' }
if (-not $LogFile) {
    $dir = Join-Path $Install '_appdata_\logs'
    $f = Get-ChildItem -LiteralPath $dir -Filter 'xray_*.log' -File | Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if (-not $f) { throw "No xray_*.log in $dir" }
    $LogFile = $f.FullName
}
$item = Get-Item -LiteralPath $LogFile
Write-Host "Log: $($item.FullName)  ($([math]::Round($item.Length / 1KB)) KB, $($item.LastWriteTime))"
$lines = [System.IO.File]::ReadAllLines($item.FullName, [System.Text.Encoding]::GetEncoding(28591))

# Patterns come from docs/BUILDING_AND_TESTING.md section 4 and the "Can't find section" message of g_spawn_to_inventory.
$mustBeAbsent = [ordered]@{
    'FATAL'                              = 'FATAL'
    'DLSS-G / bridge init failure (!!)'  = '!!\s*\[DLSS-G'
    'Fence operation failed'             = 'Fence operation failed'
    'ReShade ordering wait timeout'      = 'ReShade ordering wait timed out'
    'Pacer drain stuck'                  = 'DrainPendingPresents'
    'FG slot still owned by the pacer'   = 'still owned by the pacer'
    'DLSS-G feature creation failed'     = 'DLSS-G feature creation failed'
    'PiP eyecup calibration failed'      = '! \[PiP eyecup\]'
    'Spawn section not found'            = "Can't find section"
}
$shouldBePresent = [ordered]@{
    'DLSS-G bridge initialized'          = '\[DLSS-G Bridge\] v2 initialized'
    'D3D12 swap chain active'            = 'D3D12 SwapChain active'
    'Scope script ran (GA ogsr_3dss)'    = "called scope_control for"
    'PiP eyecup calibrated (SUSAT/PSO)'  = '\[PiP eyecup\] .*R='
    'Test kit applied'                   = 'pip_test'
}

$notAvailable = 'Frame Generation not available'
$failed = 0
Write-Host "`nMust be absent:"
foreach ($name in $mustBeAbsent.Keys) {
    $hits = @($lines | Where-Object { $_ -match $mustBeAbsent[$name] })
    # Expected on GPUs without native frame generation (the log says so with !![DLSS-G]).
    if (-not $ExpectFrameGen) { $hits = @($hits | Where-Object { $_ -notmatch $notAvailable }) }
    if ($hits.Count -eq 0) { Write-Host ("  ok    {0}" -f $name) -ForegroundColor Green; continue }
    $failed++
    Write-Host ("  FAIL  {0}: {1} line(s)" -f $name, $hits.Count) -ForegroundColor Red
    $hits | Select-Object -First $Show | ForEach-Object { Write-Host "          $_" }
}
Write-Host "`nEvidence the feature was exercised (absence is not a failure, it means that path was not reached):"
foreach ($name in $shouldBePresent.Keys) {
    $n = @($lines | Where-Object { $_ -match $shouldBePresent[$name] }).Count
    $mark = if ($n -gt 0) { 'seen ' } else { 'none ' }
    Write-Host ("  {0} {1} ({2})" -f $mark, $name, $n)
}
$fg = @($lines | Where-Object { $_ -match $notAvailable }).Count -eq 0
Write-Host ("  {0} frame generation available on this GPU" -f $(if ($fg) { 'yes  ' } else { 'no   ' }))
Write-Host ""
if ($failed) { Write-Host "$failed check(s) failed." -ForegroundColor Red } else { Write-Host 'No known problem lines.' -ForegroundColor Green }
exit $failed
