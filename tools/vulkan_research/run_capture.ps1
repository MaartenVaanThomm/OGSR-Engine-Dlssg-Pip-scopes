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
    [switch]$Light,
    [ValidateSet(64,101,192,217,273)][int]$Offset=192,
    # Opt-in moving capture (Phase 3.3): two successive frames x PiP/main; see docs/renderer/vulkan/MOVING_SETUP.md.
    [switch]$Moving,
    [switch]$Twin,
    [ValidateRange(0,65535)][int]$Ordinal = 0,
    [string]$ExpectVs,
    [string]$ExpectPs,
    [switch]$LensTrace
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
if ($env:OGSR_VK_TWIN) { throw 'Unexpected Vulkan twin override' }
if ($Twin -and (!$Moving -or $Ordinal)) { throw 'Twin requires moving ordinal zero' }
$exePath = Full $Exe; $outPath = Full $Output; $cachePath = Full $Cache
$movingRoot = 'D:\Build\OGSR-vulkan-research'
$imrSource = 'E:\Build\r4-p3-motion-6674fe592\r5_motion.imr'
$imrPinned = 'b43077c31d8aa8b9d0991b35103497221dd7aebf33fff6ccb88d75882f7015ff'
if ($Moving) {
    if ($LinkedLens -or $Precise -or $Shadow) { throw 'Moving excludes linked, precise and shadow captures.' }
    if (-not $PSBoundParameters.ContainsKey('Offset')) { $Offset = 64 }
    if ($Offset -notin 64,192) { throw 'Moving offset must be 64 or 192.' }
    if ($PSBoundParameters.ContainsKey('ExpectVs') -ne $PSBoundParameters.ContainsKey('ExpectPs')) { throw 'Give both -ExpectVs and -ExpectPs, or neither.' }
    foreach ($h in @($PSBoundParameters['ExpectVs'], $PSBoundParameters['ExpectPs'])) { if ($null -ne $h -and $h -cnotmatch '^[0-9a-f]{64}$') { throw 'Expected shader hashes must be 64 lowercase hex digits.' } }
    if (-not $outPath.StartsWith($movingRoot + '\', [StringComparison]::OrdinalIgnoreCase)) { throw "Moving output must be under $movingRoot." }
} else {
    foreach ($name in 'Ordinal','ExpectVs','ExpectPs','LensTrace') { if ($PSBoundParameters.ContainsKey($name)) { throw "-$name requires -Moving." } }
    if ($Offset -eq 64) { throw 'Offset 64 requires -Moving.' }
}
$engine = Join-Path $game 'bin_x64\xrEngine.exe'
$profile = Join-Path $game '_appdata_\user_ogsr.ltx'
$gameCache = Join-Path $game '_appdata_\shaders_cache'
$logs = Join-Path $game '_appdata_\logs'
$save = Join-Path $game '_appdata_\savedgames\test.sav'
$replay = Join-Path $game '_appdata_\immersion_replay\r4_static.imr'
$replayDir = Split-Path -Parent $replay
$staged = Join-Path $replayDir 'r5_motion.imr'
if ($Moving) {
    # The pinned DX12 moving script is staged for the launch only; it must not already exist in the install.
    $replay = $imrSource
    if (Test-Path -LiteralPath $staged) { throw 'r5_motion.imr already exists in the install.' }
}
foreach ($p in @($game, $exePath, $engine, $profile, $profileSource, $logs, $save, $replay, $replayDir, (Split-Path -Parent $outPath), (Split-Path -Parent $cachePath))) { NoLinks $p }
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
if ($profileHash -ne $baseline.profile_sha256 -or $saveHash -ne $baseline.save_sha256 -or $replayHash -ne $(if ($Moving) { $imrPinned } else { $baseline.imr_sha256 })) { throw 'Unexpected stationary inputs' }
if ((Get-PSDrive D).Free -lt 20GB -or (Get-PSDrive E).Free -lt 20GB) { throw 'Insufficient capture reserve' }
[IO.Directory]::CreateDirectory($outPath) | Out-Null
$arguments = '-nodlssg -r4_stationary -r4_snapshot -r4_freeze -r4_draw_capture -r4_draw_offset 64 -immersion_replay immersion_replay\r4_static.imr -start server(test/single/alife/load) client(localhost)'
$captureOrdinal = if ($LinkedLens) { 2 } elseif ($Moving) { $Ordinal } else { 0 }
if ($Moving) {
    $arguments = '-nodlssg -r4_stationary -r4_snapshot -r4_freeze -r4_freeze_motion' + $(if ($LensTrace) { ' -r4_lens_trace' } else { '' }) +
        " -r4_draw_capture -r4_draw_offset $Offset -immersion_replay immersion_replay\r5_motion.imr -start server(test/single/alife/load) client(localhost)"
}
if ($LinkedLens) {
    $arguments = $arguments.Replace('-r4_freeze ', '-r4_freeze -r4_freeze_lens -r4_freeze_link ').Replace('offset 64', "offset $Offset")
}
if ($Light) {
    if ($Moving -or $LinkedLens -or $Shadow -or $Precise) { throw 'Light requires a standalone capture' }
    $arguments = $arguments.Replace('-r4_freeze ', '-r4_freeze -r4_freeze_light ')
    $captureOrdinal = 4294967295
}
if ($env:OGSR_VK_SHADOW) { throw 'Unexpected shadow override' }
if ($Shadow) {
    if ($LinkedLens -or $Precise) { throw 'Shadow requires the baseline opaque profile' }
    $arguments = $arguments.Replace('-r4_freeze ', '-r4_freeze -r4_readback ')
}
if ($env:OGSR_FREEZE_COUNT -or $env:OGSR_LENS_DUP) { throw 'Unexpected capture overrides' }
$mutex = Join-Path $HOME '.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1'
$launch = @{}
$twinRoot = Join-Path $game 'bin_x64\r5_vk_twin'
$twinFiles = @{}
if ($Twin) {
    $bin = "$movingRoot/standalone/nativevk/Release/r5_vk_twin.dll"
    $twinFiles = @{
        'r5_vk_twin.dll' = @($bin,(Get-FileHash $bin).Hash)
        'terrain\vs.spv' = @("$movingRoot/terrain/vs.spv",'266fc2954f671c75469cb6dae847573a2f0f32205b9a2581b274908d5e8bcb3c')
        'terrain\ps.spv' = @("$movingRoot/terrain/ps.spv",'ff04964259e5ddb2220980a4dd3a2807703b973fb27c83acfeda274861e334ec')
        'terrain-pip\vs.spv' = @("$movingRoot/terrain-pip/vs.spv",'266fc2954f671c75469cb6dae847573a2f0f32205b9a2581b274908d5e8bcb3c')
        'terrain-pip\ps.spv' = @("$movingRoot/terrain-pip/ps.spv",'fdfba2285a1ba2db1bca5157dc6b1e9821e5c97b9bc001837fceb24e5e64d254')
    }
}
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
    if ($Moving -and (Test-Path -LiteralPath $staged)) { throw 'r5_motion.imr appeared in the install during preflight.' }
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
    $twinCreated=$false
    $savedCache = $false; $activeCache = $false; $didStage = $false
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
        if ($Moving) {
            [IO.File]::Copy($imrSource, $staged, $false); $didStage = $true
            if ((Get-FileHash -LiteralPath $staged -Algorithm SHA256).Hash -ne $replayHash) { throw 'Staged replay differs from the pinned script.' }
        }
        $beforeLogs = @(Get-ChildItem -LiteralPath $logs -File -Filter 'xray*.log' | ForEach-Object Name)
        $beforeCsv = @(Get-ChildItem -LiteralPath $replayDir -File -Filter '*.bench.csv' | ForEach-Object Name)
        if ($Twin) {
            $null=New-Item -ItemType Directory -Path $twinRoot
            $twinCreated=$true
            foreach($sub in 'terrain','terrain-pip'){$null=New-Item -ItemType Directory -Path (Join-Path $twinRoot $sub)}
            foreach($key in $twinFiles.Keys){
                $dst=Join-Path $twinRoot $key
                Copy-Item -LiteralPath $twinFiles[$key][0] -Destination $dst
                if((Get-FileHash $dst).Hash -ne $twinFiles[$key][1]){throw "Twin file mismatch $key"}
            }
            $env:OGSR_VK_TWIN='1'
        }
        if ($Shadow) { $env:OGSR_VK_SHADOW = '1' }
        $env:OGSR_VK_PROOF = '1'
        $env:OGSR_FREEZE_PATH = Join-Path $outPath 'draw.bin'
        $env:OGSR_FREEZE_ORDINAL = [string]$captureOrdinal
        $process = Start-Process -FilePath $engine -ArgumentList $arguments -WorkingDirectory (Join-Path $game 'bin_x64') -WindowStyle Hidden -PassThru -Wait
        $launch.process = $process
        $launch.logs = $beforeLogs
        $launch.csv = $beforeCsv
    } finally {
        $failed=@()
        if($twinCreated){
            Remove-Item Env:OGSR_VK_TWIN -ErrorAction SilentlyContinue
            try {
                NoLinks $twinRoot
                foreach($key in $twinFiles.Keys){
                    $dst=Join-Path $twinRoot $key
                    if(Test-Path -LiteralPath $dst){NoLinks $dst; Remove-Item -LiteralPath $dst}
                }
                foreach($sub in 'terrain','terrain-pip'){
                    $dst=Join-Path $twinRoot $sub
                    if(Test-Path -LiteralPath $dst){[IO.Directory]::Delete($dst)}
                }
                [IO.Directory]::Delete($twinRoot)
            }catch{$failed+=$twinRoot}
        }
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
        if ($didStage) {
            try { Remove-Item -LiteralPath $staged -Force } catch { $failed += $staged }
            if (Test-Path -LiteralPath $staged) { $failed += $staged }
        }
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
$newCsv = @(Get-ChildItem -LiteralPath $replayDir -File -Filter '*.bench.csv' | Where-Object { $_.Name -notin $beforeCsv })
if ($newLogs.Count -eq 1) { Copy-Item -LiteralPath $newLogs[0].FullName -Destination (Join-Path $outPath 'game.log') }
if ($newCsv.Count -eq 1) { Copy-Item -LiteralPath $newCsv[0].FullName -Destination (Join-Path $outPath $newCsv[0].Name) }
$run = [ordered]@{ mode=$Mode; light=[bool]$Light; shadow=[bool]$Shadow; precise=[bool]$Precise; exe_sha256=$exeHash; profile_sha256=$profileHash; save_sha256=$saveHash; replay_sha256=$replayHash; arguments=$arguments; ordinal=$captureOrdinal; exit_code=$process.ExitCode; cache=$cachePath }
if ($Twin) { $run.twin = $twinFiles }
if ($Moving) { $run.moving = $true; $run.offset = $Offset; $run.imr_sha256 = $replayHash; $run.lens_trace = [bool]$LensTrace; $run.expect_vs = $ExpectVs; $run.expect_ps = $ExpectPs }
$run | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outPath 'run.json') -Encoding utf8NoBOM
if ($process.ExitCode -ne 0) { throw "Game exited with code $($process.ExitCode)." }
if ($Moving) {
    if ($newLogs.Count -ne 1 -or $newCsv.Count -ne 1) { throw 'Expected one new log and one CSV.' }
    $verifyArgs = @('-B', "$PSScriptRoot/moving.py", 'verify', $outPath)
    if ($ExpectVs) { $verifyArgs += @('--expect-vs', $ExpectVs, '--expect-ps', $ExpectPs) }
    $report = python @verifyArgs
    if ($LASTEXITCODE) { throw 'Moving capture verification failed.' }
    if ($Twin) {
        $messages=@(Select-String -LiteralPath "$outPath/game.log" -Pattern 'R5VKTWIN')
        if($messages.Count -ne 4){throw 'Missing twin events'}
        $frames=($report | ConvertFrom-Json).frames
        for($i=0;$i -lt 4;++$i){
            $view=$i%2
            $expected="R5VKTWIN frame=$($frames[$i -shr 1]) view=$view result=0 unloaded=1 exact=$(3+2*$view) validation=clean driver=2588573696"
            if(!$messages[$i].Line.Contains($expected)){throw "Wrong twin event $i"}
        }
    }
    $report | Set-Content -LiteralPath (Join-Path $outPath 'moving.json') -Encoding utf8NoBOM
    return
}
if ($newLogs.Count -ne 1 -or $newCsv.Count -ne 1 -or -not (Test-Path -LiteralPath (Join-Path $outPath 'draw.bin') -PathType Leaf)) { throw 'Expected one new log, one CSV and draw.bin.' }
if ($LinkedLens) {
    $archive = Join-Path $outPath 'draw.bin'
    if (-not (Test-Path -LiteralPath "$archive.source.provenance" -PathType Leaf)) { throw 'Missing producer proof' }
    $ledger = python -B "$PSScriptRoot/../renderer_research/overlap/freeze.py" "$outPath/game.log" $archive --lens $captureOrdinal --source "$archive.source"
    if ($LASTEXITCODE -or ($ledger | ConvertFrom-Json).slot -ne 5) { throw 'Unexpected linked capture' }
    $ledger | Set-Content "$outPath/freeze.json"
} elseif (@(Select-String -LiteralPath (Join-Path $outPath 'game.log') -Pattern 'R4FREEZE').Count -ne 1 -or @(Select-String -LiteralPath (Join-Path $outPath 'game.log') -Pattern "R4FREEZE ok\s+\d+\s+1\s+$captureOrdinal\s+").Count -ne 1) { throw 'Expected exactly one successful main-view requested ordinal R4FREEZE line; inspect output.' }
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
