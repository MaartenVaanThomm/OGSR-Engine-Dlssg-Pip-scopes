<#
.SYNOPSIS
  Runs one ImmersionReplay scenario against a test install and records it (ffmpeg) into <OutDir>\<Label>.

.DESCRIPTION
  Copies -Exe into the install as xrEngine_immersion.exe (+ .pdb), copies the scenario, launches the
  game with -immersion_replay, records the client window, and collects the replay CSV and game log.
  A scenario whose leading cmd lines run "pip_bench replay" also produces <csv base>.bench.csv beside
  the replay CSV; it is required then (a missing or older-than-this-run file fails the run) and is
  copied next to the replay CSV in the run folder.

  The install check compares the install's shaders/pip_scopes.ltx with the checkout (-RepoRoot, default
  this script's own) and scans the game log for "Unknown command" lines naming a fork command. Both
  warn, or fail with -StrictInstall (after cleanup). -WhatIf prints the plan and the install check,
  then changes nothing. Shared helpers: tools\common\OgsrTestLaunch.psm1.
#>
[CmdletBinding(SupportsShouldProcess)]
param(
    [string]$Install = $env:OGSR_TEST_INSTALL,
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][string]$Scenario,
    [Parameter(Mandatory)][ValidatePattern('^[A-Za-z0-9_.-]+$')][string]$Label,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Save,
    [int]$Fps = 60,
    [ValidateRange(1,51)][int]$CaptureQuality = 23,
    [int]$TimeoutSec = 120,
    [string]$ExtraArgs = '',
    [ValidateSet('ddagrab','gdigrab')][string]$CaptureBackend = 'ddagrab',
    # Checkout the install must match (default: the checkout this script lives in).
    [string]$RepoRoot = '',
    [switch]$ScopeInventory,
    [switch]$DeferInventoryAnalysis,
    [switch]$TimingOnly,
    [ValidateSet('Keep','Off','On')][string]$OptimizationMode = 'Keep',
    [switch]$StrictInstall
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '..\common\OgsrTestLaunch.psm1') -Force

# Map GDI monitor device name (\\.\DISPLAYn) to ddagrab's DXGI output index on adapter 0.
# WinForms Screen.AllScreens order differs from IDXGIAdapter::EnumOutputs order (e.g. primary DISPLAY2 can be output 0).
if (-not ('OgsrDdaOutputMap' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class OgsrDdaOutputMap {
    [DllImport("dxgi.dll")] static extern int CreateDXGIFactory1(ref Guid riid, out IntPtr factory);
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int EnumAdapters1Del(IntPtr self, uint index, out IntPtr adapter);
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int EnumOutputsDel(IntPtr self, uint index, out IntPtr output);
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate void GetDescDel(IntPtr self, out OutputDesc desc);
    [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate uint ReleaseDel(IntPtr self);
    [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Unicode)] public struct OutputDesc {
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst=32)] public string DeviceName;
        public int Left, Top, Right, Bottom;
        public int AttachedToDesktop;
        public int Rotation;
        public IntPtr Monitor;
    }
    static T V<T>(IntPtr obj, int slot) {
        IntPtr vt = Marshal.ReadIntPtr(obj);
        IntPtr fn = Marshal.ReadIntPtr(vt, slot * IntPtr.Size);
        return (T)(object)Marshal.GetDelegateForFunctionPointer(fn, typeof(T));
    }
    public static int FindOutput(string deviceName) {
        Guid iid = new Guid("770aae78-f26f-4dba-a829-253c83d1b387"); // IDXGIFactory1
        IntPtr fac;
        if (CreateDXGIFactory1(ref iid, out fac) != 0) return -1;
        var enumAd = V<EnumAdapters1Del>(fac, 12);
        IntPtr ad; int found = -1;
        if (enumAd(fac, 0, out ad) == 0) {
            var enumOut = V<EnumOutputsDel>(ad, 7);
            for (uint oi = 0; oi < 16; oi++) {
                IntPtr outp;
                if (enumOut(ad, oi, out outp) != 0) break;
                OutputDesc d; V<GetDescDel>(outp, 7)(outp, out d);
                if (string.Equals(d.DeviceName, deviceName, StringComparison.OrdinalIgnoreCase)) found = (int)oi;
                V<ReleaseDel>(outp, 2)(outp);
            }
            V<ReleaseDel>(ad, 2)(ad);
        }
        V<ReleaseDel>(fac, 2)(fac);
        return found;
    }
}
'@
}
function Get-OgsrDdaOutputIndex([string]$DeviceName, [int]$FallbackIndex) {
    $ddaIndex = [OgsrDdaOutputMap]::FindOutput($DeviceName)
    if ($ddaIndex -ge 0) { return $ddaIndex }
    Write-Warning "DXGI output for monitor $DeviceName not found on adapter 0; falling back to screen index $FallbackIndex."
    return $FallbackIndex
}

