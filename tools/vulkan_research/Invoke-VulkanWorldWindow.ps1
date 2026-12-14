#Requires -Version 7.0
<#
.SYNOPSIS
    Bounded live-world resize, minimize/suspend, restore/resume, and 1440p
    recovery probe for an already-running Vulkan xrEngine process.

.DESCRIPTION
    Gemini 4 Hydrogen Medium.
    Updated by Gemini 4 Hydrogen Medium (shared logState.pending and EOF suspended marker).
    PID, window ownership, and fresh-log checks adapted from
    Invoke-VulkanLoadingWindow.ps1 (GPT-6.3 Astra (Codex)) and
    Invoke-WindowProbe.ps1 (ef9cba822, Qwen3.8-Max and GPT-6.3 Astra (Codex)).

    Must be invoked synchronously inside the coordinator launcher's existing
    T3 test lock lease. Never launches, stops, or sends desktop/global input
    to any process, and never grabs foreground focus.

.PARAMETER Game
    Live xrEngine [Diagnostics.Process] launched by the lease holder.

.PARAMETER Log
    Path to the fresh game log file for this process. Polled incrementally via
    shared read (no quadratic full-file rereads).

.PARAMETER Output
    Path to the window.json receipt file. Must not exist yet.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][Diagnostics.Process]$Game,
    [Parameter(Mandatory)][string]$Log,
    [Parameter(Mandatory)][string]$Output
)

$ErrorActionPreference = 'Stop'

if ($Game.HasExited -or $Game.ProcessName -ne 'xrEngine') {
    throw 'Expected a live xrEngine game process'
}

$logPath = $PSCmdlet.GetUnresolvedProviderPathFromPSPath($Log)
$outPath = $PSCmdlet.GetUnresolvedProviderPathFromPSPath($Output)

if (Test-Path -LiteralPath $outPath) {
    throw "Refusing to overwrite previous observations: $outPath"
}
$outDir = Split-Path -Parent $outPath
if ($outDir -and -not (Test-Path -LiteralPath $outDir -PathType Container)) {
    throw "Output directory does not exist: $outDir"
}

if (-not ('VulkanWorldWindow' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

public static class VulkanWorldWindow {
    public const int SW_SHOWNOACTIVATE = 4;
    public const int SW_SHOWMINNOACTIVE = 7;
    // SWP_ASYNCWINDOWPOS (0x4000) | SWP_NOACTIVATE (0x0010) | SWP_NOZORDER (0x0004) | SWP_NOMOVE (0x0002)
    public const uint SWP_RESIZE_NOACTIVATE = 0x4016;

    [StructLayout(LayoutKind.Sequential)]
    public struct Rect {
        public int Left, Top, Right, Bottom;
    }

    [DllImport("user32.dll")]
    public static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);

    [DllImport("user32.dll")]
    public static extern bool IsWindow(IntPtr hwnd);

    [DllImport("user32.dll")]
    public static extern bool IsWindowVisible(IntPtr hwnd);

    [DllImport("user32.dll")]
    public static extern bool IsIconic(IntPtr hwnd);

    [DllImport("user32.dll")]
    public static extern bool GetWindowRect(IntPtr hwnd, out Rect rect);

    [DllImport("user32.dll")]
    public static extern bool GetClientRect(IntPtr hwnd, out Rect rect);

    [DllImport("user32.dll")]
    public static extern bool SetWindowPos(IntPtr hwnd, IntPtr after, int x, int y, int width, int height, uint flags);

    [DllImport("user32.dll")]
    public static extern bool ShowWindowAsync(IntPtr hwnd, int cmd);
}
'@
}

$maxTotalSeconds = 110.0
$totalTimer = [Diagnostics.Stopwatch]::StartNew()

function Assert-BudgetAndGameAlive {
    param([string]$Stage)
    $Game.Refresh()
    if ($Game.HasExited) {
        throw "xrEngine process $($Game.Id) exited during $Stage (exit=$($Game.ExitCode))"
    }
    if ($totalTimer.Elapsed.TotalSeconds -gt $maxTotalSeconds) {
        throw "Timed out after ${maxTotalSeconds}s during $Stage"
    }
}

