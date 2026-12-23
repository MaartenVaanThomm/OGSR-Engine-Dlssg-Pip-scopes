<#
.SYNOPSIS
  One command: run a replay scenario on two builds (default order A, then B) and write the comparison.

.DESCRIPTION
  Each build needs its own game install with that build's gamedata (docs/PR_TESTING.md rule 4), so
  -InstallA and -InstallB are explicit and must be different, non-nested folders. -RepoRootA/-RepoRootB
  are the checkouts the installs are compared against (default: the checkout this script lives in).

  Everything is validated before the first launch (installs, exes, scenario, repo roots, output
  folders, install check of both installs: -StrictInstall fails here, otherwise warns). Then it runs
  run_replay.ps1 with -Label A, then -Label B (B is not started if A fails) into <OutDir>\A and
  <OutDir>\B, then `python -I analyze.py <OutDir>\A <OutDir>\B --out <OutDir>\comparison`.

  -ReverseOrder starts B first. Failure of the first side stops the pair.
  -OptimizationPair stages A off and B on with strict install checks and identical binaries.
  -TimingOnly skips capture and runs timing.py on the benchmark and motion CSVs.

  Both builds load the same save: -Save <name> (default: the newest .sav of install A). It must exist
  as <Install>\_appdata_\savedgames\<name>.sav in both installs with identical SHA256, else the pair
  fails before any launch or dry run. That one name is passed to both replays. Motion-only scenarios
  (no pip_bench replay) are supported the same way.

  -WhatIf validates and prints the plan (each replay's own -WhatIf plan included); nothing is written,
  copied or launched.

.EXAMPLE
  pwsh tools\immersion_test\run_scope_pair.ps1 -InstallA E:\Gry\OGSR-GA-base -InstallB E:\Gry\OGSR-GA-opt `
    -ExeA E:\build\base\xrEngine.exe -ExeB E:\build\opt\xrEngine.exe -RepoRootA E:\src\base -RepoRootB E:\src\opt `
    -Scenario tools\immersion_test\scenarios\scope_flick.imr -OutDir E:\out\flick -StrictInstall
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
    [ValidatePattern('^[A-Za-z0-9_. -]*$')][string]$Save,
    [Parameter(Mandatory)][string]$OutDir,
    [switch]$StrictInstall,
    [switch]$ScopeInventory,
    [switch]$OptimizationPair,
    [switch]$TimingOnly,
    [switch]$ReverseOrder,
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
# one shared save for both builds: same name, byte-identical file
if ($Save) { $Save = $Save -replace '\.sav$', '' }
else {
    $newest = Get-ChildItem -LiteralPath (Join-Path $ia '_appdata_\savedgames') -Filter '*.sav' -File -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if (-not $newest) { throw "No save found in install A ($ia\_appdata_\savedgames); pass -Save." }
    $Save = $newest.BaseName
}
$saveFiles = foreach ($i in $ia, $ib) {
    $f = Join-Path $i "_appdata_\savedgames\$Save.sav"
    if (-not (Test-Path -LiteralPath $f -PathType Leaf)) { throw "Save '$Save' not found in install: $f" }
    $f
}
$hashA = (Get-FileHash -LiteralPath $saveFiles[0] -Algorithm SHA256).Hash; $hashB = (Get-FileHash -LiteralPath $saveFiles[1] -Algorithm SHA256).Hash
if ($hashA -ne $hashB) { throw "Save '$Save' differs between the installs (SHA256 $hashA vs $hashB): $($saveFiles[0]) / $($saveFiles[1])" }
Write-Host "Shared save: $Save (SHA256 $hashA)"
$analyze = Join-Path $PSScriptRoot 'analyze.py'
$comparison = Join-Path $OutDir 'comparison'
foreach ($p in (Join-Path $OutDir 'A'), (Join-Path $OutDir 'B'), $comparison) { if (Test-Path -LiteralPath $p) { throw "Output already exists: $p" } }
foreach ($side in @(@{n = 'A'; i = $ia; r = $ra}, @{n = 'B'; i = $ib; r = $rb})) {
    Write-Host "Install check $($side.n): $($side.i) vs $($side.r)"
    [void](Test-OgsrInstallFiles -Install $side.i -RepoRoot $side.r -StrictInstall:($StrictInstall -or $OptimizationPair))
}

$common = @{Scenario = $scn; OutDir = $OutDir; Save = $Save; Fps = $Fps; TimeoutSec = $TimeoutSec; ExtraArgs = $ExtraArgs; StrictInstall = $StrictInstall}
$runs = @(
    @{Label = 'A'; Install = $ia; Exe = $ea; RepoRoot = $ra},
    @{Label = 'B'; Install = $ib; Exe = $eb; RepoRoot = $rb}
)
if ($ScopeInventory) { $common.ScopeInventory = $true }
if ($OptimizationPair) {
    . (Join-Path $PSScriptRoot 'ScopeProfile.ps1')
    if ((Get-FileHash -LiteralPath $ea).Hash -ne (Get-FileHash -LiteralPath $eb).Hash) { throw 'OptimizationPair requires identical executables' }
    $profiles = foreach ($r in $runs) {
        Get-ScopeProfile (Join-Path $r.Install '_appdata_\user_ogsr.ltx') Off
        $r.Options = @{OptimizationMode = if ($r.Label -eq 'A') { 'Off' } else { 'On' } }
    }
    if ($profiles[0] -cne $profiles[1]) { throw 'Profiles differ outside optimization switches' }
    $common.StrictInstall = $true
}
if ($TimingOnly) {
    $common.TimingOnly = $true
    $analyze = Join-Path $PSScriptRoot 'timing.py'
}
if ($ReverseOrder) { [array]::Reverse($runs) }
Write-Host "Launch order: $($runs.Label -join ', ')"
Write-Host "Plan: scenario $scn -> $OutDir\A, $OutDir\B, then $Python -I $analyze $OutDir\A $OutDir\B --out $comparison"

if (-not $PSCmdlet.ShouldProcess($OutDir, 'Run the scenario on both builds and compare')) {
    # show each replay's own plan (the child honours -WhatIf and writes nothing)
    foreach ($r in $runs) {
        $options = $r.Options ?? @{}
        & $replay @common @options -Install $r.Install -Exe $r.Exe -Label $r.Label -RepoRoot $r.RepoRoot -WhatIf
    }
    return
}

# --- run both sides, then the comparison -------------------------------------------------------------------------------
foreach ($r in $runs) {
    Write-Host "`n== Replay $($r.Label): $($r.Install)" -ForegroundColor Cyan
    $options = $r.Options ?? @{}
    & $replay @common @options -Install $r.Install -Exe $r.Exe -Label $r.Label -RepoRoot $r.RepoRoot
}
Write-Host "`n== Compare" -ForegroundColor Cyan
if ($ScopeInventory) {
    & $Python -I (Join-Path $PSScriptRoot 'scope_inventory.py') (Join-Path $OutDir 'A') --compare (Join-Path $OutDir 'B')
    if ($LASTEXITCODE -ne 0) { throw 'Scope fixtures differ' }
}
& $Python -I $analyze (Join-Path $OutDir 'A') (Join-Path $OutDir 'B') --out $comparison
if ($LASTEXITCODE -ne 0) { throw "$analyze exited with code $LASTEXITCODE" }
Write-Host "Comparison: $comparison"
