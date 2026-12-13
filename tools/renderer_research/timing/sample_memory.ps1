# Sample Windows per-process GPU memory in a dedicated diagnostic launch.
# Never use this process's frame times in a timing series. GPU counters
# refresh asynchronously. A sampled high-water mark is a lower bound.
param([Parameter(Mandatory)][Diagnostics.Process]$GameProcess,
      [Parameter(Mandatory)][string]$OutputFile)
$ErrorActionPreference = 'Stop'
$clock = [Diagnostics.Stopwatch]::StartNew()
$rows = [Collections.Generic.List[object]]::new()
try {
    while (-not $GameProcess.WaitForExit(300) -and $clock.Elapsed.TotalSeconds -lt 90) {
        $samples = Get-CimInstance -ClassName Win32_PerfFormattedData_GPUPerformanceCounters_GPUProcessMemory -Filter "Name LIKE 'pid_$($GameProcess.Id)_%'" -OperationTimeoutSec 5
        foreach ($sample in $samples) {
            if ($sample.Name -notlike "pid_$($GameProcess.Id)_*") { continue }
            $rows.Add([pscustomobject]@{
                elapsed_ms=$clock.ElapsedMilliseconds
                instance=$sample.Name
                dedicated_bytes=$sample.DedicatedUsage
                shared_bytes=$sample.SharedUsage
                committed_bytes=$sample.TotalCommitted
            })
        }
    }
} finally {
    if (-not $GameProcess.HasExited) { $GameProcess.Kill($true) }
    $GameProcess.WaitForExit()
    $rows | Export-Csv -LiteralPath $OutputFile -NoTypeInformation
}
if ($rows.Count -eq 0) { throw 'No GPU process memory samples' }