function Assert-OwnedWindow {
    param([IntPtr]$Hwnd, [string]$Stage)
    Assert-BudgetAndGameAlive -Stage $Stage
    if ($Hwnd -eq [IntPtr]::Zero -or -not [VulkanWorldWindow]::IsWindow($Hwnd)) {
        throw "Invalid game window handle during $Stage"
    }
    [uint32]$owner = 0
    if (-not [VulkanWorldWindow]::GetWindowThreadProcessId($Hwnd, [ref]$owner) -or $owner -ne [uint32]$Game.Id) {
        throw "Lost game window ownership during $Stage"
    }
}

function Assert-VisibleOwnedWindow {
    param([IntPtr]$Hwnd, [string]$Stage)
    Assert-OwnedWindow -Hwnd $Hwnd -Stage $Stage
    if (-not [VulkanWorldWindow]::IsWindowVisible($Hwnd)) {
        throw "Game window is not visible during $Stage"
    }
    if ([VulkanWorldWindow]::IsIconic($Hwnd)) {
        throw "Game window is unexpectedly iconic during $Stage"
    }
}

function Read-OwnedClientSize {
    param([IntPtr]$Hwnd, [string]$Stage)
    Assert-VisibleOwnedWindow -Hwnd $Hwnd -Stage $Stage
    $rect = [VulkanWorldWindow+Rect]::new()
    if (-not [VulkanWorldWindow]::GetClientRect($Hwnd, [ref]$rect)) {
        throw "GetClientRect failed during $Stage"
    }
    return [ordered]@{
        width  = ($rect.Right - $rect.Left)
        height = ($rect.Bottom - $rect.Top)
    }
}

function Resize-ClientNoActivate {
    param(
        [IntPtr]$Hwnd,
        [int]$TargetWidth,
        [int]$TargetHeight,
        [string]$Stage
    )
    $clientNow = Read-OwnedClientSize -Hwnd $Hwnd -Stage $Stage
    $outer = [VulkanWorldWindow+Rect]::new()
    if (-not [VulkanWorldWindow]::GetWindowRect($Hwnd, [ref]$outer)) {
        throw "GetWindowRect failed during $Stage"
    }
    $newOuterW = ($outer.Right - $outer.Left) - $clientNow.width + $TargetWidth
    $newOuterH = ($outer.Bottom - $outer.Top) - $clientNow.height + $TargetHeight
    Assert-VisibleOwnedWindow -Hwnd $Hwnd -Stage $Stage
    if (-not [VulkanWorldWindow]::SetWindowPos($Hwnd, [IntPtr]::Zero, 0, 0, $newOuterW, $newOuterH, [VulkanWorldWindow]::SWP_RESIZE_NOACTIVATE)) {
        throw "SetWindowPos failed during $Stage"
    }
}

# Incremental log state (forward-only shared read, O(N) total).
$logState = [ordered]@{
    hwnd                = [IntPtr]::Zero
    latestCordon        = $null
    pendingRecorded     = @{}
    matchedWorld        = [System.Collections.Generic.List[object]]::new()
    extentMatchedCounts = @{}
    liveTransitions     = [System.Collections.Generic.List[object]]::new()
    pending             = ''
    eofSuspendedText    = $null
    eofSuspendedPolls   = 0
}

$reReady = [regex]'^(?:\[[^\]]+\]\s*)*R5VK game ready hwnd=([a-fA-F0-9]+) slots='
$reCordon = [regex]'^(?:\[[^\]]+\]\s*)*CORDONLIVE play=(\d+) dev=(\d+)\b'
$reRecorded = [regex]'^(?:\[[^\]]+\]\s*)*R5VK world recorded generation=(\d+) extent=(\d+)x(\d+) draws=(\d+) triangles=(\d+) slot=(\d+) serial=(\d+)\b'
$rePresented = [regex]'^(?:\[[^\]]+\]\s*)*R5VK world presented generation=(\d+) serial=(\d+)\b'
$reLive = [regex]'^(?:\[[^\]]+\]\s*)*R5VK live (suspended|resumed) frame=(\d+) iconic=([01]) client=(\d+)x(\d+)\b'
$reLiveEofSuspended = [regex]'^(?:\[[^\]]+\]\s*)*R5VK live suspended frame=(\d+) iconic=1 client=(\d+)x(\d+)\r?$'

