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

$R5Games = [System.Collections.Generic.List[System.Diagnostics.Process]]::new()

# Refuses to start beside a running game or debugger and says which one it found.
function Assert-R5NoGame {
    $found = @(Get-Process xrEngine, cdb -ErrorAction SilentlyContinue)
    if (-not $found) { return }
    foreach ($f in $found) {
        Write-Host "already running: PID=$($f.Id) name=$($f.Name) path=$($f.Path) start=$($f.StartTime) HasExited=$($f.HasExited)"
    }
    throw 'xrEngine or cdb already running'
}

function Register-R5Game([System.Diagnostics.Process]$Game) {
    $null = $Game.Handle # keeps the exit code readable
    $R5Games.Add($Game)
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
}
