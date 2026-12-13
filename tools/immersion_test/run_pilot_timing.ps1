# Capture-free continuity pilot. Each run_fixtures call owns its lock through cleanup.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$InstallA,
    [Parameter(Mandatory)][string]$InstallB,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Exe = 'bin_x64/xrEngine.exe'
)
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $OutDir) { throw "Use a fresh output directory: $OutDir" }
$scenario = Join-Path $PSScriptRoot 'scenarios/scope_inventory.imr'
$runner = Join-Path $PSScriptRoot 'run_fixtures.ps1'
$installs = @{A=$InstallA; B=$InstallB}
$modes = @{A='Off'; B='On'}
$monitor = Get-Command nvidia-smi.exe -ErrorAction SilentlyContinue
foreach ($pair in 1..6) {
    $order = if ($pair % 2) { 'A','B' } else { 'B','A' }
    foreach ($side in $order) {
        $dest = Join-Path $OutDir "$pair/$side"
        & $runner -Install $installs[$side] -Exe $Exe -Scenario $scenario -OutDir $dest -Mode $modes[$side]
        # Advisory snapshot only. The mutex is already released by this point.
        if ($monitor) {
            & $monitor.Source --query-gpu=timestamp,name,driver_version,temperature.gpu,clocks.gr,utilization.gpu,memory.used --format=csv |
                Set-Content -LiteralPath (Join-Path $dest 'post-run.csv')
        }
    }
}
& python -I (Join-Path $PSScriptRoot 'pilot_timing.py') $OutDir (Join-Path $OutDir 'summary.json')
if ($LASTEXITCODE) { throw "Timing validation or budget gate failed ($LASTEXITCODE). Inspect $OutDir" }