if (-not $Install) { throw 'Pass -Install or set OGSR_TEST_INSTALL.' }
$repo = Resolve-OgsrRepoRoot -RepoRoot $RepoRoot -Default (Split-Path (Split-Path $PSScriptRoot))
$Install = (Resolve-Path -LiteralPath $Install).Path; $Exe = (Resolve-Path -LiteralPath $Exe).Path; $Scenario = (Resolve-Path -LiteralPath $Scenario).Path
$bin = Join-Path $Install 'bin_x64'; $app = Join-Path $Install '_appdata_'; $dest = Join-Path $OutDir $Label
if (-not (Test-Path $bin)) { throw "Missing $bin" }
if (-not $Save) {
    $s = Get-ChildItem (Join-Path $app 'savedgames') -Filter '*.sav' -File -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if (-not $s) { throw 'No save found; pass -Save.' }
    $Save = $s.BaseName
}
$gameExe = Join-Path $bin 'xrEngine_immersion.exe'; $scenarioName = Split-Path $Scenario -Leaf; $scenarioDest = Join-Path $app "immersion_replay\$scenarioName"
$wantsBench = Test-OgsrScenarioWantsBench -ScenarioPath $Scenario
. (Join-Path $PSScriptRoot 'ScopeProfile.ps1')
$config = Join-Path $app 'user_ogsr.ltx'
if ($TimingOnly -and -not $wantsBench) { throw 'TimingOnly requires cmd pip_bench replay' }
if ($OptimizationMode -ne 'Keep') {
    if (Select-String -LiteralPath $Scenario -Pattern '^\s*cmd\s+(cfg_load\b|r_3dss_pip_opt_)') {
        throw 'Scenario overrides staged profile settings'
    }
    $staged = Get-ScopeProfile $config $OptimizationMode
    Write-Host "Stage PiP optimizations: $OptimizationMode"
}
if ($ScopeInventory) {
    if (-not $wantsBench) { throw 'ScopeInventory requires cmd pip_bench replay' }
    $ExtraArgs = "-scope_inventory $ExtraArgs"
}
$gameArgs = New-OgsrLaunchLine -Prefix @('-nodlssg', $ExtraArgs, "-immersion_replay immersion_replay\$scenarioName") -Save $Save
Write-Host "Copy $Exe -> $gameExe`nCopy $Scenario -> $scenarioDest`nLaunch: $gameExe $gameArgs"
if ($TimingOnly) { Write-Host "Capture disabled" } else { Write-Host "Capture ($CaptureBackend): ffmpeg client rectangle at $Fps fps, h264_nvenc cq $CaptureQuality -> $dest\video.mp4" }
if ($wantsBench) { Write-Host 'Scenario runs pip_bench replay: the <csv base>.bench.csv beside the replay CSV is required and copied to the run folder.' }
[void](Test-OgsrInstallFiles -Install $Install -RepoRoot $repo -StrictInstall:$StrictInstall)
if (-not $PSCmdlet.ShouldProcess($Install, 'Launch and record replay')) { return }
if (Test-Path $dest) { throw "Output already exists: $dest" }
New-Item -ItemType Directory -Force $dest, (Split-Path $scenarioDest) | Out-Null
[void](Copy-OgsrExe -Exe $Exe -BinDir $bin -Name 'xrEngine_immersion')
Copy-Item -LiteralPath $Scenario -Destination $scenarioDest -Force

