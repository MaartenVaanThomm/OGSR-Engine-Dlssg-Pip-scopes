<#
.SYNOPSIS
  Shared helpers for the scripts that launch the game against a test install
  (tools/run_scope_bench.ps1, tools/immersion_test/run_replay.ps1).

.DESCRIPTION
  Exe + pdb deploy, the "-start server(<save>/single/alife/load) client(localhost)" launch line,
  the stable-window wait, the newest fresh log, the install check (gamedata vs the branch under
  test, "Unknown command" lines in the log), the user_ogsr.ltx backup/restore and the kill in
  finally. Nothing here starts the game; the callers do that.

  Exported functions: Resolve-OgsrRepoRoot, Get-OgsrBranchInstallFiles, Test-OgsrInstallFiles,
  Find-OgsrUnknownCommandLines, Write-OgsrInstallLogWarnings, Copy-OgsrExe, New-OgsrLaunchLine,
  Wait-OgsrStableWindow, Get-OgsrLatestLog, New-OgsrConfigBackup, Restore-OgsrConfigBackup,
  Stop-OgsrProcess.
#>

# Relative to the repo root: where the branch's game resources live.
$script:GamedataRel = 'Game/Resources_SoC_1.0006/gamedata'

# Commands this fork registers. An "Unknown command" log line naming one of these means the
# install's settings or shaders belong to another build than the exe.
$script:ForkCommandPattern = 'r_3dss_pip_|g_immersion_|pip_bench_|immersion_replay'

