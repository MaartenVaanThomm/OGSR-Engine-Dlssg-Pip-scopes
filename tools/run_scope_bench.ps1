<#
.SYNOPSIS
  Runs the automated PiP scope bench (pip_bench) against a game install.

.DESCRIPTION
  All validation happens before anything in the install is touched: the save file must exist,
  every bench tag must match [A-Za-z0-9_-]{1,32} (long ablation cvar names are truncated
  deterministically), -Ablate requires -Exe opt and at least one r_3dss_pip_opt_* cvar.

  Deployment order: prepare_scope_test.ps1 first (it deploys an untagged xrEngine.exe), then
  bin_x64\xrEngine.pip<base|opt>.exe is copied over <Install>\bin_x64\xrEngine.exe LAST.
  keypress_on_start is set to off in <Install>\_appdata_\user_ogsr.ltx (Latin-1).

  Each run writes <Install>\_appdata_\pip_bench.ltx (Latin-1): variant cvar lines, then
  "pip_bench <tag> quit". Unless -NoTracy, tracy-capture is started in the background before
  the game (stopped in a finally block if anything fails). The game is launched with
  "-xr_log -$cfg_load pip_bench -start server(<save>/single/alife/load) client(localhost)" (-start
  last: the engine executes everything after "-start " as the console command; "-load" crashes
  because "load" initializes the script engine before the renderer has set luabind's allocator). After the game exits, tracy-csvexport writes a CPU
  aggregate CSV and a GPU per-event CSV.

  Every launch writes a run manifest <Install>\_appdata_\logs\pip_run_<tag>_<time>.json with
  the exe variant + hash, save, launch line, start/end times, game exit code, frame/summary
  CSVs, tracy trace + export paths, exporter exit codes, the screenshots created during the
  run and the ablation cvar. A tracy trace is recorded only if tracy-capture exited cleanly
  (code 0, not killed) AND the trace file exists; a failed or killed capture can leave a
  partial trace behind, so tracy_trace is then null with the reason and the csvexport exports
  are skipped entirely (both export fields null, reason "capture failed: ..."). Otherwise the
  rule is: a path is recorded only if the file exists AND the command that produced it
  succeeded; the field is null and the exit code / reason is kept (tracy_trace_reason,
  tracy_cpu_reason, tracy_gpu_reason) so compare never consumes a partial trace or export.

  Screenshots created during the run are paired to the engine's "[pip_bench] screenshot
  seg=<i> attempt=<a> requested" log lines in the newest xray log (each file to the request
  with the nearest YYYYMMDD_HHMMSS(.mmm) timestamp, within 5 s; last attempt per segment) and
  stored as screenshots: [{seg, attempt, file}]. Without request lines they are stored as a
  plain file list and compare falls back to pairing by order.
  compare_scope_bench.ps1 reads only manifests.

  With -Ablate, one run per r_3dss_pip_opt_* cvar (read from xrRender_console.cpp) with that
  cvar set to 0 and all others set to 1, tag opt_no_<cvar>. Restore the prepared
  user config afterwards so the last disabled option does not affect later runs.
  Opt deployments also write pip_opt_off.ltx and pip_opt_on.ltx for manual A/B via cfg_load.

  Tracy tools: -TracyDir or $env:OGSR_TRACY_DIR must hold tracy-capture.exe and tracy-csvexport.exe.

  Shared launch helpers (exe/pdb deploy, launch line, newest log, config backup/restore, install
  check) live in tools\common\OgsrTestLaunch.psm1, also used by immersion_test\run_replay.ps1.
  -RepoRoot <checkout> takes the exe (bin_x64\xrEngine.pip<base|opt>.exe), prepare_scope_test.ps1,
  the cvar list and the gamedata to check against from that checkout instead of this script's own
  (to bench another build's checkout). After the deploy the install's shaders/pip_scopes.ltx are
  compared with that checkout; after each run the newest game log is scanned for "Unknown command"
  lines naming a fork command (r_3dss_pip_*, g_immersion_*, pip_bench_*, immersion_replay). Both
  only warn (and are recorded in the run manifest as install_warnings) unless -StrictInstall, which
  fails the run (after cleanup). -WhatIf validates and prints the plan, then changes nothing.

.EXAMPLE
  pwsh tools\run_scope_bench.ps1 -Install E:\Gry\OGSR-GA -Exe base
  pwsh tools\run_scope_bench.ps1 -Install E:\Gry\OGSR-GA -Exe opt -Ablate
#>
[CmdletBinding(SupportsShouldProcess)]
param(
    # Target install (needs bin_x64\, gamedata\, _appdata_\). Pass -Install or set $env:OGSR_TEST_INSTALL.
    [string]$Install = $(if ($env:OGSR_TEST_INSTALL) { $env:OGSR_TEST_INSTALL } else { '' }),
    # Which repo exe to bench: base (xrEngine.pipbase.exe) or opt (xrEngine.pipopt.exe).
    [ValidateSet('base', 'opt')]
    [string]$Exe = 'base',
    # Saved game to load at startup (name without extension, as shown in the load menu). Default: test.
    [string]$Save = 'test',
    # Run the bench once per r_3dss_pip_opt_* cvar with that cvar set to 0 (tag opt_no_<cvar>). Requires -Exe opt.
    [switch]$Ablate,
    # Do not start tracy-capture / run tracy-csvexport.
    [switch]$NoTracy,
    # Folder with tracy-capture.exe and tracy-csvexport.exe. Pass -TracyDir or set $env:OGSR_TRACY_DIR.
    [string]$TracyDir = $(if ($env:OGSR_TRACY_DIR) { $env:OGSR_TRACY_DIR } else { '' }),
    # Extra cvar lines for pip_bench.ltx, as name=value (e.g. -Variant r_3dss_pip_opt_x=0).
    [string[]]$Variant = @(),
    # Checkout to bench/compare against (default: the checkout this script lives in).
    [string]$RepoRoot = '',
    # Fail instead of warn when the install differs from the checkout or the game log reports Unknown command for a fork command.
    [switch]$StrictInstall
)

$ErrorActionPreference = 'Stop'
$Variant = @($Variant | ForEach-Object { $_ -split ',' } | Where-Object { $_ -and $_.Trim() } | ForEach-Object { $_.Trim() })
Import-Module (Join-Path $PSScriptRoot 'common\OgsrTestLaunch.psm1') -Force
$repo = Resolve-OgsrRepoRoot -RepoRoot $RepoRoot -Default (Split-Path -Parent $PSScriptRoot)
$latin1 = [System.Text.Encoding]::GetEncoding(28591) # round-trips any byte; the game's text files are ANSI

function Info($msg) { Write-Host "  $msg" }
function Step($msg) { Write-Host "`n== $msg" -ForegroundColor Cyan }

# --- tag validation (before any deployment) ----------------------------------------------------------------------

function Test-BenchTag([string]$Tag) { return ($Tag -cmatch '^[A-Za-z0-9_-]{1,32}$') }

# Deterministic tag for long cvar names: first 20 chars + 4-char hash of the full name.
function ConvertTo-BenchTag([string]$Name) {
    if (Test-BenchTag $Name) { return $Name }
    $safe = ($Name -replace '[^A-Za-z0-9_-]', '_')
    $hash = [System.BitConverter]::ToString(
        [System.Security.Cryptography.SHA256]::HashData([System.Text.Encoding]::UTF8.GetBytes($Name))
    ).Replace('-', '').Substring(0, 4).ToLowerInvariant()
    $tag = ($safe.Substring(0, [Math]::Min(20, $safe.Length)) + '_' + $hash)
    if (-not (Test-BenchTag $tag)) { throw "Cannot build a valid bench tag from '$Name' (got '$tag')." }
    return $tag
}

function Get-OptCvars {
    $consoleCpp = Join-Path $repo 'ogsr_engine\Layers\xrRender\xrRender_console.cpp'
    $names = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::Ordinal)
    foreach ($line in [System.IO.File]::ReadAllLines($consoleCpp)) {
        foreach ($m in [regex]::Matches($line, 'CMD\d+\([^)]*?"(r_3dss_pip_opt_[A-Za-z0-9_]+)"')) {
            [void]$names.Add($m.Groups[1].Value)
        }
    }
    return @($names | Sort-Object)
}

