#Requires -Version 7.0
# GPT-6.3 Astra (Codex). PID and freshness checks adapted from Qwen3.8-Max and
# GPT-6.3 Astra's DX12 Invoke-WindowProbe.ps1 at ef9cba822. Run inside the
# launching process's existing T3 lease, through exit and restoration.
param([Parameter(Mandatory)][Diagnostics.Process]$Game,
      [Parameter(Mandatory)][string]$Log,
      [Parameter(Mandatory)][ValidateSet('resize','close')][string]$Action,
      [Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
if ($Game.HasExited -or $Game.ProcessName -ne 'xrEngine') { throw 'Expected a live game process' }
if (Test-Path -LiteralPath $Output) { throw 'Refusing to overwrite previous observations' }
if (-not ('VulkanLoadingWindow' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class VulkanLoadingWindow {
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left,Top,Right,Bottom; }
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hwnd,out uint pid);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hwnd,out Rect rect);
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr hwnd,out Rect rect);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hwnd,IntPtr after,int x,int y,int width,int height,uint flags);
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr hwnd,uint msg,IntPtr w,IntPtr l);
}
'@
}
function Read-GameClient {
    $Game.Refresh()
    [uint32]$owner=0
    if ($Game.HasExited -or ![VulkanLoadingWindow]::GetWindowThreadProcessId($window,[ref]$owner) -or $owner -ne $Game.Id) {
        throw 'Lost game window'
    }
    $client=[VulkanLoadingWindow+Rect]::new()
    if (![VulkanLoadingWindow]::GetClientRect($window,[ref]$client)) { throw 'GetClientRect failed' }
    return $client
}
$timer=[Diagnostics.Stopwatch]::StartNew()
do {
    if ($Game.HasExited -or $timer.Elapsed.TotalSeconds -gt 40) { throw 'No first UI present' }
    if (Test-Path -LiteralPath $Log) {
        if ((Get-Item -LiteralPath $Log).LastWriteTime -lt $Game.StartTime.AddSeconds(-2)) { throw 'Stale game log' }
        $text=[string]::Join('',[string[]]@(Get-Content -LiteralPath $Log -Raw))
        $identity=[regex]::Match($text,'(?m)^(?:\[[^\]]+\]\s*)*R5VK game ready hwnd=([a-fA-F0-9]+) slots=')
        if ($text -match '(?m)^(?:\[[^\]]+\]\s*)*R5VK game first UI present batches=[1-9]' -and $identity.Success) {
            $window=[IntPtr]([Convert]::ToInt64($identity.Groups[1].Value,16))
            break
        }
    }
    Start-Sleep -Milliseconds 15
} while ($true)
$before=Read-GameClient
$result=[ordered]@{action=$Action; initial=@($before.Right,$before.Bottom); time=[DateTime]::Now.ToString('O')}
if ($Action -eq 'close') {
    if (![VulkanLoadingWindow]::PostMessageW($window,0x10,0,0)) { throw 'WM_CLOSE failed' }
} else {
    $outer=[VulkanLoadingWindow+Rect]::new()
    if (![VulkanLoadingWindow]::GetWindowRect($window,[ref]$outer)) { throw 'GetWindowRect failed' }
    $width=($outer.Right-$outer.Left)-$before.Right+1280
    $height=($outer.Bottom-$outer.Top)-$before.Bottom+720
    $null=Read-GameClient
    # ASYNCWINDOWPOS | NOACTIVATE | NOZORDER | NOMOVE
    if (![VulkanLoadingWindow]::SetWindowPos($window,0,0,0,$width,$height,0x4016)) { throw 'SetWindowPos failed' }
    do {
        $after=Read-GameClient
        if ($after.Right -eq 1280 -and $after.Bottom -eq 720) { break }
        if ($timer.Elapsed.TotalSeconds -gt 45) { throw 'No 1280x720 client area' }
        Start-Sleep -Milliseconds 10
    } while ($true)
    $result.final=@($after.Right,$after.Bottom)
}
$result | ConvertTo-Json | Out-File -LiteralPath $Output -NoClobber -Encoding utf8NoBOM