if (-not ('OgsrTestWindow' -as [type])) {
    Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class OgsrTestWindow {
 [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left,Top,Right,Bottom; }
 [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X,Y; }
 [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
 [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
 [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}
'@
}

# --- repo / install check ------------------------------------------------------------------------------------------

# The checkout the install is compared against. Default: the checkout the calling script lives in.
# -RepoRoot lets one script (from one checkout) check an install against another build's checkout.
function Resolve-OgsrRepoRoot {
    [CmdletBinding()]
    param([string]$RepoRoot, [Parameter(Mandatory)][string]$Default)
    $candidate = if ($RepoRoot) { $RepoRoot } else { $Default }
    if (-not (Test-Path -LiteralPath $candidate -PathType Container)) { throw "Repo root not found: $candidate" }
    $resolved = (Resolve-Path -LiteralPath $candidate).Path
    $gamedata = Join-Path $resolved $script:GamedataRel
    if (-not (Test-Path -LiteralPath $gamedata -PathType Container)) {
        throw "Not an OGSR checkout (missing $script:GamedataRel): $resolved"
    }
    return $resolved
}

# The files an install must carry for the branch under test: shaders/r3/3dss* and pip_* plus config/pip_scopes.ltx.
function Get-OgsrBranchInstallFiles {
    [CmdletBinding()]
    param([Parameter(Mandatory)][string]$RepoRoot)
    $source = Join-Path $RepoRoot $script:GamedataRel
    $shaderDir = Join-Path $source 'shaders/r3'
    $cfg = Join-Path $source 'config/pip_scopes.ltx'
    if (-not (Test-Path -LiteralPath $shaderDir -PathType Container)) { throw "Missing $shaderDir" }
    if (-not (Test-Path -LiteralPath $cfg -PathType Leaf)) { throw "Missing $cfg" }
    $files = @(Get-ChildItem -LiteralPath $shaderDir -File -Recurse | Where-Object { $_.Name -like '3dss*' -or $_.Name -like 'pip_*' }) + @(Get-Item -LiteralPath $cfg)
    return @($files | ForEach-Object {
        [pscustomobject]@{ Relative = [IO.Path]::GetRelativePath($source, $_.FullName); Source = $_.FullName }
    })
}

# Compares the install's gamedata with the checkout. Returns { Match; Missing; Different; Message }.
# Mismatch: warning, or a throw with -StrictInstall.
function Test-OgsrInstallFiles {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][string]$Install,
        [Parameter(Mandatory)][string]$RepoRoot,
        [switch]$StrictInstall
    )
    $missing = @(); $different = @()
    foreach ($f in (Get-OgsrBranchInstallFiles -RepoRoot $RepoRoot)) {
        $target = Join-Path (Join-Path $Install 'gamedata') $f.Relative
        if (-not (Test-Path -LiteralPath $target -PathType Leaf)) { $missing += $f.Relative }
        elseif ((Get-FileHash -LiteralPath $f.Source -Algorithm SHA256).Hash -ne (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash) { $different += $f.Relative }
    }
    $result = [pscustomobject]@{ Match = ($missing.Count -eq 0 -and $different.Count -eq 0); Missing = $missing; Different = $different; Message = $null }
    if ($result.Match) {
        Write-Host 'Install files match the checkout.'
        return $result
    }
    $paths = @($missing | ForEach-Object { "missing: $_" }) + @($different | ForEach-Object { "different: $_" })
    $result.Message = "Install differs from checkout ${RepoRoot}: $($missing.Count) missing, $($different.Count) different.`n$(($paths | Select-Object -First 10) -join "`n")`nCopy the branch's files into a separate install for this branch (docs/PR_TESTING.md rule 4)."
    if ($StrictInstall) { throw $result.Message }
    Write-Warning $result.Message
    return $result
}

# "Unknown command" lines naming a fork command (r_3dss_pip_*, g_immersion_*, pip_bench_*, immersion_replay).
function Find-OgsrUnknownCommandLines {
    [CmdletBinding()]
    param([Parameter(Mandatory)][string]$LogPath)
    $stream = [IO.FileStream]::new($LogPath, 'Open', 'Read', 'ReadWrite')
    try {
        $reader = [IO.StreamReader]::new($stream, [Text.Encoding]::GetEncoding(28591))
        try { $text = $reader.ReadToEnd() } finally { $reader.Dispose() }
    } finally { $stream.Dispose() }
    return @($text -split "`r?`n" | Where-Object { $_ -match 'Unknown command' -and $_ -match $script:ForkCommandPattern })
}

# Warns about (and saves to <DestDir>\<FileName>) the unknown fork commands in a game log.
# Returns the offending lines; the caller decides whether -StrictInstall turns them into a failure
# (after its own cleanup).
function Write-OgsrInstallLogWarnings {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][string]$LogPath,
        [Parameter(Mandatory)][string]$DestDir,
        [string]$FileName = 'install_warnings.txt'
    )
    $hits = @(Find-OgsrUnknownCommandLines -LogPath $LogPath)
    if ($hits.Count) {
        $hits | Set-Content -Encoding utf8 -LiteralPath (Join-Path $DestDir $FileName)
        Write-Warning "The install's settings/shaders belong to another build:`n$(($hits | Select-Object -First 5) -join "`n")"
    }
    return $hits
}

# --- deploy / launch -----------------------------------------------------------------------------------------------

# Copies <Exe> to <BinDir>\<Name>.exe and, when it exists next to the exe, its .pdb to <Name>.pdb. Returns the exe path.
function Copy-OgsrExe {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][string]$Exe,
        [Parameter(Mandatory)][string]$BinDir,
        [Parameter(Mandatory)][string]$Name
    )
    $dst = Join-Path $BinDir "$Name.exe"
    Copy-Item -LiteralPath $Exe -Destination $dst -Force
    $pdb = [IO.Path]::ChangeExtension($Exe, '.pdb')
    if (Test-Path -LiteralPath $pdb -PathType Leaf) { Copy-Item -LiteralPath $pdb -Destination (Join-Path $BinDir "$Name.pdb") -Force }
    return $dst
}

# "<prefix...> -start server(<save>/single/alife/load) client(localhost)". -start goes last: the engine
# executes everything after "-start " as the console command.
function New-OgsrLaunchLine {
    [CmdletBinding()]
    param([string[]]$Prefix = @(), [Parameter(Mandatory)][string]$Save)
    $parts = @($Prefix | Where-Object { $_ -and $_.Trim() } | ForEach-Object { $_.Trim() })
    $parts += "-start server($Save/single/alife/load) client(localhost)"
    return ($parts -join ' ')
}

# Client rectangle of a process's main window in screen coordinates, or $null.
function Get-OgsrWindowRect {
    param([Parameter(Mandatory)]$Process)
    $handle = $Process.MainWindowHandle
    if ($handle -eq 0) { return $null }
    $r = [OgsrTestWindow+RECT]::new(); $p = [OgsrTestWindow+POINT]::new()
    if (-not [OgsrTestWindow]::GetClientRect($handle, [ref]$r)) { return $null }
    if (-not [OgsrTestWindow]::ClientToScreen($handle, [ref]$p)) { return $null }
    return [pscustomobject]@{ Handle = $handle; X = $p.X; Y = $p.Y; Width = ($r.Right - $r.Left); Height = ($r.Bottom - $r.Top) }
}

# Waits until the process's window keeps the same client rectangle (width >= MinWidth) for StableSec.
# Throws if the process exits first or the deadline (UTC) passes. -Probe replaces the Win32 query (tests).
function Wait-OgsrStableWindow {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)]$Process,
        [Parameter(Mandatory)][datetime]$DeadlineUtc,
        [double]$StableSec = 2,
        [int]$MinWidth = 1024,
        [int]$PollMs = 250,
        [scriptblock]$Probe
    )
    if (-not $Probe) { [void][OgsrTestWindow]::SetProcessDPIAware(); $Probe = { param($proc) Get-OgsrWindowRect -Process $proc } }
    $stableSince = $null; $last = $null
    while ([DateTime]::UtcNow -lt $DeadlineUtc) {
        $Process.Refresh()
        if ($Process.HasExited) { throw 'Game exited before opening a stable window.' }
        $rect = & $Probe $Process
        if ($rect -and $rect.Width -ge $MinWidth) {
            $key = "$($rect.Handle),$($rect.X),$($rect.Y),$($rect.Width),$($rect.Height)"
            if ($key -ne $last) { $last = $key; $stableSince = [DateTime]::UtcNow }
            elseif ([DateTime]::UtcNow - $stableSince -ge [TimeSpan]::FromSeconds($StableSec)) { return $rect }
        } else { $last = $null; $stableSince = $null }
        Start-Sleep -Milliseconds $PollMs
    }
    throw 'Timed out waiting for a stable game window.'
}

# Newest log in LogsDir written at or after Since. With -FallbackToNewest, the newest log at all when none is fresh.
function Get-OgsrLatestLog {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][string]$LogsDir,
        [datetime]$Since = [datetime]::MinValue,
        [string]$Filter = '*.log',
        [switch]$FallbackToNewest
    )
    $all = @(Get-ChildItem -LiteralPath $LogsDir -Filter $Filter -File -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending)
    $fresh = @($all | Where-Object { $_.LastWriteTime -ge $Since })
    if ($fresh.Count) { return $fresh[0] }
    if ($FallbackToNewest -and $all.Count) { return $all[0] }
    return $null
}

# --- replay scenarios -----------------------------------------------------------------------------------------------

# True if the .imr scenario's leading cmd lines (before the first command that is not fixed_dt/settle/cmd)
# run "pip_bench replay": the engine then writes <csv base>.bench.csv beside the replay CSV.
function Test-OgsrScenarioWantsBench {
    [CmdletBinding()]
    param([Parameter(Mandatory)][string]$ScenarioPath)
    foreach ($raw in [IO.File]::ReadAllLines($ScenarioPath)) {
        $line = ($raw -replace '#.*$', '').Trim()
        if (-not $line) { continue }
        if ($line -cmatch '^cmd\s+(?i:pip_bench\s+replay)$') { return $true }
        if ($line -cnotmatch '^(fixed_dt|settle|cmd)(\s|$)') { return $false }
    }
    return $false
}

# Path of the bench CSV beside a replay CSV (foo.csv -> foo.bench.csv). Throws if it is missing or older than
# Since (a leftover of an earlier run).
function Get-OgsrBenchCsv {
    [CmdletBinding()]
    param([Parameter(Mandatory)][string]$ReplayCsv, [Parameter(Mandatory)][datetime]$Since)
    $bench = [IO.Path]::ChangeExtension($ReplayCsv, '.bench.csv')
    if (-not (Test-Path -LiteralPath $bench -PathType Leaf)) { throw "Missing bench CSV beside the replay CSV: $bench" }
    $item = Get-Item -LiteralPath $bench
    if ($item.LastWriteTime -lt $Since) { throw "Stale bench CSV (written $($item.LastWriteTime), before this run started $Since): $bench" }
    return $item.FullName
}

# --- config backup / cleanup ---------------------------------------------------------------------------------------

# Remembers a config file (existed or not). With -BackupPath the bytes are also copied there (a crashed
# run leaves the backup on disk); without it they are kept in memory only.
function New-OgsrConfigBackup {
    [CmdletBinding()]
    param([Parameter(Mandatory)][string]$Path, [string]$BackupPath)
    $existed = Test-Path -LiteralPath $Path -PathType Leaf
    $bytes = if ($existed) { [IO.File]::ReadAllBytes($Path) } else { $null }
    if ($existed -and $BackupPath) { Copy-Item -LiteralPath $Path -Destination $BackupPath -Force }
    return [pscustomobject]@{ Path = $Path; Existed = $existed; BackupPath = $BackupPath; Bytes = $bytes }
}

# Puts the config back as it was (or deletes it if it did not exist) and removes the backup file. Safe to call twice.
function Restore-OgsrConfigBackup {
    [CmdletBinding()]
    param([Parameter(Mandatory)]$State)
    if ($State.Existed) {
        if ($State.BackupPath -and (Test-Path -LiteralPath $State.BackupPath -PathType Leaf)) {
            Copy-Item -LiteralPath $State.BackupPath -Destination $State.Path -Force
        } else {
            [IO.File]::WriteAllBytes($State.Path, $State.Bytes)
        }
    } elseif (Test-Path -LiteralPath $State.Path) {
        Remove-Item -LiteralPath $State.Path -Force
    }
    if ($State.BackupPath -and (Test-Path -LiteralPath $State.BackupPath)) { Remove-Item -LiteralPath $State.BackupPath -Force }
}

# Kills the process if it is still running.
function Stop-OgsrProcess {
    [CmdletBinding()]
    param($Process, [int]$WaitMs = 10000)
    if (-not $Process) { return }
    $Process.Refresh()
    if (-not $Process.HasExited) { $Process.Kill(); [void]$Process.WaitForExit($WaitMs) }
}

Export-ModuleMember -Function Resolve-OgsrRepoRoot, Get-OgsrBranchInstallFiles, Test-OgsrInstallFiles,
    Find-OgsrUnknownCommandLines, Write-OgsrInstallLogWarnings, Copy-OgsrExe, New-OgsrLaunchLine,
    Wait-OgsrStableWindow, Get-OgsrLatestLog, Test-OgsrScenarioWantsBench, Get-OgsrBenchCsv, New-OgsrConfigBackup, Restore-OgsrConfigBackup, Stop-OgsrProcess