Copy-Item -LiteralPath $scenarioDest -Destination (Join-Path $dest 'scenario.imr')
$start = [DateTimeOffset]::Now; $game = $null
$savePath = Join-Path $app "savedgames\$Save.sav"
$saveHash = (Get-FileHash -LiteralPath $savePath).Hash
$configHash = if (Test-Path -LiteralPath $config) { (Get-FileHash -LiteralPath $config).Hash }
$configState = New-OgsrConfigBackup -Path $config -BackupPath (Join-Path $dest 'user_ogsr.ltx.backup')
$ff = $null; $log = $null; $reason = 'timeout'; $csvPath = $null; $rect = $null; $ffCommand = $null
$benchCsv = $null; $benchError = $null; $installHits = @()
try {
    if ($OptimizationMode -ne 'Keep') {
        [IO.File]::WriteAllBytes($config, [Text.Encoding]::Latin1.GetBytes($staged))
        Copy-Item -LiteralPath $config -Destination (Join-Path $dest 'staged.ltx')
    }
    $game = Start-Process $gameExe -ArgumentList $gameArgs -WorkingDirectory $bin -PassThru
    $deadline = [DateTime]::UtcNow.AddSeconds($TimeoutSec)
    if (-not $TimingOnly) {
        $w = Wait-OgsrStableWindow -Process $game -DeadlineUtc $deadline
        Add-Type -AssemblyName System.Windows.Forms
        $width = $w.Width; $height = $w.Height
        $screens = @([Windows.Forms.Screen]::AllScreens)
        $screen = $screens | Where-Object { $_.Bounds.Contains($w.X, $w.Y) -and $_.Bounds.Contains($w.X + $width - 1, $w.Y + $height - 1) } | Select-Object -First 1
        if (-not $screen) { throw 'Client rectangle spans monitors or is outside the desktop.' }
        $index = Get-OgsrDdaOutputIndex $screen.DeviceName ([array]::IndexOf($screens, $screen)); $rect = @{x = $w.X; y = $w.Y; width = $width; height = $height; output = $index; output_name = $screen.DeviceName}
        $outMp4 = Join-Path $dest 'video.mp4'
        if ($CaptureBackend -eq 'gdigrab') {
            # GDI desktop capture uses absolute virtual screen coordinates for offset_x/offset_y.
            $ffArgs = @('-y', '-loglevel', 'warning', '-f', 'gdigrab', '-framerate', "$Fps", '-video_size', "${width}x${height}", '-offset_x', "$($w.X)", '-offset_y', "$($w.Y)", '-i', 'desktop', '-c:v', 'h264_nvenc', '-cq', "$CaptureQuality", '-pix_fmt', 'yuv420p', $outMp4)
        } else {
            $filter = "ddagrab=output_idx=${index}:framerate=${Fps}:video_size=${width}x${height}:offset_x=$($w.X-$screen.Bounds.X):offset_y=$($w.Y-$screen.Bounds.Y),hwdownload,format=bgra"
            $ffArgs = @('-y', '-loglevel', 'warning', '-f', 'lavfi', '-i', $filter, '-c:v', 'h264_nvenc', '-cq', "$CaptureQuality", '-pix_fmt', 'yuv420p', $outMp4)
        }
        $ffCommand = 'ffmpeg ' + (($ffArgs | ForEach-Object { '"' + $_ + '"' }) -join ' ')
        $psi = [Diagnostics.ProcessStartInfo]::new(); $psi.FileName = 'ffmpeg'; $psi.UseShellExecute = $false; $psi.RedirectStandardInput = $true; foreach ($arg in $ffArgs) { [void]$psi.ArgumentList.Add($arg) }; $ff = [Diagnostics.Process]::Start($psi)
    }
    while ([DateTime]::UtcNow -lt $deadline) {
        $log = Get-OgsrLatestLog -LogsDir (Join-Path $app 'logs') -Filter 'xray_*.log' -Since $start.LocalDateTime
        if ($log) {
            $stream = [IO.FileStream]::new($log.FullName, 'Open', 'Read', 'ReadWrite'); $reader = [IO.StreamReader]::new($stream, [Text.Encoding]::UTF8)
            try { $lines = $reader.ReadToEnd() -split "`n" } finally { $reader.Dispose() }
            $done = $lines | Where-Object { $_ -match 'immersion_replay: done frames=\d+ csv=(.+)$' } | Select-Object -Last 1
            if ($done -and $done -match 'immersion_replay: done frames=\d+ csv=(.+)$') { $csvPath = $Matches[1].Trim(); $reason = 'done'; break }
            if ($lines -match 'immersion_replay: error ') { $reason = 'error'; break }
        }
        if ($ff -and $ff.HasExited) { $reason = 'ffmpeg exited'; break }
        $game.Refresh(); if ($game.HasExited) { $reason = 'game exited'; break }
        Start-Sleep -Milliseconds 100
    }
} finally {
    try {
        if ($game) { if ($reason -eq 'done') { [void]$game.WaitForExit(10000) }; Stop-OgsrProcess -Process $game -WaitMs ([int]::MaxValue) }
    } finally {
        try { if ($ff -and -not $ff.HasExited) { try { $ff.StandardInput.WriteLine('q') } catch {}; if (-not $ff.WaitForExit(10000)) { $ff.Kill(); $ff.WaitForExit() } } }
        finally {
            try {
                if ($OptimizationMode -ne 'Keep' -and (Test-Path -LiteralPath $config)) {
                    Copy-Item -LiteralPath $config -Destination (Join-Path $dest 'exit.ltx')
                }
            } finally { Restore-OgsrConfigBackup -State $configState }
            $restored = if (Test-Path -LiteralPath $config) { (Get-FileHash -LiteralPath $config).Hash }
            if ($restored -ne $configHash) { throw "Profile restoration failed: $config" }
            if ((Get-FileHash -LiteralPath $savePath).Hash -ne $saveHash) { throw "Save changed: $savePath" }
        }
    }
    if ($log) {
        Copy-Item -LiteralPath $log.FullName -Destination (Join-Path $dest 'game.log') -Force
        $installHits = @(Write-OgsrInstallLogWarnings -LogPath (Join-Path $dest 'game.log') -DestDir $dest)
    }
    if ($csvPath -and (Test-Path -LiteralPath $csvPath)) {
        Copy-Item -LiteralPath $csvPath -Destination $dest -Force
        if ($wantsBench) {
            try { $benchCsv = Get-OgsrBenchCsv -ReplayCsv $csvPath -Since $start.LocalDateTime; Copy-Item -LiteralPath $benchCsv -Destination $dest -Force }
            catch { $benchError = $_.Exception.Message }
        }
    }
    @{timing_only = $TimingOnly.IsPresent; optimization_mode = $OptimizationMode; save_sha256 = $saveHash; profile_sha256 = $configHash; scenario_sha256 = (Get-FileHash -LiteralPath $scenarioDest).Hash; label = $Label; exe = $Exe; exe_sha256 = (Get-FileHash -LiteralPath $Exe -Algorithm SHA256).Hash; scenario = $Scenario; start_time = $start.ToString('o'); exit_reason = $reason; window_rect = $rect; ffmpeg_command = $ffCommand; repo_root = $repo; bench_csv = $benchCsv; install_warnings = $installHits} | ConvertTo-Json -Depth 5 | Set-Content -Encoding utf8 (Join-Path $dest 'meta.json')
}
if ($StrictInstall -and $installHits.Count) { throw "-StrictInstall: the game log reports Unknown command for $($installHits.Count) fork command line(s); the install belongs to another build. First: $($installHits[0])" }
if ($reason -ne 'done' -or -not $csvPath -or -not (Test-Path -LiteralPath $csvPath)) { throw "Replay did not produce a CSV: $reason" }
if ($benchError) { throw $benchError }

if ($OptimizationMode -ne 'Keep') {
    $expected = @($staged -split '\r?\n' -match '^r_3dss_pip_opt_')
    $actual = @(Get-Content -LiteralPath (Join-Path $dest 'exit.ltx') -Encoding Latin1 |
        Where-Object { $_ -match '^\s*r_3dss_pip_opt_' } | ForEach-Object { $_.Trim() -replace '\s+', ' ' })
    if (Compare-Object $expected $actual) { throw 'Exit profile does not match staged optimization settings' }
}

if ($ScopeInventory) {
    $inventory = [IO.Path]::ChangeExtension($csvPath, '.inventory')
    Copy-Item -LiteralPath $inventory -Destination (Join-Path $dest 'resolved.inventory')
    if ($DeferInventoryAnalysis) { return }
    & python -I (Join-Path $PSScriptRoot 'scope_inventory.py') $dest
    if ($LASTEXITCODE -ne 0) { throw "Scope inventory validation failed: $dest" }
}