# --- tracy capture outcome ----------------------------------------------------------------------------------------
# A trace is usable only if tracy-capture exited on its own with code 0 AND wrote the file. A
# failed or killed capture can leave a partial trace file behind; it must never be exported or
# recorded, so the csvexport exports are skipped entirely when the capture did not succeed.
function Get-CaptureOutcome {
    param(
        [bool]$CaptureRan,     # a tracy-capture process was started
        [bool]$CaptureKilled,  # it had to be killed after the 30 s flush window
        $ExitCode,             # capture exit code, $null when unavailable
        [bool]$TraceExists     # the trace file exists on disk
    )
    if (-not $CaptureRan)   { return @{ ok = $false; exitCode = $null; reason = 'tracy disabled (-NoTracy)' } }
    if ($CaptureKilled)     { return @{ ok = $false; exitCode = $ExitCode; reason = 'tracy-capture was killed after 30 s without a clean exit' } }
    if ($null -eq $ExitCode) { return @{ ok = $false; exitCode = $null; reason = 'tracy-capture exit code unavailable' } }
    if ($ExitCode -ne 0)    { return @{ ok = $false; exitCode = $ExitCode; reason = "tracy-capture exited with code $ExitCode" } }
    if (-not $TraceExists)  { return @{ ok = $false; exitCode = $ExitCode; reason = 'tracy-capture exited 0 but wrote no trace file' } }
    return @{ ok = $true; exitCode = $ExitCode; reason = $null }
}

