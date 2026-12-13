#Requires -Version 7.0
<#
.SYNOPSIS
    Bounded minimize/restore window probe for an already-running xrEngine
    process, triggered by a genuine immersion_replay marker in its fresh log.

.DESCRIPTION
    Reusable helper for the N5 level-life window test. It must run INSIDE the
    coordinator's test lease: the caller (a private runner wrapper, not part
    of this repo) holds the outer T3 test lock from before game launch
    through process exit and install cleanup, one lease per launch.

    The helper never launches, stops, kills, restarts or sends input to any
    process. The only process interaction is ShowWindowAsync minimize (6) /
    restore (9) plus IsIconic queries against the PID-verified top-level
    window of the given xrEngine process, and read-only tailing of its log.

    Sequence:
      1. Verify -GameProcessId is a running process named xrEngine.
      2. Wait (bounded by -TimeoutSeconds) for the fresh log -Log to appear;
         its creation time must not precede the process start time by more
         than 2 seconds (stale logs are rejected).
      3. Tail the log incrementally (shared read, forward-only position, no
         full rereads; concurrent appends by the engine are expected) until
         a genuine marker line
             immersion_replay: marker minimize frame=<n>
         appears at the start of the message part (raw line start or after
         engine timestamp prefixes "[...] [...]").
      4. Verify the window handle is owned by the process
         (GetWindowThreadProcessId == pid; bounded retry while the handle
         materialises).
      5. Record initial IsIconic state, minimize via ShowWindowAsync, poll
         IsIconic (100 x 20 ms), hold 420 ms, then always restore via
         ShowWindowAsync in a finally block (ownership re-verified first),
         polling until non-iconic.
      6. Verify the success contract (initial=false, minimized=true,
         held=true, after=false) and that the process is still running,
         then write the JSON result to -Output.

    Any failure throws; no output file is written on failure. The restore
    attempt happens even when an error is thrown mid-probe.

.PARAMETER GameProcessId
    PID of the running xrEngine process (launched by the lease holder).

.PARAMETER Log
    Path of the fresh game log file for this process (created at/after
    launch). Opened read-only with ReadWrite sharing; never written to.

.PARAMETER Output
    Path of the JSON result file. Must not exist yet; the helper never
    overwrites files. The parent directory must exist.

.PARAMETER TimeoutSeconds
    Bound for waiting for the log file and the marker line. Default 90.

.OUTPUTS
    On success writes -Output with exactly these fields, in order:
        initial   (bool)    IsIconic before the probe        (must be false)
        start     (string)  ISO 8601 local time before minimize
        minimized (bool)    IsIconic after minimize polling  (must be true)
        observed  (string)  ISO 8601 local time when minimized was read
        held      (bool)    IsIconic after the 420 ms hold   (must be true)
        after     (bool)    IsIconic after restore polling   (must be false)
        restored  (string)  ISO 8601 local time when after was read

.NOTES
    Scripts and original probe: GPT-6.3 Astra (Codex).
    This reusable helper: Qwen3.8-Max.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [int]$GameProcessId,

    [Parameter(Mandatory)]
    [string]$Log,

    [Parameter(Mandatory)]
    [string]$Output,

    [ValidateRange(1, 3600)]
    [int]$TimeoutSeconds = 90
)

$ErrorActionPreference = 'Stop'

# ---------------------------------------------------------------- validation
if ($GameProcessId -le 0) { throw "GameProcessId must be a positive PID, got $GameProcessId" }

$logPath = $PSCmdlet.GetUnresolvedProviderPathFromPSPath($Log)
$outPath = $PSCmdlet.GetUnresolvedProviderPathFromPSPath($Output)

if (Test-Path -LiteralPath $outPath) { throw "Output already exists, refusing to overwrite: $outPath" }
$outDir = Split-Path -Parent $outPath
if ($outDir -and -not (Test-Path -LiteralPath $outDir -PathType Container)) { throw "Output directory does not exist: $outDir" }

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class N5WindowProber {
    [DllImport("user32.dll")] public static extern bool ShowWindowAsync(IntPtr hwnd, int cmd);
    [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr hwnd);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
}
'@

function Test-GameAlive {
    param([Diagnostics.Process]$Process, [string]$Stage)
    $Process.Refresh()
    if ($Process.HasExited) { throw "xrEngine process $($Process.Id) exited before $Stage" }
}

# ------------------------------------------------------- process validation
$proc = Get-Process -Id $GameProcessId -ErrorAction SilentlyContinue
if (-not $proc) { throw "No running process with PID $GameProcessId" }
if ($proc.ProcessName -ne 'xrEngine') { throw "Process $GameProcessId is '$($proc.ProcessName)', not xrEngine" }
$procStart = $proc.StartTime

$markerPattern = '^(?:\[[^\]]*\]\s*)*immersion_replay: marker minimize frame=\d+'
$elapsed = [Diagnostics.Stopwatch]::StartNew()
$fs = $null