function Process-LogLine {
    param([string]$Line)
    if ([string]::IsNullOrWhiteSpace($Line)) {
        return
    }
    $m = $reReady.Match($Line)
    if ($m.Success) {
        $logState.hwnd = [IntPtr]([Convert]::ToInt64($m.Groups[1].Value, 16))
        return
    }
    $m = $reCordon.Match($Line)
    if ($m.Success) {
        $logState.latestCordon = [ordered]@{
            play = [int64]$m.Groups[1].Value
            dev  = [int64]$m.Groups[2].Value
        }
        return
    }
    $m = $reRecorded.Match($Line)
    if ($m.Success) {
        $serial = [int64]$m.Groups[7].Value
        $w = [int]$m.Groups[2].Value
        $h = [int]$m.Groups[3].Value
        $logState.pendingRecorded[$serial] = [ordered]@{
            generation = [int]$m.Groups[1].Value
            extent     = "${w}x${h}"
            width      = $w
            height     = $h
            draws      = [int]$m.Groups[4].Value
            triangles  = [int]$m.Groups[5].Value
            slot       = [int]$m.Groups[6].Value
            serial     = $serial
        }
        return
    }
    $m = $rePresented.Match($Line)
    if ($m.Success) {
        $gen = [int]$m.Groups[1].Value
        $serial = [int64]$m.Groups[2].Value
        if ($logState.pendingRecorded.ContainsKey($serial)) {
            $rec = $logState.pendingRecorded[$serial]
            $null = $logState.pendingRecorded.Remove($serial)
            if ($rec.generation -eq $gen) {
                $logState.matchedWorld.Add($rec)
                $ext = $rec.extent
                if ($logState.extentMatchedCounts.ContainsKey($ext)) {
                    $logState.extentMatchedCounts[$ext] += 1
                }
                else {
                    $logState.extentMatchedCounts[$ext] = 1
                }
            }
        }
        return
    }
    $m = $reLive.Match($Line)
    if ($m.Success) {
        $w = [int]$m.Groups[4].Value
        $h = [int]$m.Groups[5].Value
        $logState.liveTransitions.Add([ordered]@{
            state  = $m.Groups[1].Value
            frame  = [int64]$m.Groups[2].Value
            iconic = [int]$m.Groups[3].Value
            client = "${w}x${h}"
            width  = $w
            height = $h
            time   = [DateTime]::Now.ToString('O')
            ms     = [int64]$totalTimer.ElapsedMilliseconds
        })
        return
    }
}

$fs = $null
$hwnd = [IntPtr]::Zero
$minimizedByUs = $false