# --- screenshot pairing -------------------------------------------------------------------------------------------
# The engine logs one "[pip_bench] screenshot seg=<i> attempt=<a> requested" line per on-segment
# attempt, each carrying a YYYYMMDD_HHMMSS(.mmm) timestamp. Every screenshot file created during
# the run is assigned to the request with the nearest timestamp (file LastWriteTime, within 5 s);
# only the last attempt per segment is kept. Returns @{ mode; shots; unmatched }: mode 'log' ->
# shots = [{seg, attempt, file}], mode 'fallback' (no request lines found) -> shots = [path, ...].
function Get-BenchScreenshots {
    param(
        [string]$LogsDir,
        [string]$ScreensDir,
        [hashtable]$ShotsBefore, # names of the screenshot files that existed before the run
        [datetime]$LaunchTime
    )
    $latin1enc = [System.Text.Encoding]::GetEncoding(28591)
    $newShots = @()
    if (Test-Path -LiteralPath $ScreensDir) {
        $newShots = @(Get-ChildItem -LiteralPath $ScreensDir -File |
            Where-Object { -not $ShotsBefore.ContainsKey($_.Name) } |
            Sort-Object LastWriteTime)
    }
    # newest xray log written during this run (fallback: the newest log at all)
    $xrayLog = Get-OgsrLatestLog -LogsDir $LogsDir -Since $LaunchTime -FallbackToNewest
    $requests = @()
    if ($xrayLog) {
        $msgRe = [regex]'\[pip_bench\] screenshot seg=(?<seg>\d+) attempt=(?<att>\d+) requested'
        $tsRe  = [regex]'(?<ts>\d{8}_\d{6}(?:\.\d{1,3})?)'
        foreach ($line in [System.IO.File]::ReadAllLines($xrayLog.FullName, $latin1enc)) {
            $m = $msgRe.Match($line)
            if (-not $m.Success) { continue }
            $t = $tsRe.Match($line)
            if (-not $t.Success) { continue } # request line without a usable timestamp: skip
            # [string[]] cast: without it PowerShell binds the array to the single-format overload
            $ts = [datetime]::ParseExact($t.Groups['ts'].Value, [string[]]@('yyyyMMdd_HHmmss.fff', 'yyyyMMdd_HHmmss'),
                [System.Globalization.CultureInfo]::InvariantCulture, [System.Globalization.DateTimeStyles]::None)
            $requests += [pscustomobject]@{ seg = [int]$m.Groups['seg'].Value; attempt = [int]$m.Groups['att'].Value; time = $ts }
        }
    }
    if ($requests.Count -eq 0) {
        return @{ mode = 'fallback'; unmatched = 0; shots = @($newShots | ForEach-Object { $_.FullName }) }
    }
    $bySeg = @{}
    $unmatched = 0
    foreach ($shot in $newShots) {
        $best = $null; $bestDelta = 5.0
        foreach ($req in $requests) {
            $delta = [Math]::Abs(($shot.LastWriteTime - $req.time).TotalSeconds)
            if ($delta -le 5.0 -and ($null -eq $best -or $delta -lt $bestDelta)) { $best = $req; $bestDelta = $delta }
        }
        if ($null -eq $best) { $unmatched++; continue }
        $cur = if ($bySeg.ContainsKey($best.seg)) { $bySeg[$best.seg] } else { $null }
        if ($null -eq $cur -or $best.attempt -ge $cur.attempt) {
            $bySeg[$best.seg] = [pscustomobject]@{ seg = $best.seg; attempt = $best.attempt; file = $shot.FullName }
        }
    }
    $shots = @($bySeg.Values | Sort-Object seg | ForEach-Object { [pscustomobject]@{ seg = $_.seg; attempt = $_.attempt; file = $_.file } })
    return @{ mode = 'log'; unmatched = $unmatched; shots = $shots }
}

