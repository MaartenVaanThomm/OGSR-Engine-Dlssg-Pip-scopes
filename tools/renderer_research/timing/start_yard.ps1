# Interactive local launcher. Never replace xrEngine.exe. Keep the executable
# beside the game's DLLs and restore the original user settings on exit.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Game,
    [Parameter(Mandatory)][string]$Exe,
    [ValidateSet('r4','r5')][string]$Renderer='r5',
    [switch]$SelfTest
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$install = (Resolve-Path -LiteralPath $Game).Path
$source = (Resolve-Path -LiteralPath $Exe).Path
$bin = Join-Path $install bin_x64
$inputProfile = Join-Path $install 'profile-before.ltx'
$userProfile = Join-Path $install '_appdata_/user_ogsr.ltx'
foreach ($file in @((Join-Path $install '.r4-disposable'),$inputProfile,$userProfile,$source)) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing $file" }
}
foreach ($path in @($bin,$install,$userProfile,(Split-Path $userProfile))) {
    if ((Get-Item -LiteralPath $path).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Linked path $path" }
}
& "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "OGSR interactive yard $Renderer" -WaitSeconds 600 -Run {
    if ($foreign = @(Get-Process xrEngine,ogsr-yard-*,frozen11,frozen12,visibility11,visibility12 -ErrorAction SilentlyContinue)) { throw ('A renderer this script did not start is running (not stopped): ' + (($foreign | ForEach-Object { "pid=$($_.Id) path=$($_.Path) start=$(if ($_.StartTime) { $_.StartTime.ToString('o') })" }) -join '; ')) }
    $backup = [IO.File]::ReadAllBytes($userProfile)
    $launch = Join-Path $bin "ogsr-yard-$(New-Guid).exe"
    [IO.File]::Copy($source,$launch,$false)
    try {
        [IO.File]::Copy($inputProfile,$userProfile,$true)
        $scene = if ($SelfTest) { "-r5_yard_test" } else { "-r5_yard" }
        $params = @{FilePath=$launch; WorkingDirectory=$bin; ArgumentList="-nodlssg $scene -$Renderer"; PassThru=$true}
        if ($SelfTest) { $params.WindowStyle='Hidden' }
        $child = Start-Process @params
        if ($SelfTest -and -not $child.WaitForExit(90000)) {
            $child.Kill()
            $child.WaitForExit()
            throw 'Test launch timed out'
        }
        $child.WaitForExit()
        if ($child.ExitCode -ne 0) { throw "Renderer exited with $($child.ExitCode)" }
    } finally {
        try { [IO.File]::WriteAllBytes($userProfile,$backup) }
        finally { Remove-Item -LiteralPath $launch }
    }
}