try {
    # ------------------------------------------- wait for the fresh log file
    while ($true) {
        if (Test-Path -LiteralPath $logPath -PathType Leaf) {
            $logItem = Get-Item -LiteralPath $logPath
            if ($logItem.CreationTime -lt $procStart.AddSeconds(-2)) {
                $created = $logItem.CreationTime.ToString('O')
                $started = $procStart.ToString('O')
                throw "Log '$logPath' was created $created, more than 2 s before process start $started; it is not a fresh log for PID $GameProcessId"
            }
            # Shared read so the engine can keep appending while we tail.
            $fs = [IO.FileStream]::new($logPath, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::ReadWrite)
            break
        }
        if ($elapsed.Elapsed.TotalSeconds -gt $TimeoutSeconds) { throw "Timeout: log '$logPath' did not appear within $TimeoutSeconds s" }
        Test-GameAlive $proc 'log file creation'
        Start-Sleep -Milliseconds 200
    }

    # ------------------------------ incremental tail until the marker lands
    $decoder = [Text.Encoding]::UTF8.GetDecoder()
    $buf = [byte[]]::new(16384)
    $pending = ''
    $markerSeen = $false

    while (-not $markerSeen) {
        $read = $fs.Read($buf, 0, $buf.Length)
        if ($read -gt 0) {
            $chars = [char[]]::new($decoder.GetCharCount($buf, 0, $read))
            [void]$decoder.GetChars($buf, 0, $read, $chars, 0)
            $pending += [string]::new($chars)
            while (($nl = $pending.IndexOf("`n")) -ge 0) {
                $line = $pending.Substring(0, $nl).TrimEnd("`r")
                $pending = $pending.Substring($nl + 1)
                if ($line -match $markerPattern) { $markerSeen = $true; break }
            }
            if ($markerSeen) { break }
            if ($elapsed.Elapsed.TotalSeconds -gt $TimeoutSeconds) { throw "Timeout: marker 'immersion_replay: marker minimize frame=<n>' not seen in '$logPath' within $TimeoutSeconds s" }
            continue
        }
        # No new bytes: guard against truncation/recreation, timeout and exit.
        if ($fs.Length -lt $fs.Position) { $fs.Position = 0; $pending = ''; $decoder.Reset() }
        if ($elapsed.Elapsed.TotalSeconds -gt $TimeoutSeconds) { throw "Timeout: marker 'immersion_replay: marker minimize frame=<n>' not seen in '$logPath' within $TimeoutSeconds s" }
        Test-GameAlive $proc 'marker emission'
        Start-Sleep -Milliseconds 150
    }

    # --------------------------------------- verified window for this PID
    Test-GameAlive $proc 'window probe'
    $wnd = [IntPtr]::Zero
    $retry = [Diagnostics.Stopwatch]::StartNew()
    while ($true) {
        Test-GameAlive $proc 'window handle'
        $proc.Refresh()
        $wnd = $proc.MainWindowHandle
        if ($wnd -ne [IntPtr]::Zero) {
            [uint32]$owner = 0
            if ([N5WindowProber]::GetWindowThreadProcessId($wnd, [ref]$owner) -and $owner -eq [uint32]$GameProcessId) { break }
        }
        if ($retry.Elapsed.TotalSeconds -gt 5) { throw 'No verified game window' }
        Start-Sleep -Milliseconds 200
    }

    # ------------------------------------------------ minimize / hold / restore
    $times = [ordered]@{
        initial   = $false
        start     = ''
        minimized = $false
        observed  = ''
        held      = $false
        after     = $false
        restored  = ''
    }

    try {
        $times.initial = [N5WindowProber]::IsIconic($wnd)
        $times.start = [DateTime]::Now.ToString('O')
        if ($times.initial) { throw 'Window already minimized before probe' }
        if (-not [N5WindowProber]::ShowWindowAsync($wnd, 6)) { throw 'minimize failed' }
        for ($i = 0; $i -lt 100 -and -not [N5WindowProber]::IsIconic($wnd); $i++) { Start-Sleep -Milliseconds 20 }
        $times.minimized = [N5WindowProber]::IsIconic($wnd)
        $times.observed = [DateTime]::Now.ToString('O')
        Start-Sleep -Milliseconds 420
        $times.held = [N5WindowProber]::IsIconic($wnd)
    }
    finally {
        # Guaranteed restore: only if the window still belongs to our live PID.
        if ($wnd -ne [IntPtr]::Zero -and -not $proc.HasExited) {
            [uint32]$ownerPost = 0
            if ([N5WindowProber]::GetWindowThreadProcessId($wnd, [ref]$ownerPost) -and $ownerPost -eq [uint32]$GameProcessId) {
                [void][N5WindowProber]::ShowWindowAsync($wnd, 9)
            }
        }
    }

    for ($i = 0; $i -lt 100 -and [N5WindowProber]::IsIconic($wnd); $i++) { Start-Sleep -Milliseconds 20 }
    $times.after = [N5WindowProber]::IsIconic($wnd)
    $times.restored = [DateTime]::Now.ToString('O')

    # ------------------------------------------------- success contract checks
    Test-GameAlive $proc 'post-restore checks'
    if ($times.initial) { throw 'Contract violation: initial must be false' }
    if (-not $times.minimized) { throw 'Window did not reach minimized state' }
    if (-not $times.held) { throw 'Window did not stay minimized for the 420 ms hold' }
    if ($times.after) { throw 'Window did not restore' }

    $times | ConvertTo-Json | Set-Content -LiteralPath $outPath
    Write-Output "window probe ok: minimized=$($times.minimized) held=$($times.held) after=$($times.after) -> $outPath"
}
finally {
    if ($fs) { $fs.Dispose() }
}