# --- preflight: validate everything, touch nothing ----------------------------------------------------------------

if (-not $Install) { throw 'No test install specified. Pass -Install <game folder> or set $env:OGSR_TEST_INSTALL.' }
$Install = (Resolve-Path -LiteralPath $Install).Path
foreach ($sub in 'bin_x64', 'gamedata') {
    if (-not (Test-Path -LiteralPath (Join-Path $Install $sub))) { throw "Not a game install (missing $sub): $Install" }
}

$saveFile = Join-Path $Install "_appdata_\savedgames\$Save.sav"
if (-not (Test-Path -LiteralPath $saveFile)) { throw "Save not found: $saveFile (pass -Save <name>). Nothing was changed in the install." }

if ($Ablate -and $Exe -ne 'opt') { throw '-Ablate requires -Exe opt.' }

# variant cvar lines, validated before any deployment
$variantLines = @($Variant | ForEach-Object {
    if ($_ -notmatch '^([A-Za-z0-9_]+)=(\S+)$') { throw "Bad -Variant '$_': expected name=value" }
    "$($Matches[1]) $($Matches[2])"
})

# run plan: tag + ablation cvar per run
$runs = @()
if ($Ablate) {
    $cvars = Get-OptCvars
    if (-not $cvars) {
        Write-Host 'No r_3dss_pip_opt_* cvars registered in xrRender_console.cpp - nothing to ablate.'
        exit 0
    }
    foreach ($c in $cvars) {
        # The game saves cvars on exit. Each sample must start with exactly one option off.
        $settings = foreach ($name in $cvars) { "$name $([int]($name -ne $c))" }
        $runs += [pscustomobject]@{ Tag = (ConvertTo-BenchTag "opt_no_$c"); Cvar = $c; Lines = @($settings) }
    }
} else {
    $runs += [pscustomobject]@{ Tag = $Exe; Cvar = $null; Lines = $variantLines }
}
foreach ($r in $runs) {
    if (-not (Test-BenchTag $r.Tag)) { throw "Invalid bench tag '$($r.Tag)' - must match [A-Za-z0-9_-]{1,32}." }
}

$exeSrc = Join-Path $repo "bin_x64\xrEngine.pip$Exe.exe"
if (-not (Test-Path -LiteralPath $exeSrc)) { throw "Missing $exeSrc - build the $Exe exe first (docs/SCOPE_OPTIMIZATION_PLAN.md phase 0 item 4)." }
$prepareScript = Join-Path $repo 'tools\prepare_scope_test.ps1'
if (-not (Test-Path -LiteralPath $prepareScript)) { throw "Missing $prepareScript" }

