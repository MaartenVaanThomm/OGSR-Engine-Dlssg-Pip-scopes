[CmdletBinding(SupportsShouldProcess)]
param([string]$Install=$env:OGSR_TEST_INSTALL,[Parameter(Mandatory)][string]$Exe,[Parameter(Mandatory)][string]$Scenario,[Parameter(Mandatory)][ValidatePattern('^[A-Za-z0-9_.-]+$')][string]$Label,[Parameter(Mandatory)][string]$OutDir,[string]$Save,[int]$Fps=60,[int]$TimeoutSec=120,[string]$ExtraArgs='',[switch]$StrictInstall)
$ErrorActionPreference='Stop'
function Test-InstallFiles($Install,[switch]$StrictInstall) {
 $repo=Split-Path (Split-Path $PSScriptRoot); $source=Join-Path $repo 'Game/Resources_SoC_1.0006/gamedata'
 $files=@(Get-ChildItem (Join-Path $source 'shaders/r3') -File -Recurse | Where-Object { $_.Name -like '3dss*' -or $_.Name -like 'pip_*' }) + @(Get-Item (Join-Path $source 'config/pip_scopes.ltx'))
 $missing=@(); $different=@()
 foreach ($file in $files) {
  $relative=[IO.Path]::GetRelativePath($source,$file.FullName); $target=Join-Path (Join-Path $Install 'gamedata') $relative
  if (-not (Test-Path -LiteralPath $target -PathType Leaf)) { $missing+=$relative }
  elseif ((Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash -ne (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash) { $different+=$relative }
 }
 if ($missing.Count -or $different.Count) {
  $paths=@($missing | ForEach-Object { "missing: $_" }) + @($different | ForEach-Object { "different: $_" })
  $message="Install differs from checkout: $($missing.Count) missing, $($different.Count) different.`n$(($paths | Select-Object -First 10) -join "`n")`nCopy the branch's files into a separate install for this branch (docs/PR_TESTING.md rule 4)."
  if ($StrictInstall) { throw $message }; Write-Warning $message
 } else { Write-Host 'Install files match the checkout.' }
}
function Write-InstallLogWarnings($LogPath,$Dest) {
 $hits=@(Get-Content -LiteralPath $LogPath | Where-Object { $_ -match 'Unknown command' -and $_ -match 'r_3dss_pip_|g_immersion_|pip_bench_|immersion_replay' })
 if ($hits.Count) { $hits | Set-Content -Encoding utf8 (Join-Path $Dest 'install_warnings.txt'); Write-Warning "The install's settings/shaders belong to another build:`n$(($hits | Select-Object -First 5) -join "`n")" }
}
if (-not $Install) { throw 'Pass -Install or set OGSR_TEST_INSTALL.' }
$Install=(Resolve-Path -LiteralPath $Install).Path; $Exe=(Resolve-Path -LiteralPath $Exe).Path; $Scenario=(Resolve-Path -LiteralPath $Scenario).Path
$bin=Join-Path $Install 'bin_x64'; $app=Join-Path $Install '_appdata_'; $dest=Join-Path $OutDir $Label
if (-not (Test-Path $bin)) { throw "Missing $bin" }
if (-not $Save) { $s=Get-ChildItem (Join-Path $app 'savedgames') -Filter '*.sav' -File | Sort-Object LastWriteTime -Descending | Select-Object -First 1; if (-not $s) { throw 'No save found; pass -Save.' }; $Save=$s.BaseName }
$gameExe=Join-Path $bin 'xrEngine_immersion.exe'; $scenarioName=Split-Path $Scenario -Leaf; $scenarioDest=Join-Path $app "immersion_replay\$scenarioName"
$gameArgs="-nodlssg $ExtraArgs -immersion_replay immersion_replay\$scenarioName -start server($Save/single/alife/load) client(localhost)"
Write-Host "Copy $Exe -> $gameExe`nCopy $Scenario -> $scenarioDest`nLaunch: $gameExe $gameArgs`nCapture: ffmpeg ddagrab client rectangle at $Fps fps, h264_nvenc cq 23 -> $dest\video.mp4"
Test-InstallFiles $Install -StrictInstall:$StrictInstall
if (-not $PSCmdlet.ShouldProcess($Install,'Launch and record replay')) { return }
if (Test-Path $dest) { throw "Output already exists: $dest" }
New-Item -ItemType Directory -Force $dest,(Split-Path $scenarioDest) | Out-Null
Copy-Item -LiteralPath $Exe -Destination $gameExe -Force
$pdb=[IO.Path]::ChangeExtension($Exe,'.pdb'); if (Test-Path $pdb) { Copy-Item $pdb (Join-Path $bin 'xrEngine_immersion.pdb') -Force }
Copy-Item -LiteralPath $Scenario -Destination $scenarioDest -Force
Add-Type -AssemblyName System.Windows.Forms
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class ImmersionWindow {
 [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left,Top,Right,Bottom; }
 [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X,Y; }
 [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
 [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
 [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}
'@
[ImmersionWindow]::SetProcessDPIAware() | Out-Null
$start=[DateTimeOffset]::Now; $game=$null
$config=Join-Path $app 'user_ogsr.ltx'; $configExisted=Test-Path -LiteralPath $config
$configBackup=Join-Path $dest 'user_ogsr.ltx.backup'
if ($configExisted) { Copy-Item -LiteralPath $config -Destination $configBackup }
$ff=$null; $log=$null; $reason='timeout'; $csvPath=$null; $rect=$null; $ffCommand=$null
try {
 $game=Start-Process $gameExe -ArgumentList $gameArgs -WorkingDirectory $bin -PassThru
 $deadline=[DateTime]::UtcNow.AddSeconds($TimeoutSec)
 $stableSince=$null; $lastRect=$null; $width=0
 while ([DateTime]::UtcNow -lt $deadline) {
  $game.Refresh(); if ($game.HasExited) { throw 'Game exited before opening a stable window.' }
  $r=[ImmersionWindow+RECT]::new(); $p=[ImmersionWindow+POINT]::new()
  if ($game.MainWindowHandle -ne 0 -and [ImmersionWindow]::GetClientRect($game.MainWindowHandle,[ref]$r) -and [ImmersionWindow]::ClientToScreen($game.MainWindowHandle,[ref]$p) -and ($r.Right-$r.Left) -ge 1024) {
   $current="$($game.MainWindowHandle),$($p.X),$($p.Y),$($r.Right-$r.Left),$($r.Bottom-$r.Top)"
   if ($current -ne $lastRect) { $lastRect=$current; $stableSince=[DateTime]::UtcNow }
   elseif ([DateTime]::UtcNow - $stableSince -ge [TimeSpan]::FromSeconds(2)) { $width=$r.Right-$r.Left; $height=$r.Bottom-$r.Top; break }
  } else { $lastRect=$null; $stableSince=$null }
  Start-Sleep -Milliseconds 250
 }
 if ($width -eq 0) { throw 'Timed out waiting for a stable game window.' }
 $screens=@([Windows.Forms.Screen]::AllScreens)
 $screen=$screens | Where-Object { $_.Bounds.Contains($p.X,$p.Y) -and $_.Bounds.Contains($p.X+$width-1,$p.Y+$height-1) } | Select-Object -First 1
 if (-not $screen) { throw 'Client rectangle spans monitors or is outside the desktop.' }
 $index=[array]::IndexOf($screens,$screen); $rect=@{x=$p.X;y=$p.Y;width=$width;height=$height;output=$index;output_name=$screen.DeviceName}
 $filter="ddagrab=output_idx=${index}:framerate=${Fps}:video_size=${width}x${height}:offset_x=$($p.X-$screen.Bounds.X):offset_y=$($p.Y-$screen.Bounds.Y),hwdownload,format=bgra"
 $ffArgs=@('-y','-loglevel','warning','-f','lavfi','-i',$filter,'-c:v','h264_nvenc','-cq','23','-pix_fmt','yuv420p',(Join-Path $dest 'video.mp4'))
 $ffCommand='ffmpeg '+(($ffArgs | ForEach-Object { '"'+$_+'"' }) -join ' ')
 $psi=[Diagnostics.ProcessStartInfo]::new(); $psi.FileName='ffmpeg'; $psi.UseShellExecute=$false; $psi.RedirectStandardInput=$true; foreach ($arg in $ffArgs) { [void]$psi.ArgumentList.Add($arg) }; $ff=[Diagnostics.Process]::Start($psi)
 while ([DateTime]::UtcNow -lt $deadline) {
  $log=Get-ChildItem (Join-Path $app 'logs') -Filter 'xray_*.log' -File -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -ge $start.LocalDateTime.AddSeconds(-1) } | Sort-Object LastWriteTime -Descending | Select-Object -First 1
  if ($log) { $stream=[IO.FileStream]::new($log.FullName,'Open','Read','ReadWrite'); $reader=[IO.StreamReader]::new($stream,[Text.Encoding]::UTF8); try { $lines=$reader.ReadToEnd() -split "`n" } finally { $reader.Dispose() }; $done=$lines | Where-Object { $_ -match 'immersion_replay: done frames=\d+ csv=(.+)$' } | Select-Object -Last 1; if ($done -and $done -match 'immersion_replay: done frames=\d+ csv=(.+)$') { $csvPath=$Matches[1].Trim(); $reason='done'; break }; if ($lines -match 'immersion_replay: error ') { $reason='error'; break } }
  if ($ff.HasExited) { $reason='ffmpeg exited'; break }; $game.Refresh(); if ($game.HasExited) { $reason='game exited'; break }; Start-Sleep -Milliseconds 100
 }
} finally {
 try {
  if ($game) { if ($reason -eq 'done') { [void]$game.WaitForExit(10000) }; $game.Refresh(); if (-not $game.HasExited) { $game.Kill(); $game.WaitForExit() } }
 } finally {
  try { if ($ff -and -not $ff.HasExited) { try { $ff.StandardInput.WriteLine('q') } catch {}; if (-not $ff.WaitForExit(10000)) { $ff.Kill(); $ff.WaitForExit() } } }
  finally { if ($configExisted) { Copy-Item -LiteralPath $configBackup -Destination $config -Force; Remove-Item -LiteralPath $configBackup } elseif (Test-Path -LiteralPath $config) { Remove-Item -LiteralPath $config -Force } }
 }
 if ($log) { Copy-Item -LiteralPath $log.FullName -Destination (Join-Path $dest 'game.log') -Force; Write-InstallLogWarnings (Join-Path $dest 'game.log') $dest }; if ($csvPath -and (Test-Path -LiteralPath $csvPath)) { Copy-Item -LiteralPath $csvPath -Destination $dest -Force }
 @{label=$Label;exe=$Exe;exe_sha256=(Get-FileHash -LiteralPath $Exe -Algorithm SHA256).Hash;scenario=$Scenario;start_time=$start.ToString('o');exit_reason=$reason;window_rect=$rect;ffmpeg_command=$ffCommand} | ConvertTo-Json -Depth 5 | Set-Content -Encoding utf8 (Join-Path $dest 'meta.json')
}
if ($reason -ne 'done' -or -not $csvPath -or -not (Test-Path -LiteralPath $csvPath)) { throw "Replay did not produce a CSV: $reason" }
