#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][string]$Output,
    [Parameter(Mandatory)][string]$Cache,
    [Parameter(Mandatory)][ValidateSet('cold','warm')][string]$Mode,
    [switch]$LinkedLens,
    [switch]$Precise,
    [switch]$Shadow,
    [ValidateSet(101,192,217,273)][int]$Offset=192
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$game = 'D:\Gry\OGSR-GA-vulkan-research'
$profileSource = 'E:\Build\r4-p3-freeze-8a0cc05c7-0\LN64.ltx'
function Full([string]$p) { [IO.Path]::GetFullPath($p).TrimEnd('\') }
function Overlaps([string]$a, [string]$b) {
    $a.Equals($b, [StringComparison]::OrdinalIgnoreCase) -or $a.StartsWith($b + '\', [StringComparison]::OrdinalIgnoreCase) -or $b.StartsWith($a + '\', [StringComparison]::OrdinalIgnoreCase)
}
function NoLinks([string]$p) {
    $item = Get-Item -LiteralPath $p -Force
    while ($null -ne $item) {
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Reparse point: $($item.FullName)" }
        $parent = [IO.Path]::GetDirectoryName($item.FullName.TrimEnd('\'))
        if (-not $parent) { break }
        $item = Get-Item -LiteralPath $parent -Force
    }
}
$exePath = Full $Exe; $outPath = Full $Output; $cachePath = Full $Cache
$engine = Join-Path $game 'bin_x64\xrEngine.exe'
$profile = Join-Path $game '_appdata_\user_ogsr.ltx'
$gameCache = Join-Path $game '_appdata_\shaders_cache'
$logs = Join-Path $game '_appdata_\logs'
$save = Join-Path $game '_appdata_\savedgames\test.sav'
$replay = Join-Path $game '_appdata_\immersion_replay\r4_static.imr'
foreach ($p in @($game, $exePath, $engine, $profile, $profileSource, $logs, $save, $replay, (Split-Path -Parent $outPath), (Split-Path -Parent $cachePath))) { NoLinks $p }
if ((Overlaps $outPath $game) -or (Overlaps $cachePath $game) -or (Overlaps $outPath $cachePath) -or (Overlaps $exePath $game) -or (Overlaps $exePath $outPath) -or (Overlaps $exePath $cachePath)) { throw 'Game, executable, output and cache paths must not overlap.' }
if ([IO.Path]::GetPathRoot($cachePath) -ine [IO.Path]::GetPathRoot($game)) { throw 'Cache must be on the same volume as the game for directory moves.' }
if (Test-Path -LiteralPath $outPath) { throw 'Output must not exist.' }
if ($Mode -eq 'cold' -and (Test-Path -LiteralPath $cachePath)) { throw 'Cold cache path must not exist.' }
if ($Mode -eq 'warm') {
    if (-not (Test-Path -LiteralPath $cachePath -PathType Container)) { throw 'Warm cache directory is missing.' }
    NoLinks $cachePath
}
if (Test-Path -LiteralPath $gameCache) { NoLinks $gameCache }
$exeHash = (Get-FileHash -LiteralPath $exePath -Algorithm SHA256).Hash
$profileHash = (Get-FileHash -LiteralPath $profileSource -Algorithm SHA256).Hash
$saveHash = (Get-FileHash -LiteralPath $save -Algorithm SHA256).Hash
$replayHash = (Get-FileHash -LiteralPath $replay -Algorithm SHA256).Hash
$baseline = Get-Content 'E:/Build/r4-p3-freeze-8a0cc05c7-0/LN64/run.json' -Raw | ConvertFrom-Json
if ($profileHash -ne $baseline.profile_sha256 -or $saveHash -ne $baseline.save_sha256 -or $replayHash -ne $baseline.imr_sha256) { throw 'Unexpected stationary inputs' }
if ((Get-PSDrive D).Free -lt 20GB -or (Get-PSDrive E).Free -lt 20GB) { throw 'Insufficient capture reserve' }
[IO.Directory]::CreateDirectory($outPath) | Out-Null
$arguments = '-nodlssg -r4_stationary -r4_snapshot -r4_freeze -r4_draw_capture -r4_draw_offset 64 -immersion_replay immersion_replay\r4_static.imr -start server(test/single/alife/load) client(localhost)'
$ordinal = if ($LinkedLens) { 2 } else { 0 }
if ($LinkedLens) {
    $arguments = $arguments.Replace('-r4_freeze ', '-r4_freeze -r4_freeze_lens -r4_freeze_link ').Replace('offset 64', "offset $Offset")
}
if ($env:OGSR_VK_SHADOW) { throw 'Unexpected shadow override' }
if ($Shadow) {
    if ($LinkedLens -or $Precise) { throw 'Shadow requires the baseline opaque profile' }
    $arguments = $arguments.Replace('-r4_freeze ', '-r4_freeze -r4_readback ')
}
if ($env:OGSR_FREEZE_COUNT -or $env:OGSR_LENS_DUP) { throw 'Unexpected capture overrides' }
$mutex = Join-Path $HOME '.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1'
$launch = @{}
$overlay = @{}
if ($Precise) {
    if (!$LinkedLens) { throw 'Precise requires linked capture' }
    $hashes = @{
        vs='f2edb44ec367b448343c2a1c26db81f9cc1e20118dc17ff1f6d6fa8cdbe76c3e'
        gs='a96f8e05ad442d1c5e4c88e5c7ec1f937c4ff5543564dabb65abbdaa5d61e34f'
        ps='0ea0dbfe9608b2db3050fa7d539727835cecb5259347f1a3154a98cdbb5b21bc'
    }
    foreach ($stage in $hashes.Keys) {
        $name="3dss_reticle.$stage"
        $dest="$game/gamedata/shaders/r3/$name"
        NoLinks $dest
        $data=[IO.File]::ReadAllBytes("D:/Build/OGSR-vulkan-research/precise-shaders/r3/$name")
        if ([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($data)) -ne $hashes[$stage]) { throw "Overlay changed: $name" }
        $overlay[$dest]=@{ data=$data; original=(Get-FileHash "$PSScriptRoot/../../Game/Resources_SoC_1.0006/gamedata/shaders/r3/$name").Hash }
    }
}
& $mutex -Owner "OGSR Vulkan / $Mode capture" -WaitSeconds 600 -Run {
    if (Get-Process -Name xrEngine,frozen11,frozen12 -ErrorAction SilentlyContinue) { throw 'A game or frozen replay process is already running.' }
    if ((Get-FileHash -LiteralPath $exePath -Algorithm SHA256).Hash -ne $exeHash -or (Get-FileHash -LiteralPath $profileSource -Algorithm SHA256).Hash -ne $profileHash -or (Get-FileHash -LiteralPath $save -Algorithm SHA256).Hash -ne $saveHash -or (Get-FileHash -LiteralPath $replay -Algorithm SHA256).Hash -ne $replayHash) { throw 'Capture inputs changed during preflight.' }
    if ($Mode -eq 'cold' -and (Test-Path -LiteralPath $cachePath)) { throw 'Cold cache path appeared during preflight.' }
    if ($Mode -eq 'warm') { NoLinks $cachePath }
    if (Test-Path -LiteralPath $gameCache) { NoLinks $gameCache }
    $backup = Join-Path $game "_appdata_\shaders_cache.capture-backup-$([guid]::NewGuid().ToString('N'))"
    $originalExe = [IO.File]::ReadAllBytes($engine)
    $originalProfile = [IO.File]::ReadAllBytes($profile)
    $oldProof = $env:OGSR_VK_PROOF
    $oldFreeze = [Environment]::GetEnvironmentVariable('OGSR_FREEZE_PATH', 'Process')
    $oldOrdinal = [Environment]::GetEnvironmentVariable('OGSR_FREEZE_ORDINAL', 'Process')
    $restore=@{}
    $savedCache = $false; $activeCache = $false
    try {
        if (Test-Path -LiteralPath $gameCache) { Move-Item -LiteralPath $gameCache -Destination $backup; $savedCache = $true }
        if ($Mode -eq 'warm') { Move-Item -LiteralPath $cachePath -Destination $gameCache; $activeCache = $true }
        else { [IO.Directory]::CreateDirectory($gameCache) | Out-Null; $activeCache = $true }
        foreach ($dest in $overlay.Keys) {
            if ((Get-FileHash $dest).Hash -ne $overlay[$dest].original) { throw "Unexpected installed shader $dest" }
            $restore[$dest]=[IO.File]::ReadAllBytes($dest)
            [IO.File]::WriteAllBytes($dest, $overlay[$dest].data)
        }
        [IO.File]::Copy($exePath, $engine, $true)
        [IO.File]::Copy($profileSource, $profile, $true)
        $beforeLogs = @(Get-ChildItem -LiteralPath $logs -File -Filter 'xray*.log' | ForEach-Object Name)
        $beforeCsv = @(Get-ChildItem -LiteralPath (Split-Path -Parent $replay) -File -Filter '*.bench.csv' | ForEach-Object Name)
        if ($Shadow) { $env:OGSR_VK_SHADOW = '1' }
        $env:OGSR_VK_PROOF = '1'
        $env:OGSR_FREEZE_PATH = Join-Path $outPath 'draw.bin'
        $env:OGSR_FREEZE_ORDINAL = [string]$ordinal
        $process = Start-Process -FilePath $engine -ArgumentList $arguments -WorkingDirectory (Join-Path $game 'bin_x64') -WindowStyle Hidden -PassThru -Wait
        $launch.process = $process
        $launch.logs = $beforeLogs
        $launch.csv = $beforeCsv
    } finally {
        $failed=@()
        foreach ($dest in $restore.Keys) {
            try {
                [IO.File]::WriteAllBytes($dest,$restore[$dest])
                if ((Get-FileHash $dest).Hash -ne $overlay[$dest].original) { throw "Restore failed" }
            } catch { $failed+=$dest }
        }
        if ($Shadow) { Remove-Item Env:OGSR_VK_SHADOW -ErrorAction SilentlyContinue }
        $env:OGSR_VK_PROOF = $oldProof
        [Environment]::SetEnvironmentVariable('OGSR_FREEZE_PATH', $oldFreeze, 'Process')
        [Environment]::SetEnvironmentVariable('OGSR_FREEZE_ORDINAL', $oldOrdinal, 'Process')
        try { [IO.File]::WriteAllBytes($engine, $originalExe) } finally {
            try { [IO.File]::WriteAllBytes($profile, $originalProfile) } finally {
                try {
                    if ($activeCache -and (Test-Path -LiteralPath $gameCache)) { Move-Item -LiteralPath $gameCache -Destination $cachePath }
                } finally {
                    if ($savedCache) { Move-Item -LiteralPath $backup -Destination $gameCache }
                }
            }
        }
        if ($failed) { throw "Restore failed: $failed" }
    }
}

$process = $launch.process
$beforeLogs = $launch.logs
$beforeCsv = $launch.csv
$newLogs = @(Get-ChildItem -LiteralPath $logs -File -Filter 'xray*.log' | Where-Object { $_.Name -notin $beforeLogs })
$newCsv = @(Get-ChildItem -LiteralPath (Split-Path -Parent $replay) -File -Filter '*.bench.csv' | Where-Object { $_.Name -notin $beforeCsv })
if ($newLogs.Count -eq 1) { Copy-Item -LiteralPath $newLogs[0].FullName -Destination (Join-Path $outPath 'game.log') }
if ($newCsv.Count -eq 1) { Copy-Item -LiteralPath $newCsv[0].FullName -Destination (Join-Path $outPath $newCsv[0].Name) }
[ordered]@{ mode=$Mode; shadow=[bool]$Shadow; precise=[bool]$Precise; exe_sha256=$exeHash; profile_sha256=$profileHash; save_sha256=$saveHash; replay_sha256=$replayHash; arguments=$arguments; ordinal=$ordinal; exit_code=$process.ExitCode; cache=$cachePath } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outPath 'run.json') -Encoding utf8NoBOM
if ($process.ExitCode -ne 0) { throw "Game exited with code $($process.ExitCode)." }
if ($newLogs.Count -ne 1 -or $newCsv.Count -ne 1 -or -not (Test-Path -LiteralPath (Join-Path $outPath 'draw.bin') -PathType Leaf)) { throw 'Expected one new log, one CSV and draw.bin.' }
if ($LinkedLens) {
    $archive = Join-Path $outPath 'draw.bin'
    if (-not (Test-Path -LiteralPath "$archive.source.provenance" -PathType Leaf)) { throw 'Missing producer proof' }
    $ledger = python -B "$PSScriptRoot/../renderer_research/overlap/freeze.py" "$outPath/game.log" $archive --lens $ordinal --source "$archive.source"
    if ($LASTEXITCODE -or ($ledger | ConvertFrom-Json).slot -ne 5) { throw 'Unexpected linked capture' }
    $ledger | Set-Content "$outPath/freeze.json"
} elseif (@(Select-String -LiteralPath (Join-Path $outPath 'game.log') -Pattern 'R4FREEZE').Count -ne 1 -or @(Select-String -LiteralPath (Join-Path $outPath 'game.log') -Pattern 'R4FREEZE ok\s+\d+\s+1\s+0\s+').Count -ne 1) { throw 'Expected exactly one successful main-view ordinal-zero R4FREEZE line; inspect output.' }
if (-not (Test-Path -LiteralPath (Join-Path $outPath 'draw.bin.provenance') -PathType Leaf)) { throw 'Missing shader proof' }
if ($Shadow) {
    $records = @(Select-String -LiteralPath "$outPath/game.log" -Pattern 'R4SHADOW ')
    if ($records.Count -ne 2) { throw 'Missing shadow records' }
    $frame = $null
    foreach ($view in 'pip','main') {
        $id = [int]($view -eq 'main')
        if ($records[$id].Line -notmatch "R4SHADOW ok (\d+) $id \d+ -?\d+ \d+ [1-9]\d*$") { throw $records[$id].Line }
        if ($id -and $frame -ne $Matches[1]) { throw 'Shadow frame mismatch' }
        $frame = $Matches[1]
        foreach ($suffix in '', '.provenance') {
            if (!(Test-Path -LiteralPath "$outPath/draw.bin.sun-$view$suffix" -PathType Leaf)) { throw "Missing $view shadow output" }
        }
    }
}