$captureExe = $null; $csvExportExe = $null
if (-not $NoTracy) {
    if (-not $TracyDir) { throw 'Tracy wanted but no tool dir given. Pass -TracyDir <dir> or set $env:OGSR_TRACY_DIR (must hold tracy-capture.exe and tracy-csvexport.exe).' }
    $TracyDir = (Resolve-Path -LiteralPath $TracyDir).Path
    $captureExe = Join-Path $TracyDir 'tracy-capture.exe'
    $csvExportExe = Join-Path $TracyDir 'tracy-csvexport.exe'
    foreach ($t in $captureExe, $csvExportExe) {
        if (-not (Test-Path -LiteralPath $t)) { throw "Missing $(Split-Path -Leaf $t) in $TracyDir. Pass -TracyDir <dir> or set `$env:OGSR_TRACY_DIR to the folder with tracy-capture.exe and tracy-csvexport.exe." }
    }
}

$installPrefix = $Install.TrimEnd('\') + '\' # trailing separator: OGSR-GA2 must not match OGSR-GA
$running = Get-Process -Name xrEngine -ErrorAction SilentlyContinue |
    Where-Object { $_.Path -and $_.Path.StartsWith($installPrefix, [System.StringComparison]::OrdinalIgnoreCase) }
if ($running) { throw "xrEngine.exe is running from $Install (PID $($running.Id -join ', ')). Close the game first." }

# --- plan / -WhatIf: nothing below the gate runs under -WhatIf ---------------------------------------------------

$launchLine = New-OgsrLaunchLine -Prefix @('-xr_log', '-$cfg_load pip_bench') -Save $Save # the CSV needs the log on disk; no -forcedlssgbridge: the bridge pacer must not shape frame times
Step "Plan: $($runs.Count) run(s) of $exeSrc"
Info "Install: $Install"
Info "Checkout: $repo"
Info "Tags: $(($runs | ForEach-Object { $_.Tag }) -join ', ')"
Info "Launch: xrEngine.exe $launchLine"
if ($WhatIfPreference) {
    # the deploy would overwrite these files; show the current state for information only
    try { [void](Test-OgsrInstallFiles -Install $Install -RepoRoot $repo) } catch { Write-Warning $_.Exception.Message }
}
if (-not $PSCmdlet.ShouldProcess($Install, "Deploy $exeSrc and run the PiP bench ($($runs.Count) run(s))")) { return }

# --- deploy (only after all validation passed) -------------------------------------------------------------------

New-Item -ItemType Directory -Force -Path (Join-Path $Install '_appdata_') | Out-Null
$logsDir = Join-Path $Install '_appdata_\logs'
New-Item -ItemType Directory -Force -Path $logsDir | Out-Null

Step 'Deploy: shaders/settings via prepare_scope_test.ps1 (no -Launch, no DLSS-G bridge flag)'
& $prepareScript -Install $Install -Save $Save -GameArgs ''

Step "Deploy: $exeSrc as xrEngine.exe (last, so prepare_scope_test.ps1's untagged exe does not win)"
$binDst = Join-Path $Install 'bin_x64'
$orig = Join-Path $binDst 'xrEngine.orig.exe'
if (-not (Test-Path -LiteralPath $orig) -and (Test-Path -LiteralPath (Join-Path $binDst 'xrEngine.exe'))) {
    Copy-Item -LiteralPath (Join-Path $binDst 'xrEngine.exe') $orig
    Info 'Kept the original exe as xrEngine.orig.exe'
}
[void](Copy-OgsrExe -Exe $exeSrc -BinDir $binDst -Name 'xrEngine')
[void](Copy-OgsrExe -Exe $exeSrc -BinDir $binDst -Name "xrEngine.pip$Exe")
Info "xrEngine.pip$Exe.exe -> xrEngine.exe and xrEngine.pip$Exe.exe in $binDst"
$exeHash = (Get-FileHash -LiteralPath $exeSrc -Algorithm SHA256).Hash.ToLowerInvariant()

# the deploy must have put this checkout's shaders/pip_scopes.ltx into the install (-StrictInstall: fail otherwise)
Step 'Install check: gamedata vs checkout'
[void](Test-OgsrInstallFiles -Install $Install -RepoRoot $repo -StrictInstall:$StrictInstall)

Step 'Deploy: keypress_on_start off in _appdata_\user_ogsr.ltx'
$userLtx = Join-Path $Install '_appdata_\user_ogsr.ltx'
$ltxText = if (Test-Path -LiteralPath $userLtx) { [System.IO.File]::ReadAllText($userLtx, $latin1) } else { '' }
$keyLine = 'keypress_on_start off'
if ($ltxText -match '(?m)^\s*keypress_on_start\s+\S+.*$') {
    $ltxText = $ltxText -replace '(?m)^(\s*)keypress_on_start\s+\S+.*$', "`${1}$keyLine"
} else {
    if ($ltxText -and -not $ltxText.EndsWith("`n")) { $ltxText += "`r`n" }
    $ltxText += $keyLine + "`r`n"
}
[System.IO.File]::WriteAllText($userLtx, $ltxText, $latin1)
Info "Set keypress_on_start off in $userLtx"
$configState = New-OgsrConfigBackup -Path $userLtx # the prepared config; restored after an ablation (the game saves cvars on exit)

if ($Exe -eq 'opt') {
    $options = Get-OptCvars
    foreach ($preset in 'off', 'on') {
        $commands = foreach ($name in $options) { "$name $([int]($preset -eq 'on'))" }
        $path = Join-Path $Install "_appdata_\pip_opt_$preset.ltx"
        [System.IO.File]::WriteAllLines($path, [string[]]$commands, $latin1)
    }
}

# --- one bench run -----------------------------------------------------------------------------------------------

function Invoke-BenchRun {
    param([pscustomobject]$Run)

    $Tag = $Run.Tag
    Step "Bench run: tag=$Tag"

    # pip_bench.ltx (variant cvars first, the bench command last)
    $ltx = Join-Path $Install '_appdata_\pip_bench.ltx'
    $lines = @($Run.Lines) + @("pip_bench $Tag quit")
    [System.IO.File]::WriteAllText($ltx, (($lines -join "`r`n") + "`r`n"), $latin1)
    Info "Wrote $ltx ($($lines.Count) lines)"

    $time = Get-Date -Format 'yyyyMMdd_HHmmss'
    $screensDir = Join-Path $Install '_appdata_\screenshots'
    $shotsBefore = @{}
    if (Test-Path -LiteralPath $screensDir) {
        Get-ChildItem -LiteralPath $screensDir -File | ForEach-Object { $shotsBefore[$_.Name] = $true }
    }

    # tracy capture in the background (waits for the client; the engine uses TRACY_ON_DEMAND)
    $tracePath = $null; $cpuCsvPath = $null; $gpuCsvPath = $null
    $capProc = $null; $capKilled = $false; $cpuExportCode = $null; $gpuExportCode = $null
    if ($captureExe) {
        $tracePath = Join-Path $logsDir "pip_${Tag}_${time}.tracy"
        $cpuCsvPath = Join-Path $logsDir "pip_${Tag}_${time}_cpu.csv"
        $gpuCsvPath = Join-Path $logsDir "pip_${Tag}_${time}_gpu.csv"
        $capArgs = ('-o "' + $tracePath + '" -f')
        $capProc = Start-Process -FilePath $captureExe -ArgumentList $capArgs -PassThru
        Info "tracy-capture PID $($capProc.Id) -> $tracePath"
    }

    $gameExitCode = $null; $launchTime = $null; $gameProc = $null
    try {
        # launch: -xr_log -$cfg_load pip_bench -start server(<save>/single/alife/load) client(localhost)
        # (no space after -$; -start last: everything after "-start " is the console command;
        # not -load: "load" runs ai() -> luabind::open before luabind's allocator exists -> crash)
        $binDst = Join-Path $Install 'bin_x64'
        $gameArgs = $launchLine
        $launchTime = Get-Date
        Step "Launching: xrEngine.exe $gameArgs"
        $gameProc = Start-Process -FilePath (Join-Path $binDst 'xrEngine.exe') -ArgumentList $gameArgs -WorkingDirectory $binDst -PassThru
        $gameProc.WaitForExit()
        $gameExitCode = $gameProc.ExitCode
        Info "Game exited (code $gameExitCode) after $((Get-Date) - $launchTime)"
    } finally {
        Stop-OgsrProcess -Process $gameProc
        if ($capProc) {
            # give the capture up to 30 s to flush, then stop it
            for ($i = 0; $i -lt 30 -and -not $capProc.HasExited; $i++) { Start-Sleep -Seconds 1 }
            if (-not $capProc.HasExited) { Stop-Process -Id $capProc.Id -Force; $capKilled = $true; Info 'tracy-capture stopped after 30 s' }
            else { Info 'tracy-capture finished on its own' }
        }
    }

    # tracy-csvexport: CPU aggregate (mean_ns per zone) and GPU per-event (-g, aggregated by compare).
    # The export file is kept only if the exporter exited 0; a failed export's partial file is
    # removed so it can never be consumed (R11/R12). The exports run only when the capture itself
    # succeeded: a failed or killed capture can leave a partial trace, which must not be exported.
    $traceExists = ($null -ne $tracePath) -and (Test-Path -LiteralPath $tracePath)
    $capExit = $null
    if ($capProc) { try { $capExit = $capProc.ExitCode } catch { $capExit = $null } }
    $cap = Get-CaptureOutcome -CaptureRan ($null -ne $capProc) -CaptureKilled $capKilled -ExitCode $capExit -TraceExists $traceExists
    if ($capProc -and $cap.ok) {
        $cpuOut = & $csvExportExe $tracePath
        $cpuExportCode = $LASTEXITCODE
        if ($cpuExportCode -eq 0) {
            $cpuOut | Set-Content -LiteralPath $cpuCsvPath -Encoding UTF8
        } elseif (Test-Path -LiteralPath $cpuCsvPath) {
            Remove-Item -LiteralPath $cpuCsvPath -Force
        }
        $gpuOut = & $csvExportExe -g $tracePath
        $gpuExportCode = $LASTEXITCODE
        if ($gpuExportCode -eq 0) {
            $gpuOut | Set-Content -LiteralPath $gpuCsvPath -Encoding UTF8
        } elseif (Test-Path -LiteralPath $gpuCsvPath) {
            Remove-Item -LiteralPath $gpuCsvPath -Force
        }
        Info "tracy-csvexport -> $cpuCsvPath (code $cpuExportCode), $gpuCsvPath (code $gpuExportCode)"
    } elseif ($capProc) {
        Write-Host "  WARNING: tracy capture failed ($($cap.reason)) - skipping tracy-csvexport; the trace is not exported or recorded"
    }

    # frame + summary CSVs of this run (created after launch)
    $summary = Get-ChildItem -LiteralPath $logsDir -Filter "pip_bench_${Tag}_*_summary.csv" -File |
        Where-Object { $_.LastWriteTime -ge $launchTime } |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if (-not $summary) {
        $xrayLog = Get-OgsrLatestLog -LogsDir $logsDir
        $hint = if ($xrayLog) { "Newest game log: $($xrayLog.FullName)" } else { "No game log found in $logsDir" }
        throw "No pip_bench_${Tag}_*_summary.csv in $logsDir created after launch - the bench did not run. $hint"
    }
    $frameCsv = $summary.FullName -replace '_summary\.csv$', '.csv'
    Info "Summary: $($summary.FullName)"

    # screenshots created during this run, paired to the engine's screenshot request lines in the
    # game log (nearest timestamp within 5 s, last attempt per segment); without request lines a
    # plain file list is kept and compare pairs by order
    $shotsInfo = Get-BenchScreenshots -LogsDir $logsDir -ScreensDir $screensDir -ShotsBefore $shotsBefore -LaunchTime $launchTime
    $shots = $shotsInfo.shots
    if ($shotsInfo.mode -eq 'log') {
        Info "Screenshots paired to log requests: $($shots.Count) (last attempt per segment)"
    } else {
        Info "No [pip_bench] screenshot request lines in the game log - $($shots.Count) screenshot file(s) kept as a plain list"
    }
    if ($shotsInfo.unmatched -gt 0) { Info "  $($shotsInfo.unmatched) screenshot file(s) had no request line within 5 s and were skipped" }

    # run manifest. R11: record a tracy path only if the file exists AND the command that
    # produced it succeeded; a failed or killed capture records null plus the reason and the
    # exports stay null with reason "capture failed: ...".
    $captureExitCode = $cap.exitCode
    $traceRecorded = $null; $traceReason = 'tracy disabled (-NoTracy)'
    $cpuCsvRecorded = $null; $cpuReason = 'tracy disabled (-NoTracy)'
    $gpuCsvRecorded = $null; $gpuReason = 'tracy disabled (-NoTracy)'
    if ($capProc) {
        if ($cap.ok) {
            $traceRecorded = $tracePath
            $traceReason = $null
        } else {
            $traceReason = $cap.reason
        }
        foreach ($kind in 'cpu', 'gpu') {
            $code = if ($kind -eq 'cpu') { $cpuExportCode } else { $gpuExportCode }
            $path = if ($kind -eq 'cpu') { $cpuCsvPath } else { $gpuCsvPath }
            $recorded = $null; $reason = $null
            if (-not $cap.ok) { $reason = "capture failed: $($cap.reason)" }
            elseif ($null -eq $code) { $reason = 'export not run' }
            elseif ($code -ne 0) { $reason = "tracy-csvexport exited with code $code" }
            elseif (-not (Test-Path -LiteralPath $path)) { $reason = 'export exited 0 but wrote no file' }
            else { $recorded = $path }
            if ($kind -eq 'cpu') { $cpuCsvRecorded = $recorded; $cpuReason = $reason }
            else { $gpuCsvRecorded = $recorded; $gpuReason = $reason }
        }
    }
    # install check, part 2: "Unknown command" for a fork command in this run's game log
    $installWarnings = @()
    $freshLog = Get-OgsrLatestLog -LogsDir $logsDir -Since $launchTime
    if ($freshLog) {
        $installWarnings = @(Write-OgsrInstallLogWarnings -LogPath $freshLog.FullName -DestDir $logsDir -FileName "pip_install_warnings_${Tag}_${time}.txt")
    }
    $manifest = [pscustomobject]@{
        tag                = $Tag
        exe_variant        = $Exe
        exe_hash           = $exeHash
        save               = $Save
        launch_args        = $gameArgs
        start_time         = $launchTime.ToString('yyyy-MM-ddTHH:mm:ss')
        end_time           = (Get-Date).ToString('yyyy-MM-ddTHH:mm:ss')
        game_exit_code     = $gameExitCode
        frame_csv          = $frameCsv
        summary_csv        = $summary.FullName
        tracy_trace        = $traceRecorded
        capture_exit_code  = $captureExitCode
        tracy_trace_reason = $traceReason
        tracy_cpu_csv      = $cpuCsvRecorded
        cpu_export_code    = $cpuExportCode
        tracy_cpu_reason   = $cpuReason
        tracy_gpu_csv      = $gpuCsvRecorded
        gpu_export_code    = $gpuExportCode
        tracy_gpu_reason   = $gpuReason
        screenshots        = $shots
        ablation_cvar      = $Run.Cvar
        variant_lines      = $Run.Lines
        install_warnings   = $installWarnings
    }
    $manifestPath = Join-Path $logsDir "pip_run_${Tag}_${time}.json"
    $manifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $manifestPath -Encoding UTF8
    Info "Manifest: $manifestPath"

    $rows = Import-Csv -LiteralPath $summary.FullName
    $rows | Format-Table -AutoSize | Out-String -Width 220 | Write-Host
    $cost = $rows | Where-Object { $_.row -eq 'cost' }
    if ($cost) { Write-Host "  cost/noise: cost_ms=$($cost.mean_ms) noise_ms=$($cost.p95_ms) valid=$($cost.valid) (frames=valid off segs, discarded=valid on segs)" -ForegroundColor Green }
    if ($StrictInstall -and $installWarnings.Count) { throw "-StrictInstall: the game log reports Unknown command for $($installWarnings.Count) fork command line(s); the install belongs to another build. First: $($installWarnings[0])" }
    return $manifest
}

# --- runs --------------------------------------------------------------------------------------------------------

try {
    foreach ($r in $runs) {
        Invoke-BenchRun -Run $r | Out-Null
    }
} finally {
    if ($Ablate) { Restore-OgsrConfigBackup -State $configState }
}
