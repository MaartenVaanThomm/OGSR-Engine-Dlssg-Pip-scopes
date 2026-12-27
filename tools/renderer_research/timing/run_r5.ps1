# R4 vs R5 serial timing series. Adapted from the proven pressure.ps1 and
# run_overhead.ps1 pattern: dry run by default, one disposable install,
# shared T3 lock with one game process per lease, restore in finally.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Game,
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{40}$')][string]$Revision,
    [Parameter(Mandatory)][string]$Output,
    [string]$AExe,
    [string]$ARevision,
    [string]$BExe,
    [string]$BRevision,
    [string[]]$Order = ('0a 0r 1a 1b 1r 2r 2b 2a 3b 3a 3r 4r 4a 4b 5a 5r 5b'.Split(' ')),
    [string]$Lock = "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1",
    [switch]$SampleMemory,
    [switch]$Timeline,
    [switch]$DebugLayer,
    [switch]$Execute,
    [switch]$MatchedTaa,
    [switch]$Movement
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Full([string]$path) { [IO.Path]::GetFullPath($path).TrimEnd('\') }
function Inside([string]$path, [string]$parent) {
    $path.Equals($parent, [StringComparison]::OrdinalIgnoreCase) -or $path.StartsWith($parent + '\', [StringComparison]::OrdinalIgnoreCase)
}
function NoLinks([string]$path) {
    $item = Get-Item -LiteralPath $path -Force
    while ($null -ne $item) {
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Reparse point is not allowed: $($item.FullName)" }
        $parentPath = [IO.Path]::GetDirectoryName($item.FullName.TrimEnd('\')); if ([string]::IsNullOrEmpty($parentPath)) { break }; $item = Get-Item -LiteralPath $parentPath -Force
    }
}
function Hash([string]$path) { (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() }
function ContentHash {
    $files = [Collections.Generic.List[string]]::new()
    foreach ($dir in @('gamedata', 'mods')) {
        $root = Join-Path $gamePath $dir
        if (Test-Path -LiteralPath $root) {
            NoLinks $root
            foreach ($item in Get-ChildItem -LiteralPath $root -Force -Recurse) {
                if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Reparse point in content: $($item.FullName)" }
                if (-not $item.PSIsContainer) { $files.Add($item.FullName) }
            }
        }
    }
    foreach ($item in Get-ChildItem -LiteralPath (Join-Path $gamePath 'bin_x64') -File -Force -Filter '*.dll') { NoLinks $item.FullName; $files.Add($item.FullName) }
    foreach ($item in Get-ChildItem -LiteralPath $gamePath -File -Force) {
        if ($item.Name -ieq 'fsgame.ltx' -or $item.Name -match '(?i)\.(sq_[^.]+|db\d*|xdb\d*|pack)$') { NoLinks $item.FullName; $files.Add($item.FullName) }
    }
    $lines = [Collections.Generic.List[string]]::new()
    foreach ($file in $files) { $lines.Add(([IO.Path]::GetRelativePath($gamePath, $file).Replace('\','/').ToLowerInvariant()) + "`t" + (Hash $file)) }
    $array = $lines.ToArray(); [Array]::Sort($array, [StringComparer]::Ordinal)
    $bytes = [Text.Encoding]::UTF8.GetBytes(($array -join "`n") + "`n")
    [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)).ToLowerInvariant()
}
function AssertInputs {
    foreach ($entry in $inputs.GetEnumerator()) {
        if ((Hash $entry.Key) -ne $entry.Value) { throw "Input changed: $($entry.Key)" }
    }
}
function Names([string]$dir, [string]$filter) {
    @(Get-ChildItem -LiteralPath $dir -File -Filter $filter | ForEach-Object { $_.Name })
}
if ($Timeline -and ($Movement -or -not $MatchedTaa)) { throw 'Timeline requires stationary matched TAA.' }
if ($Movement -and -not $MatchedTaa) { throw 'Movement requires matched TAA.' }
$replayName = if ($Movement) { 'r5_motion.imr' } else { 'r4_static.imr' }
function Arguments([string]$id) {
    $extra = if ($id.EndsWith('r')) { ' -r5' } else { '' }
    if ($Timeline) { $extra += ' -r4_stationary -r5_timeline' }
    if ($DebugLayer) { $extra += ' -dxdbg' }
    '-nodlssg' + $extra + ' -immersion_replay immersion_replay\' + $replayName + ' -start server(test/single/alife/load) client(localhost)'
}
if (($AExe -and -not $ARevision) -or ((-not $AExe) -and $ARevision)) { throw 'A exe and revision must be given together.' }
if (($BExe -and -not $BRevision) -or ((-not $BExe) -and $BRevision)) { throw 'B exe and revision must be given together.' }
if ($ARevision -and $ARevision -notmatch '^[0-9a-fA-F]{40}$') { throw 'Invalid A revision.' }
if ($BRevision -and $BRevision -notmatch '^[0-9a-fA-F]{40}$') { throw 'Invalid B revision.' }
$matchedTaa = $MatchedTaa.IsPresent
if ($matchedTaa -and -not $PSBoundParameters.ContainsKey('Order')) {
    $Order = '0s 0a 0r 1s 1a 1b 1r 2r 2b 2a 2s 3b 3s 3r 3a 4r 4a 4s 4b 5a 5r 5b 5s'.Split(' ')
}
if ($Order.Count -eq 0) { throw 'Order must not be empty.' }
foreach ($id in $Order) {
    if ($id -notmatch '^[0-9][abrs]$') { throw "Invalid run id: $id." }
    if ($id.EndsWith('s') -and -not $matchedTaa) { throw "Run id $id requires -MatchedTaa." }
}
$gamePath = Full $Game; $exePath = Full $Exe; $outputPath = Full $Output
$aExePath = if ($AExe) { Full $AExe } else { '' }
$bExePath = if ($BExe) { Full $BExe } else { '' }
if ((Inside $outputPath $gamePath) -or (Inside $gamePath $outputPath)) { throw 'Output and game paths must not overlap.' }
if (Test-Path -LiteralPath $outputPath) { throw 'Output must not already exist.' }
$parent = Split-Path -Parent $outputPath
if (-not (Test-Path -LiteralPath $parent -PathType Container)) { throw 'Output parent must exist.' }
NoLinks $parent
foreach ($p in @($gamePath, $exePath) + @($aExePath, $bExePath | Where-Object { $_ })) { NoLinks $p }
$lensScript = Full (Join-Path $PSScriptRoot '../frozen/lens_precision.py')
$gameVs = Join-Path $gamePath 'gamedata/shaders/r3/3dss_reticle.vs'
$gameGs = Join-Path $gamePath 'gamedata/shaders/r3/3dss_reticle.gs'
$gamePs = Join-Path $gamePath 'gamedata/shaders/r3/3dss_reticle.ps'
if ($matchedTaa) {
    foreach ($p in @($gameVs, $gameGs, $gamePs, $lensScript)) {
        if (-not (Test-Path -LiteralPath $p -PathType Leaf)) { throw "MatchedTaa input missing: $p" }
        NoLinks $p
    }
}
$engine = Join-Path $gamePath 'bin_x64/xrEngine.exe'
$profile = Join-Path $gamePath 'profile-before.ltx'
$userProfile = Join-Path $gamePath '_appdata_/user_ogsr.ltx'
$save = Join-Path $gamePath '_appdata_/savedgames/test.sav'
$installedImr = Join-Path $gamePath "_appdata_/immersion_replay/$replayName"
$imr = if ($Movement) { Join-Path $PSScriptRoot $replayName } else { $installedImr }
$logs = Join-Path $gamePath '_appdata_/logs'
$replays = Join-Path $gamePath '_appdata_/immersion_replay'
foreach ($p in @($engine, $profile, $userProfile, $save, $imr, $logs, $replays)) { NoLinks $p }
if ((Inside $exePath $gamePath) -or (Inside $exePath $outputPath)) { throw 'Default executable must be outside game and output.' }
if ($aExePath -and ((Inside $aExePath $gamePath) -or (Inside $aExePath $outputPath))) { throw 'A executable must be outside game and output.' }
if ($bExePath -and ((Inside $bExePath $gamePath) -or (Inside $bExePath $outputPath))) { throw 'B executable must be outside game and output.' }
if ($foreign = @(Get-Process xrEngine -ErrorAction SilentlyContinue)) { throw ('A renderer this script did not start is running (not stopped): ' + (($foreign | ForEach-Object { "pid=$($_.Id) path=$($_.Path) start=$(if ($_.StartTime) { $_.StartTime.ToString('o') })" }) -join '; ')) }
$inputs = [ordered]@{}
foreach ($p in @($exePath) + @($aExePath, $bExePath | Where-Object { $_ }) + @($profile, $save, $imr)) { $inputs[$p] = Hash $p }
$exeHash = $inputs[$exePath]; $profileHash = $inputs[$profile]; $saveHash = $inputs[$save]; $imrHash = $inputs[$imr]
$aExeHash = if ($aExePath) { $inputs[$aExePath] } else { $exeHash }
$bExeHash = if ($bExePath) { $inputs[$bExePath] } else { $exeHash }
$aRev = if ($ARevision) { $ARevision.ToLowerInvariant() } else { $Revision.ToLowerInvariant() }
$bRev = if ($BRevision) { $BRevision.ToLowerInvariant() } else { $Revision.ToLowerInvariant() }
$rRev = $Revision.ToLowerInvariant()
$contentHash = ContentHash
$taaBytes = $null
$taaProfileHash = ''
if ($matchedTaa) {
    # Latin-1 maps every byte to one character, preserving all non-ASCII bytes and line endings.
    $latin = [Text.Encoding]::Latin1
    $profileText = $latin.GetString([IO.File]::ReadAllBytes($profile))
    $taaPattern = '(?im)^([ \t]*r_aa_mode[ \t]+)st_opt_dlss(?=[ \t]*(?:;[^\r\n]*)?\r?$)'
    if ([regex]::Matches($profileText, '(?im)^[ \t]*r_aa_mode\b[^\r\n]*').Count -ne 1 -or [regex]::Matches($profileText, $taaPattern).Count -ne 1) { throw 'Expected exactly one r_aa_mode st_opt_dlss line.' }
    $taaBytes = $latin.GetBytes([regex]::Replace($profileText, $taaPattern, '${1}st_opt_taa'))
    $taaProfileHash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($taaBytes)).ToLowerInvariant()
}
if (-not $Execute) {
    if ($matchedTaa) { Write-Host "Dry run (matched TAA): output $outputPath; content SHA256 $contentHash; taa profile SHA256 $taaProfileHash" }
    else { Write-Host "Dry run: output $outputPath; content SHA256 $contentHash" }
    foreach ($id in $Order) {
        $arm = $id.Substring($id.Length - 1)
        $kind = if ($arm -eq 'r') { 'r5' } else { 'r4' }
        $src = if ($arm -eq 'a' -and $aExePath) { 'A' } elseif ($arm -eq 'b' -and $bExePath) { 'B' } else { 'default' }
        $shaderSet = if (-not $matchedTaa) { '' } elseif ($arm -eq 's') { 'stock' } else { 'precise' }
        Write-Host ("$id $kind $src $(Arguments $id) $shaderSet".TrimEnd())
    }
    return
}
$samplerPath = (Resolve-Path "$PSScriptRoot/sample_memory.ps1").Path
$marker = Join-Path $gamePath '.r4-disposable'
if (-not (Test-Path -LiteralPath $marker -PathType Leaf)) { throw 'Live execution requires game/.r4-disposable.' }
NoLinks $marker
[IO.Directory]::CreateDirectory($outputPath) | Out-Null
$originalEngine = [IO.File]::ReadAllBytes($engine)
$originalProfile = [IO.File]::ReadAllBytes($userProfile)
[IO.File]::WriteAllBytes((Join-Path $outputPath 'original-xrEngine.exe'), $originalEngine)
[IO.File]::WriteAllBytes((Join-Path $outputPath 'original-user_ogsr.ltx'), $originalProfile)
$taaProfilePath = ''
$stockDir = ''
$preciseDir = ''
$stockHashes = $null
$preciseHashes = $null
$originalVs = $null
$originalGs = $null
$originalPs = $null
if ($matchedTaa) {
    $stockDir = Join-Path $outputPath 'stock'
    $preciseDir = Join-Path $outputPath 'precise'
    [IO.Directory]::CreateDirectory($stockDir) | Out-Null
    $originalVs = [IO.File]::ReadAllBytes($gameVs)
    $originalGs = [IO.File]::ReadAllBytes($gameGs)
    $originalPs = [IO.File]::ReadAllBytes($gamePs)
    [IO.File]::WriteAllBytes((Join-Path $stockDir '3dss_reticle.vs'), $originalVs)
    [IO.File]::WriteAllBytes((Join-Path $stockDir '3dss_reticle.gs'), $originalGs)
    [IO.File]::WriteAllBytes((Join-Path $stockDir '3dss_reticle.ps'), $originalPs)
    $taaProfilePath = Join-Path $outputPath 'profile-taa.ltx'
    [IO.File]::WriteAllBytes($taaProfilePath, $taaBytes)
    & python -B $lensScript $preciseDir
    if ($LASTEXITCODE -ne 0) { throw 'lens_precision.py failed.' }
    $stockHashes = [ordered]@{ vs=(Hash (Join-Path $stockDir '3dss_reticle.vs')); gs=(Hash (Join-Path $stockDir '3dss_reticle.gs')); ps=(Hash (Join-Path $stockDir '3dss_reticle.ps')) }
    $preciseHashes = [ordered]@{ vs=(Hash (Join-Path $preciseDir '3dss_reticle.vs')); gs=(Hash (Join-Path $preciseDir '3dss_reticle.gs')); ps=(Hash (Join-Path $preciseDir '3dss_reticle.ps')) }
    if ($taaProfileHash -ne (Hash $taaProfilePath)) { throw 'Staged TAA profile mismatch.' }
}
try {
    foreach ($id in $Order) {
        AssertInputs
        $arm = $id.Substring($id.Length - 1)
        $source = if ($arm -eq 'a' -and $aExePath) { $aExePath } elseif ($arm -eq 'b' -and $bExePath) { $bExePath } else { $exePath }
        $expectedExe = if ($arm -eq 'a') { $aExeHash } elseif ($arm -eq 'b') { $bExeHash } else { $exeHash }
        $rev = if ($arm -eq 'a') { $aRev } elseif ($arm -eq 'b') { $bRev } else { $rRev }
        $usePrecise = $matchedTaa -and ($arm -ne 's')
        $stageProfile = if ($matchedTaa) { $taaProfilePath } else { $profile }
        $stageProfileHash = if ($matchedTaa) { $taaProfileHash } else { $profileHash }
        $stageShaders = if ($usePrecise) { $preciseHashes } elseif ($matchedTaa) { $stockHashes } else { $null }
        $runDir = Join-Path $outputPath $id
        if (Test-Path -LiteralPath $runDir) { throw "Duplicate run $id" }
        [IO.Directory]::CreateDirectory($runDir) | Out-Null
        $times = & $Lock -Owner "OGSR R5 / $id" -WaitSeconds 600 -Run {
            if ($foreign = @(Get-Process xrEngine,frozen11,frozen12,visibility11,visibility12 -ErrorAction SilentlyContinue)) { throw ('A renderer this script did not start is running (not stopped): ' + (($foreign | ForEach-Object { "pid=$($_.Id) path=$($_.Path) start=$(if ($_.StartTime) { $_.StartTime.ToString('o') })" }) -join '; ')) }
            $process = $null
            $createdReplay = $false
            try {
                if ($Movement) {
                    [IO.File]::Copy($imr, $installedImr, $false)
                    $createdReplay = $true
                    if ((Hash $installedImr) -ne $imrHash) { throw 'Movement replay changed.' }
                }
                Copy-Item -LiteralPath $source -Destination $engine -Force
                Copy-Item -LiteralPath $stageProfile -Destination $userProfile -Force
                if ($matchedTaa) {
                    $stageDir = if ($usePrecise) { $preciseDir } else { $stockDir }
                    Copy-Item -LiteralPath (Join-Path $stageDir '3dss_reticle.vs') -Destination $gameVs -Force
                    Copy-Item -LiteralPath (Join-Path $stageDir '3dss_reticle.gs') -Destination $gameGs -Force
                    Copy-Item -LiteralPath (Join-Path $stageDir '3dss_reticle.ps') -Destination $gamePs -Force
                }
                if ((Hash $engine) -ne $expectedExe -or (Hash $userProfile) -ne $stageProfileHash) { throw 'Installed executable or profile mismatch.' }
                if ($matchedTaa -and ((Hash $gameVs) -ne $stageShaders.vs -or (Hash $gameGs) -ne $stageShaders.gs -or (Hash $gamePs) -ne $stageShaders.ps)) { throw 'Installed shader mismatch.' }
                $beforeLogs = Names $logs 'xray*.log'; $beforeCsv = Names $replays '*.bench.csv'
                $started = [DateTimeOffset]::Now
                $process = Start-Process -FilePath $engine -ArgumentList (Arguments $id) -WorkingDirectory (Join-Path $gamePath 'bin_x64') -WindowStyle Hidden -PassThru
                if ($SampleMemory) {
                    & $samplerPath -GameProcess $process -OutputFile (Join-Path $runDir 'memory.csv')
                } elseif (-not $process.WaitForExit(90000)) {
                    $process.Kill()
                    $process.WaitForExit()
                    throw "$id timed out after 90 seconds."
                }
                $ended = [DateTimeOffset]::Now
                if ($process.ExitCode -ne 0) { throw "$id exited with code $($process.ExitCode)." }
                if ((Hash $engine) -ne $expectedExe) { throw "$id executable changed." }
                if ($matchedTaa -and ((Hash $gameVs) -ne $stageShaders.vs -or (Hash $gameGs) -ne $stageShaders.gs -or (Hash $gamePs) -ne $stageShaders.ps)) { throw "$id shader changed." }
                [pscustomobject]@{start=$started;end=$ended;logs=$beforeLogs;csv=$beforeCsv}
            } finally {
                if ($process -and -not $process.HasExited) { $process.Kill(); $process.WaitForExit() }
                try {
                    try { if ($createdReplay) { Remove-Item -LiteralPath $installedImr } }
                    finally { [IO.File]::WriteAllBytes($engine, $originalEngine) }
                } finally {
                    try { [IO.File]::WriteAllBytes($userProfile, $originalProfile) }
                    finally {
                        if ($matchedTaa) {
                            try { [IO.File]::WriteAllBytes($gameVs, $originalVs) }
                            finally {
                                try { [IO.File]::WriteAllBytes($gameGs, $originalGs) }
                                finally { [IO.File]::WriteAllBytes($gamePs, $originalPs) }
                            }
                        }
                    }
                }
            }
        }
        $started = $times.start; $ended = $times.end; $beforeLogs = $times.logs; $beforeCsv = $times.csv
        $newLogs = @(Get-ChildItem -LiteralPath $logs -File -Filter 'xray*.log' | Where-Object { $_.Name -notin $beforeLogs })
        $newCsv = @(Get-ChildItem -LiteralPath $replays -File -Filter '*.bench.csv' | Where-Object { $_.Name -notin $beforeCsv })
        if ($newLogs.Count -ne 1 -or $newCsv.Count -ne 1) { throw "$id did not produce exactly one new log and bench CSV." }
        NoLinks $newLogs[0].FullName; NoLinks $newCsv[0].FullName
        $paths = @(Select-String -LiteralPath $newLogs[0].FullName -Pattern '\[pip_bench\] replay started tag=\S+ fixed_dt=\S+ csv=(.+)$' | ForEach-Object { $_.Matches[0].Groups[1].Value.Trim() })
        if ($paths.Count -ne 1 -or -not (Full $paths[0]).Equals((Full $newCsv[0].FullName), [StringComparison]::OrdinalIgnoreCase)) { throw "$id logged CSV path mismatch." }
        AssertInputs
        Copy-Item -LiteralPath $newLogs[0].FullName -Destination (Join-Path $runDir 'game.log')
        Copy-Item -LiteralPath $newCsv[0].FullName -Destination (Join-Path $runDir $newCsv[0].Name)
        $meta = [ordered]@{ sampled_memory=[bool]$SampleMemory; id=$id; pressure=$null; revision=$rev; exe_sha256=$expectedExe; profile_sha256=$stageProfileHash; save_sha256=$saveHash; imr_sha256=$imrHash; content_sha256=$contentHash; args=(Arguments $id); started=$started.ToString('o'); ended=$ended.ToString('o'); exit=0; csv=$newCsv[0].Name; csv_sha256=(Hash (Join-Path $runDir $newCsv[0].Name)); log_sha256=(Hash (Join-Path $runDir 'game.log')) }
        if ($matchedTaa) { $meta['shaders'] = [ordered]@{ vs=$stageShaders.vs; gs=$stageShaders.gs; ps=$stageShaders.ps } }
        if ($Movement) {
            $motionName = $newCsv[0].Name.Replace('.bench.csv','.csv')
            $motionFile = Join-Path $replays $motionName
            NoLinks $motionFile
            Copy-Item -LiteralPath $motionFile -Destination (Join-Path $runDir $motionName)
            $meta['motion_sha256'] = Hash $motionFile
        }
        $meta | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $runDir 'run.json') -Encoding utf8NoBOM
    }
} finally {
    try { if ((ContentHash) -ne $contentHash) { throw 'Game content changed during the series.' } }
    finally {
        try { [IO.File]::WriteAllBytes($engine, $originalEngine) }
        finally {
            try { [IO.File]::WriteAllBytes($userProfile, $originalProfile) }
            finally {
                if ($matchedTaa) {
                    try { [IO.File]::WriteAllBytes($gameVs, $originalVs) }
                    finally {
                        try { [IO.File]::WriteAllBytes($gameGs, $originalGs) }
                        finally { [IO.File]::WriteAllBytes($gamePs, $originalPs) }
                    }
                }
            }
        }
    }
}
