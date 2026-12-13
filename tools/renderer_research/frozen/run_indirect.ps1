# One process per lease. Prefix faults omit exactly the last draw.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][string]$Prefix,
    [ValidateSet('reference','indirect')][string]$Mode = 'indirect',
    [string]$Lock = "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1"
)
$ErrorActionPreference = 'Stop'
$program = (Resolve-Path -LiteralPath $Exe).Path
$ledger = Get-Content -LiteralPath "$Prefix.json" -Raw | ConvertFrom-Json
$draws = @($ledger.draws)
$n = $draws.Count
if ($n -lt 1 -or $n -gt 8) { throw 'Expected one to eight archives' }
$api = if ($Mode -eq 'reference') { 11 } else { 12 }
$files = @("$Prefix.bin")
for ($i=1; $i -lt $n; ++$i) { $files += "$Prefix.bin.$i" }
function Confirm-Inputs {
    for ($i=0; $i -lt $n; ++$i) {
        if ((Get-FileHash -LiteralPath $files[$i]).Hash -ne $draws[$i].archive_sha256) {
            throw "Archive $i changed"
        }
    }
    if ((Get-FileHash -LiteralPath "$Prefix.slots").Hash -ne $ledger.slots_sha256) {
        throw 'Slot manifest changed'
    }
}
Confirm-Inputs
$slots = Get-Content -LiteralPath "$Prefix.slots"
$identity = (Get-FileHash -LiteralPath $program).Hash
foreach ($fault in 0..$n) {
    $count = if ($fault) { $fault } else { $n }
    $report = if ($fault) { "$Prefix.skip$fault.$api.txt" } else { "$Prefix.det$api.txt" }
    if (Test-Path -LiteralPath $report) { throw "Existing report $report" }
    $params = @($files[0])
    for ($i=1; $i -lt $count; ++$i) { $params += @('--next', $files[$i]) }
    if ($fault) { $params += '--skip-draw' }
    if ($api -eq 12) {
        $path = "$Prefix.slots"
        if ($count -lt $n) {
            $path = "$Prefix.skip$count.slots"
            $header = "R5SLOTS 1 $($draws[0].frame) $count"
            @($header) + $slots[1..($count+2)] | Set-Content -LiteralPath $path -Encoding ascii
        }
        $params += @('--gbv','--indirect',$path)
        if ($ledger.view -eq 'main') { $params += '--stationary-velocity' }
    }
    & $Lock -Owner "OGSR R5 / frozen$api $count skip=$fault" -WaitSeconds 600 -Run {
        if (Get-Process xrEngine,visibility11,visibility12,frozen11,frozen12 -ErrorAction SilentlyContinue) {
            throw 'Renderer process already running'
        }
        & $program @params *> $report
        if ($LASTEXITCODE -ne [int]($fault -gt 0)) { throw "Unexpected exit $LASTEXITCODE in $report" }
    }
}
Confirm-Inputs
if ((Get-FileHash -LiteralPath $program).Hash -ne $identity) { throw 'Replay program changed' }
if ($api -eq 12) {
    python -B "$PSScriptRoot/../overlap/indirect_report.py" $Prefix
    if ($LASTEXITCODE) { throw 'Coverage or control failure' }
}
