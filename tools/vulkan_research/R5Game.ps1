# Game hand-over shared by every launcher that takes the test lock: the lock is released only after our own
# game process is gone, and a launcher never stops a game it did not start.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker B
#
# Dot-source once, then inside the -Run block of Invoke-AgentMutex.ps1:
#     Assert-R5NoGame
#     try {
#         $p = Start-Process ... -PassThru
#         Register-R5Game $p
#         ...
#     }
#     finally { Close-R5Game }
#
# Manual stops: check for a running game first
# (Get-Process xrEngine, cdb | Select-Object Id, Path, StartTime) and stop only a PID you started yourself.
#
# Each registered game is put in a kill-on-close job object held by this pwsh, so killing the launcher (which
# skips finally) kills the game too. Still check for the game PID after killing a launcher: a launcher without
# this helper, or one that warned that the job assignment failed, leaves the game running past the lock.

$R5Games = [System.Collections.Generic.List[System.Diagnostics.Process]]::new()
$R5Jobs = [System.Collections.Generic.List[IntPtr]]::new()

if (-not ('R5Job' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
public static class R5Job
{
    [DllImport("kernel32.dll", SetLastError = true)] static extern IntPtr CreateJobObjectW(IntPtr attributes, IntPtr name);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool SetInformationJobObject(IntPtr job, int infoClass, byte[] info, int length);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);
    [DllImport("kernel32.dll")] public static extern bool CloseHandle(IntPtr handle);

    // A job that kills its processes when its last handle closes, holding the given process.
    public static IntPtr Hold(IntPtr process)
    {
        IntPtr job = CreateJobObjectW(IntPtr.Zero, IntPtr.Zero); // not inheritable
        if (job == IntPtr.Zero) throw new Win32Exception();
        byte[] info = new byte[144];          // JOBOBJECT_EXTENDED_LIMIT_INFORMATION, x64
        BitConverter.GetBytes(0x2000).CopyTo(info, 16); // LimitFlags = KILL_ON_JOB_CLOSE
        if (!SetInformationJobObject(job, 9, info, info.Length) || !AssignProcessToJobObject(job, process))
        {
            var error = new Win32Exception();
            CloseHandle(job);
            throw error;
        }
        return job;
    }
}
'@
}

# No capture run starts with less than this free on D: (captures and dumps land there).
function Assert-R5DiskSpace([long]$MinFree = 40GB) {
    $free = [IO.DriveInfo]::new('D').AvailableFreeSpace
    if ($free -ge $MinFree) { return }
    throw ('not starting a capture run: D: has {0:N1} GB free, at least {1:N0} GB is required' -f ($free / 1GB), ($MinFree / 1GB))
}

# Refuses to start beside a running game or debugger and says which one it found.
# Every launcher calls this before it starts a game, so it also refuses when D: is short of space.
function Assert-R5NoGame {
    $found = @(Get-Process xrEngine, cdb -ErrorAction SilentlyContinue)
    if (-not $found) { Assert-R5DiskSpace; return }
    foreach ($f in $found) {
        Write-Host "already running: PID=$($f.Id) name=$($f.Name) path=$($f.Path) start=$($f.StartTime) HasExited=$($f.HasExited)"
    }
    throw 'xrEngine or cdb already running'
}

function Register-R5Game([System.Diagnostics.Process]$Game) {
    $null = $Game.Handle # keeps the exit code readable
    $R5Games.Add($Game)
    try { $R5Jobs.Add([R5Job]::Hold($Game.Handle)) }
    catch { Write-Warning "PID=$($Game.Id) is not in a job object ($_): a killed launcher leaves it running" }
}

# Call in finally, inside the lock. Does not throw.
function Close-R5Game([int]$TimeoutSec = 30) {
    foreach ($game in $R5Games) {
        if (-not $game.HasExited) {
            Write-Host "stopping our game: PID=$($game.Id)"
            taskkill /PID $game.Id /T /F | Out-Null
            $null = $game.WaitForExit($TimeoutSec * 1000)
        }
        $deadline = (Get-Date).AddSeconds($TimeoutSec)
        while (($left = Get-Process -Id $game.Id -ErrorAction SilentlyContinue) -and (Get-Date) -lt $deadline) {
            Start-Sleep -Milliseconds 500
        }
        if ($left) {
            Write-Warning "still listed after $TimeoutSec s: PID=$($game.Id) path=$($left.Path) HasExited=$($game.HasExited)"
        }
        Start-Sleep -Seconds 1
    }
    $R5Games.Clear()
    foreach ($job in $R5Jobs) { $null = [R5Job]::CloseHandle($job) }
    $R5Jobs.Clear()
}