try {
    # 1. Wait for fresh log file.
    while ($true) {
        Assert-BudgetAndGameAlive -Stage 'log file creation'
        if (Test-Path -LiteralPath $logPath) {
            $item = Get-Item -LiteralPath $logPath -ErrorAction Stop
            if ($item.LastWriteTime -lt $Game.StartTime.AddSeconds(-2)) {
                throw "Stale game log: $logPath"
            }
            $share = [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete
            $fs = [IO.FileStream]::new($logPath, [IO.FileMode]::Open, [IO.FileAccess]::Read, $share)
            break
        }
        Start-Sleep -Milliseconds 25
    }

    $decoder = [Text.Encoding]::UTF8.GetDecoder()
    $buf = [byte[]]::new(16384)

    $isIconicOwned = {
        if ($hwnd -eq [IntPtr]::Zero -or -not [VulkanWorldWindow]::IsWindow($hwnd)) {
            return $false
        }
        [uint32]$owner = 0
        if (-not [VulkanWorldWindow]::GetWindowThreadProcessId($hwnd, [ref]$owner) -or $owner -ne [uint32]$Game.Id) {
            return $false
        }
        return [VulkanWorldWindow]::IsIconic($hwnd)
    }

    $pumpLog = {
        param([scriptblock]$IsIconicOwned)
        if ($fs.Length -lt $fs.Position) {
            $fs.Position = 0
            $logState.pending = ''
            $logState.eofSuspendedText = $null
            $logState.eofSuspendedPolls = 0
            $decoder.Reset()
            $logState.pendingRecorded.Clear()
        }
        $sawNewline = $false
        while ($true) {
            $read = $fs.Read($buf, 0, $buf.Length)
            if ($read -le 0) {
                break
            }
            $chars = [char[]]::new($decoder.GetCharCount($buf, 0, $read))
            [void]$decoder.GetChars($buf, 0, $read, $chars, 0)
            $logState.pending += [string]::new($chars)
            while (($nl = $logState.pending.IndexOf([char]"`n")) -ge 0) {
                $sawNewline = $true
                $line = $logState.pending.Substring(0, $nl).TrimEnd("`r")
                $logState.pending = $logState.pending.Substring($nl + 1)
                Process-LogLine -Line $line
            }
        }
        if ($sawNewline) {
            $logState.eofSuspendedText = $null
            $logState.eofSuspendedPolls = 0
        }
        if ($logState.pending.Length -gt 0) {
            $eofCandidate = $logState.pending.TrimEnd("`r")
            $mEof = $reLiveEofSuspended.Match($eofCandidate)
            if ($mEof.Success -and $null -ne $IsIconicOwned -and (& $IsIconicOwned)) {
                if ($logState.eofSuspendedText -eq $eofCandidate) {
                    $logState.eofSuspendedPolls += 1
                }
                else {
                    $logState.eofSuspendedText = $eofCandidate
                    $logState.eofSuspendedPolls = 1
                }
                if ($logState.eofSuspendedPolls -ge 2) {
                    $w = [int]$mEof.Groups[2].Value
                    $h = [int]$mEof.Groups[3].Value
                    $logState.liveTransitions.Add([ordered]@{
                        state  = 'suspended'
                        frame  = [int64]$mEof.Groups[1].Value
                        iconic = 1
                        client = "${w}x${h}"
                        width  = $w
                        height = $h
                        time   = [DateTime]::Now.ToString('O')
                        ms     = [int64]$totalTimer.ElapsedMilliseconds
                    })
                    $logState.pending = ''
                    $logState.eofSuspendedText = $null
                    $logState.eofSuspendedPolls = 0
                }
            }
            else {
                $logState.eofSuspendedText = $null
                $logState.eofSuspendedPolls = 0
            }
        }
        else {
            $logState.eofSuspendedText = $null
            $logState.eofSuspendedPolls = 0
        }
    }

    # 2. Wait for R5VK game ready hwnd, CORDONLIVE play>=100, several 2560x1440 world frames, and visible 2560x1440 client.
    while ($true) {
        Assert-BudgetAndGameAlive -Stage 'in-level 1440p readiness'
        & $pumpLog
        $count1440 = if ($logState.extentMatchedCounts.ContainsKey('2560x1440')) { $logState.extentMatchedCounts['2560x1440'] } else { 0 }
        if ($logState.hwnd -ne [IntPtr]::Zero -and
            $null -ne $logState.latestCordon -and
            $logState.latestCordon.play -ge 100 -and
            $count1440 -ge 3) {
            $candidate = $logState.hwnd
            if ([VulkanWorldWindow]::IsWindow($candidate) -and
                [VulkanWorldWindow]::IsWindowVisible($candidate) -and
                -not [VulkanWorldWindow]::IsIconic($candidate)) {
                [uint32]$owner = 0
                if ([VulkanWorldWindow]::GetWindowThreadProcessId($candidate, [ref]$owner) -and $owner -eq [uint32]$Game.Id) {
                    $sz = Read-OwnedClientSize -Hwnd $candidate -Stage 'initial 1440p client check'
                    if ($sz.width -eq 2560 -and $sz.height -eq 1440) {
                        $hwnd = $candidate
                        break
                    }
                }
            }
        }
        Start-Sleep -Milliseconds 25
    }

    $readyTime = [DateTime]::Now.ToString('O')
    $readyMs = [int64]$totalTimer.ElapsedMilliseconds
    $ready1440 = @($logState.matchedWorld | Where-Object { $_.extent -eq '2560x1440' })
    $readyPlay = $logState.latestCordon.play
    $readyDev = $logState.latestCordon.dev

    # 3. Resize client to 1280x720 via asynchronous SetWindowPos (SWP_NOACTIVATE).
    $preResize1Serial = $logState.matchedWorld[$logState.matchedWorld.Count - 1].serial
    $resize1StartTime = [DateTime]::Now.ToString('O')
    $resize1StartMs = [int64]$totalTimer.ElapsedMilliseconds
    Resize-ClientNoActivate -Hwnd $hwnd -TargetWidth 1280 -TargetHeight 720 -Stage 'resize to 720p'

    while ($true) {
        $sz = Read-OwnedClientSize -Hwnd $hwnd -Stage 'waiting for 1280x720 client'
        if ($sz.width -eq 1280 -and $sz.height -eq 720) {
            break
        }
        Start-Sleep -Milliseconds 15
    }
    $resize1ClientTime = [DateTime]::Now.ToString('O')
    $resize1ClientMs = [int64]$totalTimer.ElapsedMilliseconds

    $resize1Matched = @()
    while ($true) {
        Assert-VisibleOwnedWindow -Hwnd $hwnd -Stage 'waiting for 1280x720 world render'
        & $pumpLog
        $resize1Matched = @($logState.matchedWorld | Where-Object { $_.extent -eq '1280x720' -and $_.serial -gt $preResize1Serial })
        if ($resize1Matched.Count -ge 2) {
            break
        }
        Start-Sleep -Milliseconds 15
    }
    $resize1RenderedTime = [DateTime]::Now.ToString('O')
    $resize1RenderedMs = [int64]$totalTimer.ElapsedMilliseconds

    # 4. Minimize via ShowWindowAsync, confirm IsIconic AND live suspended marker, dwell ~500ms, restore no activation.
    Assert-VisibleOwnedWindow -Hwnd $hwnd -Stage 'pre-minimize check'
    $initialIconic = [VulkanWorldWindow]::IsIconic($hwnd)
    if ($initialIconic) {
        throw 'Window already iconic before minimize'
    }

    $preMinTransCount = $logState.liveTransitions.Count
    $preMinSerial = $logState.matchedWorld[$logState.matchedWorld.Count - 1].serial
    $minStartTime = [DateTime]::Now.ToString('O')
    $minStartMs = [int64]$totalTimer.ElapsedMilliseconds

    if (-not [VulkanWorldWindow]::ShowWindowAsync($hwnd, [VulkanWorldWindow]::SW_SHOWMINNOACTIVE)) {
        throw 'ShowWindowAsync minimize failed'
    }
    $minimizedByUs = $true

    $suspendedMarker = $null
    while ($true) {
        Assert-OwnedWindow -Hwnd $hwnd -Stage 'waiting for IsIconic and suspended marker'
        & $pumpLog -IsIconicOwned $isIconicOwned
        if ($logState.liveTransitions.Count -gt $preMinTransCount) {
            $newTransitions = @($logState.liveTransitions)[$preMinTransCount..($logState.liveTransitions.Count - 1)]
            $susp = @($newTransitions | Where-Object { $_.state -eq 'suspended' })
            if ($susp.Count -gt 0 -and [VulkanWorldWindow]::IsIconic($hwnd)) {
                $suspendedMarker = $susp[0]
                break
            }
        }
        Start-Sleep -Milliseconds 15
    }
    if ($suspendedMarker.iconic -ne 1) {
        throw "Suspended marker reported iconic=$($suspendedMarker.iconic), expected 1"
    }
    $suspObservedTime = [DateTime]::Now.ToString('O')
    $suspObservedMs = [int64]$totalTimer.ElapsedMilliseconds
    $minimizedIconic = [VulkanWorldWindow]::IsIconic($hwnd)

    # Dwell ~500ms while minimized and verify it remains iconic without premature resume.
    Start-Sleep -Milliseconds 500
    Assert-OwnedWindow -Hwnd $hwnd -Stage 'minimized dwell check'
    & $pumpLog
    $heldIconic = [VulkanWorldWindow]::IsIconic($hwnd)
    if (-not $heldIconic) {
        throw 'Window did not stay iconic during 500ms dwell'
    }
    $postDwellTrans = @($logState.liveTransitions)[$preMinTransCount..($logState.liveTransitions.Count - 1)]
    if (@($postDwellTrans | Where-Object { $_.state -eq 'resumed' }).Count -gt 0) {
        throw 'Unexpected resumed marker during minimized dwell'
    }

    # Restore without activation.
    $preRestoreTransCount = $logState.liveTransitions.Count
    $preRestoreSerial = if ($logState.matchedWorld.Count -gt 0) { $logState.matchedWorld[$logState.matchedWorld.Count - 1].serial } else { $preMinSerial }
    $restoreStartTime = [DateTime]::Now.ToString('O')
    $restoreStartMs = [int64]$totalTimer.ElapsedMilliseconds
    if (-not [VulkanWorldWindow]::ShowWindowAsync($hwnd, [VulkanWorldWindow]::SW_SHOWNOACTIVATE)) {
        throw 'ShowWindowAsync restore failed'
    }
    $minimizedByUs = $false

    $resumedMarker = $null
    $fresh720Matched = @()
    while ($true) {
        Assert-OwnedWindow -Hwnd $hwnd -Stage 'waiting for restore, resumed marker, and fresh 720p render'
        & $pumpLog
        $isVis = [VulkanWorldWindow]::IsWindowVisible($hwnd)
        $isIco = [VulkanWorldWindow]::IsIconic($hwnd)
        if ($isVis -and -not $isIco) {
            $szNow = Read-OwnedClientSize -Hwnd $hwnd -Stage 'post-restore 720p client check'
            if ($szNow.width -eq 1280 -and $szNow.height -eq 720 -and $logState.liveTransitions.Count -gt $preRestoreTransCount) {
                $resTransitions = @($logState.liveTransitions)[$preRestoreTransCount..($logState.liveTransitions.Count - 1)]
                $resList = @($resTransitions | Where-Object { $_.state -eq 'resumed' })
                if ($resList.Count -gt 0) {
                    $resumedMarker = $resList[0]
                    $fresh720Matched = @($logState.matchedWorld | Where-Object { $_.extent -eq '1280x720' -and $_.serial -gt $preRestoreSerial })
                    if ($fresh720Matched.Count -ge 2) {
                        break
                    }
                }
            }
        }
        Start-Sleep -Milliseconds 15
    }

    if ($resumedMarker.frame -ne $suspendedMarker.frame) {
        throw "Resumed dev frame ($($resumedMarker.frame)) did not match suspended dev frame ($($suspendedMarker.frame))"
    }
    if ($resumedMarker.iconic -ne 0 -or $resumedMarker.client -ne '1280x720') {
        throw "Invalid resumed marker: iconic=$($resumedMarker.iconic) client=$($resumedMarker.client)"
    }
    $resumedObservedTime = [DateTime]::Now.ToString('O')
    $resumedObservedMs = [int64]$totalTimer.ElapsedMilliseconds
    $restoredIconic = [VulkanWorldWindow]::IsIconic($hwnd)

    # 5. Resize back to 2560x1440 and verify continuing recorded and presented frames.
    $preResize2Serial = $logState.matchedWorld[$logState.matchedWorld.Count - 1].serial
    $resize2StartTime = [DateTime]::Now.ToString('O')
    $resize2StartMs = [int64]$totalTimer.ElapsedMilliseconds
    Resize-ClientNoActivate -Hwnd $hwnd -TargetWidth 2560 -TargetHeight 1440 -Stage 'resize back to 1440p'

    while ($true) {
        $sz2 = Read-OwnedClientSize -Hwnd $hwnd -Stage 'waiting for 2560x1440 client'
        if ($sz2.width -eq 2560 -and $sz2.height -eq 1440) {
            break
        }
        Start-Sleep -Milliseconds 15
    }
    $resize2ClientTime = [DateTime]::Now.ToString('O')
    $resize2ClientMs = [int64]$totalTimer.ElapsedMilliseconds

    $resize2Matched = @()
    while ($true) {
        Assert-VisibleOwnedWindow -Hwnd $hwnd -Stage 'waiting for 2560x1440 world render'
        & $pumpLog
        $resize2Matched = @($logState.matchedWorld | Where-Object { $_.extent -eq '2560x1440' -and $_.serial -gt $preResize2Serial })
        if ($resize2Matched.Count -ge 2) {
            break
        }
        Start-Sleep -Milliseconds 15
    }
    $resize2RenderedTime = [DateTime]::Now.ToString('O')
    $resize2RenderedMs = [int64]$totalTimer.ElapsedMilliseconds

    # Leave the long scripted wall route to quit normally; write receipt.
    $receipt = [ordered]@{
        schema    = 'vk_world_window_v1'
        author    = 'Gemini 4 Hydrogen Medium'
        time      = [DateTime]::Now.ToString('O')
        pid       = $Game.Id
        hwnd      = ('0x{0:x}' -f $hwnd.ToInt64())
        elapsedMs = [int64]$totalTimer.ElapsedMilliseconds
        readiness = [ordered]@{
            time             = $readyTime
            elapsedMs        = $readyMs
            play             = $readyPlay
            dev              = $readyDev
            client           = @(2560, 1440)
            matched1440Count = $ready1440.Count
            firstSerial      = $ready1440[0].serial
            lastSerial       = $ready1440[$ready1440.Count - 1].serial
        }
        resizeTo720 = [ordered]@{
            startTime          = $resize1StartTime
            clientObservedTime = $resize1ClientTime
            renderedTime       = $resize1RenderedTime
            startMs            = $resize1StartMs
            clientObservedMs   = $resize1ClientMs
            renderedMs         = $resize1RenderedMs
            initialClient      = @(2560, 1440)
            finalClient        = @(1280, 720)
            extent             = '1280x720'
            matchedCount       = $resize1Matched.Count
            firstSerial        = $resize1Matched[0].serial
            lastSerial         = $resize1Matched[$resize1Matched.Count - 1].serial
        }
        minimizeAndRestore = [ordered]@{
            initialIconic         = $initialIconic
            minimizeStartTime     = $minStartTime
            minimizeStartMs       = $minStartMs
            suspendedObservedTime = $suspObservedTime
            suspendedObservedMs   = $suspObservedMs
            minimizedIconic       = $minimizedIconic
            heldIconic            = $heldIconic
            dwellMs               = [int64]($restoreStartMs - $suspObservedMs)
            suspendedMarker       = [ordered]@{
                frame  = $suspendedMarker.frame
                iconic = $suspendedMarker.iconic
                client = $suspendedMarker.client
            }
            restoreStartTime      = $restoreStartTime
            restoreStartMs        = $restoreStartMs
            resumedObservedTime   = $resumedObservedTime
            resumedObservedMs     = $resumedObservedMs
            restoredIconic        = $restoredIconic
            restoredClient        = @(1280, 720)
            resumedMarker         = [ordered]@{
                frame  = $resumedMarker.frame
                iconic = $resumedMarker.iconic
                client = $resumedMarker.client
            }
            sameDevFrame          = ($resumedMarker.frame -eq $suspendedMarker.frame)
            fresh720Extent        = '1280x720'
            fresh720MatchedCount  = $fresh720Matched.Count
            fresh720FirstSerial   = $fresh720Matched[0].serial
            fresh720LastSerial    = $fresh720Matched[$fresh720Matched.Count - 1].serial
        }
        resizeTo1440 = [ordered]@{
            startTime          = $resize2StartTime
            clientObservedTime = $resize2ClientTime
            renderedTime       = $resize2RenderedTime
            startMs            = $resize2StartMs
            clientObservedMs   = $resize2ClientMs
            renderedMs         = $resize2RenderedMs
            initialClient      = @(1280, 720)
            finalClient        = @(2560, 1440)
            extent             = '2560x1440'
            matchedCount       = $resize2Matched.Count
            firstSerial        = $resize2Matched[0].serial
            lastSerial         = $resize2Matched[$resize2Matched.Count - 1].serial
        }
    }

    $receipt | ConvertTo-Json -Depth 6 | Out-File -LiteralPath $outPath -NoClobber -Encoding utf8NoBOM
    Write-Output "world window probe ok: 1440->720->min/restore(dev=$($resumedMarker.frame))->1440 -> $outPath"
}
finally {
    if ($minimizedByUs -and $hwnd -ne [IntPtr]::Zero) {
        try {
            $Game.Refresh()
            if (-not $Game.HasExited) {
                [uint32]$ownerPost = 0
                if ([VulkanWorldWindow]::GetWindowThreadProcessId($hwnd, [ref]$ownerPost) -and $ownerPost -eq [uint32]$Game.Id) {
                    [void][VulkanWorldWindow]::ShowWindowAsync($hwnd, [VulkanWorldWindow]::SW_SHOWNOACTIVATE)
                }
            }
        }
        catch {
            # Best-effort restore on failure.
        }
    }
    if ($fs) {
        $fs.Dispose()
    }
}
