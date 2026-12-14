#Requires -Version 7.0
# Gemini 4 Hydrogen (Medium). PID, window ownership and fresh log checks adapted
# from Invoke-VulkanLoadingWindow.ps1 by GPT-6.3 Astra (Codex) and Qwen3.8-Max.
# Run synchronously inside the coordinator launcher's existing T3 test lock lease.
param(
    [Parameter(Mandatory)][Diagnostics.Process]$Game,
    [Parameter(Mandatory)][string]$Log,
    [Parameter(Mandatory)][string]$Output
)

$ErrorActionPreference = 'Stop'

if ($Game.HasExited -or $Game.ProcessName -ne 'xrEngine') {
    throw 'Expected a live xrEngine game process'
}
if (Test-Path -LiteralPath $Output) {
    throw "Refusing to overwrite previous observations: $Output"
}

if (-not ('VulkanWalkInput' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

public static class VulkanWalkInput {
    public const uint INPUT_MOUSE = 0;
    public const uint INPUT_KEYBOARD = 1;
    public const uint MOUSEEVENTF_MOVE = 0x0001;
    public const uint KEYEVENTF_KEYUP = 0x0002;
    public const uint KEYEVENTF_SCANCODE = 0x0008;
    public const uint WM_CLOSE = 0x0010;

    [StructLayout(LayoutKind.Sequential)]
    public struct MOUSEINPUT {
        public int dx;
        public int dy;
        public uint mouseData;
        public uint dwFlags;
        public uint time;
        public IntPtr dwExtraInfo;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct KEYBDINPUT {
        public ushort wVk;
        public ushort wScan;
        public uint dwFlags;
        public uint time;
        public IntPtr dwExtraInfo;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct HARDWAREINPUT {
        public uint uMsg;
        public ushort wParamL;
        public ushort wParamR;
    }

    [StructLayout(LayoutKind.Explicit)]
    public struct InputUnion {
        [FieldOffset(0)] public MOUSEINPUT mi;
        [FieldOffset(0)] public KEYBDINPUT ki;
        [FieldOffset(0)] public HARDWAREINPUT hi;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct INPUT {
        public uint type;
        public InputUnion u;
    }

    [DllImport("user32.dll")]
    public static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);

    [DllImport("user32.dll")]
    public static extern IntPtr GetForegroundWindow();

    [DllImport("user32.dll")]
    public static extern bool SetForegroundWindow(IntPtr hwnd);

    [DllImport("user32.dll")]
    public static extern void SwitchToThisWindow(IntPtr hwnd, bool fAltTab);

    [DllImport("user32.dll")]
    public static extern bool IsWindow(IntPtr hwnd);

    [DllImport("user32.dll")]
    public static extern bool IsWindowVisible(IntPtr hwnd);

    [DllImport("user32.dll")]
    public static extern bool IsIconic(IntPtr hwnd);

    [DllImport("user32.dll")]
    public static extern short GetAsyncKeyState(int vKey);

    [DllImport("user32.dll")]
    public static extern bool PostMessageW(IntPtr hwnd, uint msg, IntPtr wParam, IntPtr lParam);

    [DllImport("user32.dll", SetLastError = true)]
    public static extern uint SendInput(uint nInputs, INPUT[] pInputs, int cbSize);

    public static uint SendScanKey(ushort scanCode, bool keyUp) {
        INPUT[] inputs = new INPUT[1];
        inputs[0].type = INPUT_KEYBOARD;
        inputs[0].u.ki.wVk = 0;
        inputs[0].u.ki.wScan = scanCode;
        inputs[0].u.ki.dwFlags = KEYEVENTF_SCANCODE | (keyUp ? KEYEVENTF_KEYUP : 0u);
        inputs[0].u.ki.time = 0;
        inputs[0].u.ki.dwExtraInfo = IntPtr.Zero;
        return SendInput(1, inputs, Marshal.SizeOf(typeof(INPUT)));
    }

    public static uint SendRelativeMouse(int dx, int dy) {
        INPUT[] inputs = new INPUT[1];
        inputs[0].type = INPUT_MOUSE;
        inputs[0].u.mi.dx = dx;
        inputs[0].u.mi.dy = dy;
        inputs[0].u.mi.mouseData = 0;
        inputs[0].u.mi.dwFlags = MOUSEEVENTF_MOVE;
        inputs[0].u.mi.time = 0;
        inputs[0].u.mi.dwExtraInfo = IntPtr.Zero;
        return SendInput(1, inputs, Marshal.SizeOf(typeof(INPUT)));
    }
}
'@
}

function Read-FreshGameLog {
    if (-not (Test-Path -LiteralPath $Log)) {
        return $null
    }
    try {
        $item = Get-Item -LiteralPath $Log -ErrorAction Stop
        if ($item.LastWriteTime -lt $Game.StartTime.AddSeconds(-2)) {
            throw "Stale game log: $Log"
        }
        $share = [System.IO.FileShare]::ReadWrite -bor [System.IO.FileShare]::Delete
        $fs = [System.IO.FileStream]::new($Log, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, $share)
        try {
            $reader = [System.IO.StreamReader]::new($fs, [System.Text.Encoding]::UTF8, $true)
            try {
                return $reader.ReadToEnd()
            }
            finally {
                $reader.Dispose()
            }
        }
        finally {
            $fs.Dispose()
        }
    }
    catch [System.IO.FileNotFoundException], [System.IO.DirectoryNotFoundException], [System.Management.Automation.ItemNotFoundException] {
        return $null
    }
}

function Get-LatestVkWalkDev {
    param([string]$Text)
    if ([string]::IsNullOrEmpty($Text)) {
        return $null
    }
    $matches = [regex]::Matches($Text, '(?m)^(?:\[[^\]]+\]\s*)*VKWALK dev=(\d+)\b')
    if ($matches.Count -eq 0) {
        return $null
    }
    return [int64]$matches[$matches.Count - 1].Groups[1].Value
}

function Test-GameWindowOwner {
    param([IntPtr]$Hwnd)
    $Game.Refresh()
    if ($Game.HasExited) {
        return $false
    }
    if ($Hwnd -eq [IntPtr]::Zero -or -not [VulkanWalkInput]::IsWindow($Hwnd)) {
        return $false
    }
    [uint32]$owner = 0
    if (-not [VulkanWalkInput]::GetWindowThreadProcessId($Hwnd, [ref]$owner)) {
        return $false
    }
    return ($owner -eq [uint32]$Game.Id)
}

function Assert-GameForeground {
    param([IntPtr]$Hwnd)
    if (-not (Test-GameWindowOwner -Hwnd $Hwnd)) {
        throw 'Lost game window or process exited'
    }
    if (-not [VulkanWalkInput]::IsWindowVisible($Hwnd) -or [VulkanWalkInput]::IsIconic($Hwnd)) {
        throw 'Game window is not visible'
    }
    $fg = [VulkanWalkInput]::GetForegroundWindow()
    if ($fg -ne $Hwnd) {
        throw "Lost game foreground focus (fg=0x$($fg.ToInt64().ToString('x')), game=0x$($Hwnd.ToInt64().ToString('x')))"
    }
}

function Assert-NoPreHeldKeys {
    $guardedKeys = @(
        @{ Name = 'Shift'; VKey = 0x10 },
        @{ Name = 'LShift'; VKey = 0xA0 },
        @{ Name = 'RShift'; VKey = 0xA1 },
        @{ Name = 'Ctrl'; VKey = 0x11 },
        @{ Name = 'LCtrl'; VKey = 0xA2 },
        @{ Name = 'RCtrl'; VKey = 0xA3 },
        @{ Name = 'Alt'; VKey = 0x12 },
        @{ Name = 'LAlt'; VKey = 0xA4 },
        @{ Name = 'RAlt'; VKey = 0xA5 },
        @{ Name = 'LWin'; VKey = 0x5B },
        @{ Name = 'RWin'; VKey = 0x5C },
        @{ Name = 'W'; VKey = 0x57 },
        @{ Name = 'S'; VKey = 0x53 },
        @{ Name = 'D'; VKey = 0x44 }
    )
    $held = [System.Collections.Generic.List[string]]::new()
    foreach ($k in $guardedKeys) {
        if (([VulkanWalkInput]::GetAsyncKeyState($k.VKey) -band 0x8000) -ne 0) {
            $held.Add($k.Name)
        }
    }
    if ($held.Count -gt 0) {
        throw "Refusing to start with pre-held keys: $($held -join ', ')"
    }
}

$stopwatch = [Diagnostics.Stopwatch]::StartNew()
$window = [IntPtr]::Zero
$startDev = $null

# Wait up to 100s for fresh R5VK game ready hwnd, visible window, and ready VKWALK frame.
do {
    $Game.Refresh()
    if ($Game.HasExited) {
        throw "Game exited before walk readiness (exit=$($Game.ExitCode))"
    }
    if ($stopwatch.Elapsed.TotalSeconds -gt 100) {
        throw 'Timed out waiting 100s for R5VK game ready hwnd and VKWALK readiness'
    }
    $text = Read-FreshGameLog
    if ($null -ne $text) {
        $hwndMatch = [regex]::Match($text, '(?m)^(?:\[[^\]]+\]\s*)*R5VK game ready hwnd=([a-fA-F0-9]+) slots=')
        $walkMatch = [regex]::Match($text, '(?m)^(?:\[[^\]]+\]\s*)*VKWALK dev=(\d+) ready=1 alive=1 paused=0 precache=0 finite=1\b')
        if ($hwndMatch.Success -and $walkMatch.Success) {
            $candidate = [IntPtr]([Convert]::ToInt64($hwndMatch.Groups[1].Value, 16))
            if ((Test-GameWindowOwner -Hwnd $candidate) -and
                [VulkanWalkInput]::IsWindowVisible($candidate) -and
                -not [VulkanWalkInput]::IsIconic($candidate)) {
                $window = $candidate
                $startDev = [int64]$walkMatch.Groups[1].Value
                break
            }
        }
    }
    Start-Sleep -Milliseconds 25
} while ($true)

Assert-NoPreHeldKeys

$foregroundAttempted = $false
$focusMethod = 'none'
$timeline = [System.Collections.Generic.List[object]]::new()
$heldScanCode = $null
$success = $false
$failureReason = $null
$endDev = $startDev

function Get-CurrentDev {
    $logText = Read-FreshGameLog
    $dev = Get-LatestVkWalkDev -Text $logText
    if ($null -eq $dev) {
        return $endDev
    }
    return $dev
}

function Invoke-KeyHold {
    param(
        [string]$Name,
        [uint16]$ScanCode,
        [int]$DurationMs
    )
    $t0 = [int64]$stopwatch.ElapsedMilliseconds
    $d0 = Get-CurrentDev
    Assert-GameForeground -Hwnd $script:window
    if ([VulkanWalkInput]::SendScanKey($ScanCode, $false) -ne 1) {
        throw "SendInput keydown failed for $Name (scan=0x$($ScanCode.ToString('x2')))"
    }
    $script:heldScanCode = [uint16]$ScanCode
    $holdTimer = [Diagnostics.Stopwatch]::StartNew()
    while ($holdTimer.ElapsedMilliseconds -lt $DurationMs) {
        $remaining = $DurationMs - [int]$holdTimer.ElapsedMilliseconds
        $slice = [Math]::Min(30, [Math]::Max(1, $remaining))
        Start-Sleep -Milliseconds $slice
        Assert-GameForeground -Hwnd $script:window
    }
    Assert-GameForeground -Hwnd $script:window
    if ([VulkanWalkInput]::SendScanKey($ScanCode, $true) -ne 1) {
        throw "SendInput keyup failed for $Name (scan=0x$($ScanCode.ToString('x2')))"
    }
    $script:heldScanCode = $null
    $d1 = Get-CurrentDev
    $script:endDev = [Math]::Max($script:endDev, $d1)
    $t1 = [int64]$stopwatch.ElapsedMilliseconds
    $script:timeline.Add([ordered]@{
        name       = $Name
        kind       = 'key_hold'
        scanCode   = ('0x{0:x2}' -f $ScanCode)
        durationMs = $DurationMs
        startMs    = $t0
        endMs      = $t1
        startDev   = $d0
        endDev     = $d1
    })
}

function Invoke-CheckedPause {
    param(
        [string]$Name,
        [int]$DurationMs
    )
    $t0 = [int64]$stopwatch.ElapsedMilliseconds
    $d0 = Get-CurrentDev
    $pauseTimer = [Diagnostics.Stopwatch]::StartNew()
    while ($pauseTimer.ElapsedMilliseconds -lt $DurationMs) {
        Assert-GameForeground -Hwnd $script:window
        $remaining = $DurationMs - [int]$pauseTimer.ElapsedMilliseconds
        $slice = [Math]::Min(30, [Math]::Max(1, $remaining))
        Start-Sleep -Milliseconds $slice
    }
    Assert-GameForeground -Hwnd $script:window
    $d1 = Get-CurrentDev
    $script:endDev = [Math]::Max($script:endDev, $d1)
    $t1 = [int64]$stopwatch.ElapsedMilliseconds
    $script:timeline.Add([ordered]@{
        name       = $Name
        kind       = 'pause'
        durationMs = $DurationMs
        startMs    = $t0
        endMs      = $t1
        startDev   = $d0
        endDev     = $d1
    })
}

function Invoke-MouseTurn {
    param(
        [string]$Name,
        [int]$StepDx,
        [int]$StepDy,
        [int]$Steps,
        [int]$StepDelayMs
    )
    $t0 = [int64]$stopwatch.ElapsedMilliseconds
    $d0 = Get-CurrentDev
    for ($i = 0; $i -lt $Steps; $i++) {
        Assert-GameForeground -Hwnd $script:window
        if ([VulkanWalkInput]::SendRelativeMouse($StepDx, $StepDy) -ne 1) {
            throw "SendInput relative mouse failed at step $i"
        }
        Start-Sleep -Milliseconds $StepDelayMs
    }
    Assert-GameForeground -Hwnd $script:window
    $d1 = Get-CurrentDev
    $script:endDev = [Math]::Max($script:endDev, $d1)
    $t1 = [int64]$stopwatch.ElapsedMilliseconds
    $script:timeline.Add([ordered]@{
        name     = $Name
        kind     = 'mouse_turn'
        dx       = $StepDx * $Steps
        dy       = $StepDy * $Steps
        steps    = $Steps
        startMs  = $t0
        endMs    = $t1
        startDev = $d0
        endDev   = $d1
    })
}

try {
    # Acquire foreground before any input: SetForegroundWindow, WScript.Shell.AppActivate (PID), SwitchToThisWindow, then up to 12s manual wait.
    $fg = [VulkanWalkInput]::GetForegroundWindow()
    if ($fg -eq $window) {
        $focusMethod = 'already_foreground'
    }
    else {
        $foregroundAttempted = $true
        $null = [VulkanWalkInput]::SetForegroundWindow($window)
        $fgWait = [Diagnostics.Stopwatch]::StartNew()
        do {
            if ([VulkanWalkInput]::GetForegroundWindow() -eq $window) {
                $focusMethod = 'SetForegroundWindow'
                break
            }
            if ($fgWait.Elapsed.TotalMilliseconds -gt 1000) {
                break
            }
            Start-Sleep -Milliseconds 20
        } while ($true)

        if ([VulkanWalkInput]::GetForegroundWindow() -ne $window) {
            if (-not (Test-GameWindowOwner -Hwnd $window) -or
                -not [VulkanWalkInput]::IsWindowVisible($window) -or
                [VulkanWalkInput]::IsIconic($window)) {
                throw 'Game window is no longer owned or visible before AppActivate focus attempt'
            }
            $wshell = $null
            try {
                $wshell = New-Object -ComObject WScript.Shell
                $null = $wshell.AppActivate([int]$Game.Id)
            }
            catch {
                Write-Warning ("WScript.Shell.AppActivate failed: " + $_.Exception.Message)
            }
            finally {
                if ($null -ne $wshell) {
                    $null = [Runtime.InteropServices.Marshal]::ReleaseComObject($wshell)
                }
            }
            $appActivateWait = [Diagnostics.Stopwatch]::StartNew()
            do {
                if ([VulkanWalkInput]::GetForegroundWindow() -eq $window) {
                    $focusMethod = 'WScript.Shell.AppActivate'
                    break
                }
                if ($appActivateWait.Elapsed.TotalMilliseconds -gt 1000) {
                    break
                }
                Start-Sleep -Milliseconds 20
            } while ($true)
        }

        if ([VulkanWalkInput]::GetForegroundWindow() -ne $window) {
            if (-not (Test-GameWindowOwner -Hwnd $window) -or
                -not [VulkanWalkInput]::IsWindowVisible($window) -or
                [VulkanWalkInput]::IsIconic($window)) {
                throw 'Game window is no longer owned or visible before SwitchToThisWindow focus attempt'
            }
            [VulkanWalkInput]::SwitchToThisWindow($window, $true)
            $switchWait = [Diagnostics.Stopwatch]::StartNew()
            do {
                if ([VulkanWalkInput]::GetForegroundWindow() -eq $window) {
                    $focusMethod = 'SwitchToThisWindow'
                    break
                }
                if ($switchWait.Elapsed.TotalMilliseconds -gt 1000) {
                    break
                }
                Start-Sleep -Milliseconds 20
            } while ($true)
        }

        if ([VulkanWalkInput]::GetForegroundWindow() -ne $window) {
            Write-Warning ("Game window 0x{0:x} is still not foreground; waiting up to 12s for manual focus..." -f $window.ToInt64())
            $manualWait = [Diagnostics.Stopwatch]::StartNew()
            do {
                if (-not (Test-GameWindowOwner -Hwnd $window) -or
                    -not [VulkanWalkInput]::IsWindowVisible($window) -or
                    [VulkanWalkInput]::IsIconic($window)) {
                    throw 'Lost game window or visibility while waiting for manual focus'
                }
                if ([VulkanWalkInput]::GetForegroundWindow() -eq $window) {
                    $focusMethod = 'manual'
                    break
                }
                if ($manualWait.Elapsed.TotalSeconds -gt 12) {
                    break
                }
                Start-Sleep -Milliseconds 50
            } while ($true)

            if ([VulkanWalkInput]::GetForegroundWindow() -ne $window) {
                $fgNow = [VulkanWalkInput]::GetForegroundWindow()
                if (Test-GameWindowOwner -Hwnd $window) {
                    $null = [VulkanWalkInput]::PostMessageW($window, [VulkanWalkInput]::WM_CLOSE, [IntPtr]::Zero, [IntPtr]::Zero)
                }
                throw "Denied foreground acquisition after SetForegroundWindow, WScript.Shell.AppActivate, SwitchToThisWindow, and 12s manual wait (fg=0x$($fgNow.ToInt64().ToString('x')), game=0x$($window.ToInt64().ToString('x')))"
            }
        }
    }

    Assert-GameForeground -Hwnd $window
    Assert-NoPreHeldKeys

    # Hardware scan codes: S=0x1F, W=0x11, D=0x20.
    Invoke-KeyHold -Name 'hold_s' -ScanCode 0x1F -DurationMs 1800
    Invoke-CheckedPause -Name 'pause_1' -DurationMs 250
    Invoke-KeyHold -Name 'hold_w' -ScanCode 0x11 -DurationMs 1000
    Invoke-CheckedPause -Name 'pause_2' -DurationMs 250
    Invoke-MouseTurn -Name 'mouse_turn' -StepDx 12 -StepDy 0 -Steps 10 -StepDelayMs 20
    Invoke-CheckedPause -Name 'pause_3' -DurationMs 150
    Invoke-KeyHold -Name 'hold_d' -ScanCode 0x20 -DurationMs 600
    Invoke-CheckedPause -Name 'rest' -DurationMs 300

    # Confirm VKWALK dev advancement (bounded wait up to 2s for log flush).
    $devWait = [Diagnostics.Stopwatch]::StartNew()
    do {
        $endDev = Get-CurrentDev
        if ($endDev -gt $startDev) {
            break
        }
        if ($devWait.Elapsed.TotalMilliseconds -gt 2000) {
            throw "VKWALK dev did not advance (startDev=$startDev, endDev=$endDev)"
        }
        Start-Sleep -Milliseconds 25
    } while ($true)

    if (-not (Test-GameWindowOwner -Hwnd $window)) {
        throw 'Lost verified game window before WM_CLOSE'
    }
    $closeStartMs = [int64]$stopwatch.ElapsedMilliseconds
    if (-not [VulkanWalkInput]::PostMessageW($window, [VulkanWalkInput]::WM_CLOSE, [IntPtr]::Zero, [IntPtr]::Zero)) {
        throw 'WM_CLOSE PostMessageW failed'
    }
    $timeline.Add([ordered]@{
        name     = 'wm_close'
        kind     = 'close'
        startMs  = $closeStartMs
        endMs    = [int64]$stopwatch.ElapsedMilliseconds
        startDev = $endDev
        endDev   = $endDev
    })
    $success = $true
}
catch {
    $failureReason = $_.Exception.Message
    throw
}
finally {
    if ($null -ne $heldScanCode) {
        $scanToRelease = [uint16]$heldScanCode
        $maxReleaseAttempts = 3
        $released = $false
        for ($attempt = 1; $attempt -le $maxReleaseAttempts; $attempt++) {
            if ([VulkanWalkInput]::SendScanKey($scanToRelease, $true) -eq 1) {
                $released = $true
                break
            }
            if ($attempt -lt $maxReleaseAttempts) {
                Start-Sleep -Milliseconds 10
            }
        }
        $heldScanCode = $null
        if (-not $released) {
            $releaseErr = "Failed to release held key (scan=0x$($scanToRelease.ToString('x2'))) after $maxReleaseAttempts attempts"
            $success = $false
            if ([string]::IsNullOrEmpty($failureReason)) {
                $failureReason = $releaseErr
            }
            else {
                $failureReason = "$failureReason; $releaseErr"
            }
            Write-Warning $releaseErr
        }
    }
    $receipt = [ordered]@{
        schema              = 'vk_walk_input_v1'
        time                = [DateTime]::Now.ToString('O')
        pid                 = $Game.Id
        hwnd                = ('0x{0:x}' -f $window.ToInt64())
        foregroundAttempted = $foregroundAttempted
        focusMethod         = $focusMethod
        success             = $success
        error               = $failureReason
        startDev            = $startDev
        endDev              = $endDev
        devAdvanced         = if ($null -ne $startDev -and $null -ne $endDev) { $endDev - $startDev } else { 0 }
        timeline            = @($timeline)
    }
    if (-not (Test-Path -LiteralPath $Output)) {
        $receipt | ConvertTo-Json -Depth 6 | Out-File -LiteralPath $Output -NoClobber -Encoding utf8NoBOM
    }
}
