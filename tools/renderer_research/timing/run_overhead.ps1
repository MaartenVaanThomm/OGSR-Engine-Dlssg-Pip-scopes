[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Game,
    [Parameter(Mandatory)][string]$CleanExe,
    [Parameter(Mandatory)][string]$HookExe,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{40}$')][string]$CleanRevision,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{40}$')][string]$HookRevision,
    [Parameter(Mandatory)][string]$Output,
    [switch]$Execute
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
    if ((Hash $cleanPath) -ne $cleanHash -or (Hash $hookPath) -ne $hookHash -or
        (Hash $profile) -ne $profileHash -or (Hash $save) -ne $saveHash -or (Hash $imr) -ne $imrHash) { throw 'Input identity changed.' }
}
function Names([string]$dir, [string]$filter) {
    @(Get-ChildItem -LiteralPath $dir -File -Filter $filter | ForEach-Object { $_.Name })
}
function Arguments([string]$id) {
    $mode = $id.Substring($id.Length - 1)
    $extra = switch ($mode) { 'd' { ' -r4_stationary' } 'q' { ' -r4_stationary -r4_capture -r4_capture_pip_window' } 's' { ' -r4_stationary -r4_capture -r4_capture_pip_window -r4_gap -r4_sun' } default { '' } }
    '-nodlssg' + $extra + ' -immersion_replay immersion_replay\r4_static.imr -start server(test/single/alife/load) client(localhost)'
}
$gamePath = Full $Game; $cleanPath = Full $CleanExe; $hookPath = Full $HookExe; $outputPath = Full $Output
$order = '0a 0c 1a 1b 1c 1d 1q 1s 2s 2q 2d 2c 2b 2a 3c 3a 3s 3q 3b 3d 4d 4b 4q 4s 4a 4c 5b 5q 5a 5c 5d 5s'.Split(' ')
if ((Inside $outputPath $gamePath) -or (Inside $gamePath $outputPath)) { throw 'Output and game paths must not overlap.' }
if (Test-Path -LiteralPath $outputPath) { throw 'Output must not already exist.' }
$parent = Split-Path -Parent $outputPath
if (-not (Test-Path -LiteralPath $parent -PathType Container)) { throw 'Output parent must exist.' }
NoLinks $parent
foreach ($p in @($gamePath, $cleanPath, $hookPath)) { NoLinks $p }
$engine = Join-Path $gamePath 'bin_x64/xrEngine.exe'
$profile = Join-Path $gamePath 'profile-before.ltx'
$userProfile = Join-Path $gamePath '_appdata_/user_ogsr.ltx'
$save = Join-Path $gamePath '_appdata_/savedgames/test.sav'
$imr = Join-Path $gamePath '_appdata_/immersion_replay/r4_static.imr'
$logs = Join-Path $gamePath '_appdata_/logs'
$replays = Join-Path $gamePath '_appdata_/immersion_replay'
foreach ($p in @($engine, $profile, $userProfile, $save, $imr, $logs, $replays)) { NoLinks $p }
if ((Inside $cleanPath $gamePath) -or (Inside $hookPath $gamePath) -or (Inside $cleanPath $outputPath) -or (Inside $hookPath $outputPath)) { throw 'Input executables must be outside game and output.' }
if ($foreign = @(Get-Process xrEngine -ErrorAction SilentlyContinue)) { throw ('A renderer this script did not start is running (not stopped): ' + (($foreign | ForEach-Object { "pid=$($_.Id) path=$($_.Path) start=$(if ($_.StartTime) { $_.StartTime.ToString('o') })" }) -join '; ')) }
$cleanHash = Hash $cleanPath; $hookHash = Hash $hookPath; $profileHash = Hash $profile; $saveHash = Hash $save; $imrHash = Hash $imr
$contentHash = ContentHash
if (-not $Execute) {
    Write-Host "Dry run: output $outputPath; content SHA256 $contentHash"
    foreach ($id in $order) { Write-Host "$id $(if ($id.EndsWith('a') -or $id.EndsWith('b')) { 'clean' } else { 'hook' }) $(Arguments $id)" }
    return
}
$marker = Join-Path $gamePath '.r4-disposable'
if (-not (Test-Path -LiteralPath $marker -PathType Leaf)) { throw 'Live execution requires game/.r4-disposable.' }
NoLinks $marker
[IO.Directory]::CreateDirectory($outputPath) | Out-Null
$originalEngine = [IO.File]::ReadAllBytes($engine)
$originalProfile = [IO.File]::ReadAllBytes($userProfile)
[IO.File]::WriteAllBytes((Join-Path $outputPath 'original-xrEngine.exe'), $originalEngine)
[IO.File]::WriteAllBytes((Join-Path $outputPath 'original-user_ogsr.ltx'), $originalProfile)
try {
    foreach ($id in $order) {
        AssertInputs
        if ($foreign = @(Get-Process xrEngine -ErrorAction SilentlyContinue)) { throw ('A renderer this script did not start is running (not stopped): ' + (($foreign | ForEach-Object { "pid=$($_.Id) path=$($_.Path) start=$(if ($_.StartTime) { $_.StartTime.ToString('o') })" }) -join '; ')) }
        $isClean = $id.EndsWith('a') -or $id.EndsWith('b')
        $source = if ($isClean) { $cleanPath } else { $hookPath }
        $expectedExe = if ($isClean) { $cleanHash } else { $hookHash }
        Copy-Item -LiteralPath $source -Destination $engine -Force
        Copy-Item -LiteralPath $profile -Destination $userProfile -Force
        if ((Hash $engine) -ne $expectedExe -or (Hash $userProfile) -ne $profileHash) { throw 'Installed executable or profile mismatch.' }
        $beforeLogs = Names $logs 'xray*.log'; $beforeCsv = Names $replays '*.bench.csv'
        $started = [DateTimeOffset]::Now
        $process = Start-Process -FilePath $engine -ArgumentList (Arguments $id) -WorkingDirectory (Join-Path $gamePath 'bin_x64') -WindowStyle Hidden -PassThru -Wait
        $ended = [DateTimeOffset]::Now
        if ($process.ExitCode -ne 0) { throw "$id exited with code $($process.ExitCode)." }
        $newLogs = @(Get-ChildItem -LiteralPath $logs -File -Filter 'xray*.log' | Where-Object { $_.Name -notin $beforeLogs })
        $newCsv = @(Get-ChildItem -LiteralPath $replays -File -Filter '*.bench.csv' | Where-Object { $_.Name -notin $beforeCsv })
        if ($newLogs.Count -ne 1 -or $newCsv.Count -ne 1) { throw "$id did not produce exactly one new log and bench CSV." }
        NoLinks $newLogs[0].FullName; NoLinks $newCsv[0].FullName
        $paths = @(Select-String -LiteralPath $newLogs[0].FullName -Pattern '\[pip_bench\] replay started tag=\S+ fixed_dt=\S+ csv=(.+)$' | ForEach-Object { $_.Matches[0].Groups[1].Value.Trim() })
        if ($paths.Count -ne 1 -or -not (Full $paths[0]).Equals((Full $newCsv[0].FullName), [StringComparison]::OrdinalIgnoreCase)) { throw "$id logged CSV path mismatch." }
        AssertInputs
        if ((Hash $engine) -ne $expectedExe) { throw "$id executable changed." }
        $runDir = Join-Path $outputPath $id; [IO.Directory]::CreateDirectory($runDir) | Out-Null
        Copy-Item -LiteralPath $newLogs[0].FullName -Destination (Join-Path $runDir 'game.log')
        Copy-Item -LiteralPath $newCsv[0].FullName -Destination (Join-Path $runDir $newCsv[0].Name)
        $meta = [ordered]@{ id=$id; revision=$(if ($isClean) { $CleanRevision.ToLowerInvariant() } else { $HookRevision.ToLowerInvariant() }); exe_sha256=$expectedExe; profile_sha256=$profileHash; save_sha256=$saveHash; imr_sha256=$imrHash; content_sha256=$contentHash; args=(Arguments $id); started=$started.ToString('o'); ended=$ended.ToString('o'); exit=0; csv=$newCsv[0].Name; csv_sha256=(Hash (Join-Path $runDir $newCsv[0].Name)); log_sha256=(Hash (Join-Path $runDir 'game.log')) }
        $meta | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $runDir 'run.json') -Encoding utf8NoBOM
    }
} finally {
    try { if ((ContentHash) -ne $contentHash) { throw 'Game content changed during the series.' } } finally { try { [IO.File]::WriteAllBytes($engine, $originalEngine) } finally { [IO.File]::WriteAllBytes($userProfile, $originalProfile) } }
}
