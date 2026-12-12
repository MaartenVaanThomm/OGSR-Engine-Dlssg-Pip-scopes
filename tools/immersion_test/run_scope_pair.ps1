<#
.SYNOPSIS
  One command: run a replay scenario on two builds (labels A, then B) and write the comparison.

.DESCRIPTION
  Each build needs its own game install with that build's gamedata (docs/PR_TESTING.md rule 4), so
  -InstallA and -InstallB are explicit and must be different, non-nested folders. -RepoRootA/-RepoRootB
  are the checkouts the installs are compared against (default: the checkout this script lives in).

  Everything is validated before the first launch (installs, exes, scenario, repo roots, output
  folders, install check of both installs: -StrictInstall fails here, otherwise warns). Then it runs
  run_replay.ps1 with -Label A, then -Label B (B is not started if A fails) into <OutDir>\A and
  <OutDir>\B, then `python -I analyze.py <OutDir>\A <OutDir>\B --out <OutDir>\comparison`.

  -WhatIf validates and prints the plan (each replay's own -WhatIf plan included); nothing is written,
  copied or launched.

.EXAMPLE
  pwsh tools\immersion_test\run_scope_pair.ps1 -InstallA E:\Gry\OGSR-GA-base -InstallB E:\Gry\OGSR-GA-opt `
    -ExeA E:\build\base\xrEngine.exe -ExeB E:\build\opt\xrEngine.exe -RepoRootA E:\src\base -RepoRootB E:\src\opt `
    -Scenario tools\immersion_test\scenarios\ads_flick.imr -OutDir E:\out\flick -StrictInstall
#>
[CmdletBinding(SupportsShouldProcess)]
param(
    [Parameter(Mandatory)][string]$InstallA,
    [Parameter(Mandatory)][string]$InstallB,
    [Parameter(Mandatory)][string]$ExeA,
    [Parameter(Mandatory)][string]$ExeB,
    [string]$RepoRootA = '',
    [string]$RepoRootB = '',
    [Parameter(Mandatory)][string]$Scenario,
    [string]$Save,
    [Parameter(Mandatory)][string]$OutDir,
    [switch]$StrictInstall,
    # Passed through to run_replay.ps1.
    [int]$Fps = 60,
    [int]$TimeoutSec = 120,
    [string]$ExtraArgs = '',
    # Overridable for tests.
    [string]$Python = 'python',
    [string]$ReplayScript = (Join-Path $PSScriptRoot 'run_replay.ps1')
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '..\common\OgsrTestLaunch.psm1') -Force

function Resolve-Dir([string]$Path, [string]$What) {
    if (-not (Test-Path -LiteralPath $Path -PathType Container)) { throw "$What not found: $Path" }
    return (Resolve-Path -LiteralPath $Path).Path.TrimEnd('\')
}
function Resolve-FileArg([string]$Path, [string]$What) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { throw "$What not found: $Path" }
    return (Resolve-Path -LiteralPath $Path).Path
}

# --- validate everything before the first launch ---------------------------------------------------------------------
$defaultRepo = Split-Path (Split-Path $PSScriptRoot)
$ia = Resolve-Dir $InstallA 'Install A'; $ib = Resolve-Dir $InstallB 'Install B'
$sep = [IO.Path]::DirectorySeparatorChar
if ($ia -ieq $ib -or ($ia + $sep).StartsWith($ib + $sep, [StringComparison]::OrdinalIgnoreCase) -or ($ib + $sep).StartsWith($ia + $sep, [StringComparison]::OrdinalIgnoreCase)) {
    throw "Install A and Install B must be separate, non-nested folders (each build needs its own gamedata): $ia / $ib"
}
foreach ($i in $ia, $ib) { foreach ($sub in 'bin_x64', 'gamedata') { if (-not (Test-Path -LiteralPath (Join-Path $i $sub))) { throw "Not a game install (missing $sub): $i" } } }
$ea = Resolve-FileArg $ExeA 'Exe A'; $eb = Resolve-FileArg $ExeB 'Exe B'
$scn = Resolve-FileArg $Scenario 'Scenario'
$replay = Resolve-FileArg $ReplayScript 'Replay script'
$ra = Resolve-OgsrRepoRoot -RepoRoot $RepoRootA -Default $defaultRepo
$rb = Resolve-OgsrRepoRoot -RepoRoot $RepoRootB -Default $defaultRepo
$analyze = Join-Path $PSScriptRoot 'analyze.py'
$comparison = Join-Path $OutDir 'comparison'
foreach ($p in (Join-Path $OutDir 'A'), (Join-Path $OutDir 'B'), $comparison) { if (Test-Path -LiteralPath $p) { throw "Output already exists: $p" } }
foreach ($side in @(@{n = 'A'; i = $ia; r = $ra}, @{n = 'B'; i = $ib; r = $rb})) {
    Write-Host "Install check $($side.n): $($side.i) vs $($side.r)"
    [void](Test-OgsrInstallFiles -Install $side.i -RepoRoot $side.r -StrictInstall:$StrictInstall)
}

$common = @{Scenario = $scn; OutDir = $OutDir; Fps = $Fps; TimeoutSec = $TimeoutSec; ExtraArgs = $ExtraArgs; StrictInstall = $StrictInstall}
if ($Save) { $common.Save = $Save }
$runs = @(
    @{Label = 'A'; Install = $ia; Exe = $ea; RepoRoot = $ra},
    @{Label = 'B'; Install = $ib; Exe = $eb; RepoRoot = $rb}
)
Write-Host "Plan: scenario $scn -> $OutDir\A, $OutDir\B, then $Python -I $analyze $OutDir\A $OutDir\B --out $comparison"

if (-not $PSCmdlet.ShouldProcess($OutDir, 'Run the scenario on both builds and compare')) {
    # show each replay's own plan (the child honours -WhatIf and writes nothing)
    foreach ($r in $runs) { & $replay @common -Install $r.Install -Exe $r.Exe -Label $r.Label -RepoRoot $r.RepoRoot -WhatIf }
    return
}

# --- run A, then B, then the comparison -------------------------------------------------------------------------------
foreach ($r in $runs) {
    Write-Host "`n== Replay $($r.Label): $($r.Install)" -ForegroundColor Cyan
    & $replay @common -Install $r.Install -Exe $r.Exe -Label $r.Label -RepoRoot $r.RepoRoot
}
Write-Host "`n== Compare" -ForegroundColor Cyan
& $Python -I $analyze (Join-Path $OutDir 'A') (Join-Path $OutDir 'B') --out $comparison
if ($LASTEXITCODE -ne 0) { throw "analyze.py exited with code $LASTEXITCODE" }
Write-Host "Comparison: $comparison"
