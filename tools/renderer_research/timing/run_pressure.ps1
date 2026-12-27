[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Game,
    [Parameter(Mandatory)][string]$CleanExe,
    [Parameter(Mandatory)][string]$HookExe,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{40}$')][string]$CleanRevision,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{40}$')][string]$HookRevision,
    [Parameter(Mandatory)][string]$Output,
    [Parameter(Mandatory)][string]$BaselineManifest,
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
    $extra = if ($id[1] -in 'a','b') { '' } else { ' -r4_stationary' }
    "-nodlssg$extra -immersion_replay immersion_replay\r4_static.imr -start server(test/single/alife/load) client(localhost)"
}
$gamePath = Full $Game; $cleanPath = Full $CleanExe; $hookPath = Full $HookExe; $outputPath = Full $Output
$order = '0a 01 1a 11 12 14 18 1b 2b 28 24 22 21 2a 32 34 3a 3b 38 31 41 48 4b 4a 44 42 54 52 5b 51 5a 58'.Split(' ')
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

$cleanHash = Hash $cleanPath; $hookHash = Hash $hookPath; $profileHash = Hash $profile; $saveHash = Hash $save; $imrHash = Hash $imr
$contentHash = ContentHash
$prior=Get-Content -LiteralPath $BaselineManifest -Raw | ConvertFrom-Json
if($prior.content_sha256 -ne $contentHash -or $prior.imr_sha256 -ne $imrHash -or $prior.profile_sha256 -ne $profileHash -or $prior.save_sha256 -ne $saveHash){throw 'baseline changed'}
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
$savedPressure = $env:OGSR_R4_DENSITY
try {
    foreach ($id in $order) {
        AssertInputs

        $isClean = $id.EndsWith('a') -or $id.EndsWith('b')
        $source = if ($isClean) { $cleanPath } else { $hookPath }
        $expectedExe = if ($isClean) { $cleanHash } else { $hookHash }

        $inputProfile = Join-Path $outputPath "$id.ltx"
        $data = [IO.File]::ReadAllBytes($profile)
        [IO.File]::WriteAllBytes($inputProfile,$data)
        $inputHash=Hash $inputProfile
        $times = & "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "OGSR R5 / $id" -WaitSeconds 600 -Run {
            if ($foreign = @(Get-Process xrEngine,frozen11,frozen12,visibility11,visibility12 -ErrorAction SilentlyContinue)) { throw ('A renderer this script did not start is running (not stopped): ' + (($foreign | ForEach-Object { "pid=$($_.Id) path=$($_.Path) start=$(if ($_.StartTime) { $_.StartTime.ToString('o') })" }) -join '; ')) }
            try {
                Copy-Item -LiteralPath $source -Destination $engine -Force
                Copy-Item -LiteralPath $inputProfile -Destination $userProfile -Force
                if ((Hash $engine) -ne $expectedExe -or (Hash $userProfile) -ne $inputHash) { throw 'Installed executable or profile mismatch.' }
                $beforeLogs = Names $logs 'xray*.log'; $beforeCsv = Names $replays '*.bench.csv'
                $env:OGSR_R4_DENSITY = if ($isClean) { $null } else { $id.Substring(1) }; $started = [DateTimeOffset]::Now
                $process = Start-Process -FilePath $engine -ArgumentList (Arguments $id) -WorkingDirectory (Join-Path $gamePath 'bin_x64') -WindowStyle Hidden -PassThru -Wait
                $ended = [DateTimeOffset]::Now
                if ($process.ExitCode -ne 0) { throw "$id exited with code $($process.ExitCode)." }
                if ((Hash $engine) -ne $expectedExe) { throw 'Installed executable changed.' }
                [pscustomobject]@{start=$started;end=$ended;logs=$beforeLogs;csv=$beforeCsv}
            } finally {
                try { [IO.File]::WriteAllBytes($engine, $originalEngine) }
                finally { [IO.File]::WriteAllBytes($userProfile, $originalProfile) }
            }
        }
        $started=$times.start; $ended=$times.end; $beforeLogs=$times.logs; $beforeCsv=$times.csv
        $newLogs = @(Get-ChildItem -LiteralPath $logs -File -Filter 'xray*.log' | Where-Object { $_.Name -notin $beforeLogs })
        $newCsv = @(Get-ChildItem -LiteralPath $replays -File -Filter '*.bench.csv' | Where-Object { $_.Name -notin $beforeCsv })
        if ($newLogs.Count -ne 1 -or $newCsv.Count -ne 1) { throw "$id did not produce exactly one new log and bench CSV." }
        NoLinks $newLogs[0].FullName; NoLinks $newCsv[0].FullName
        $paths = @(Select-String -LiteralPath $newLogs[0].FullName -Pattern '\[pip_bench\] replay started tag=\S+ fixed_dt=\S+ csv=(.+)$' | ForEach-Object { $_.Matches[0].Groups[1].Value.Trim() })
        if ($paths.Count -ne 1 -or -not (Full $paths[0]).Equals((Full $newCsv[0].FullName), [StringComparison]::OrdinalIgnoreCase)) { throw "$id logged CSV path mismatch." }
        AssertInputs

        $runDir = Join-Path $outputPath $id; [IO.Directory]::CreateDirectory($runDir) | Out-Null
        Copy-Item -LiteralPath $newLogs[0].FullName -Destination (Join-Path $runDir 'game.log')
        Copy-Item -LiteralPath $newCsv[0].FullName -Destination (Join-Path $runDir $newCsv[0].Name)
        $meta = [ordered]@{ id=$id; pressure=$env:OGSR_R4_DENSITY; revision=$(if ($isClean) { $CleanRevision.ToLowerInvariant() } else { $HookRevision.ToLowerInvariant() }); exe_sha256=$expectedExe; profile_sha256=$inputHash; save_sha256=$saveHash; imr_sha256=$imrHash; content_sha256=$contentHash; args=(Arguments $id); started=$started.ToString('o'); ended=$ended.ToString('o'); exit=0; csv=$newCsv[0].Name; csv_sha256=(Hash (Join-Path $runDir $newCsv[0].Name)); log_sha256=(Hash (Join-Path $runDir 'game.log')) }
        $meta | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $runDir 'run.json') -Encoding utf8NoBOM
    }
} finally {
    $env:OGSR_R4_DENSITY = $savedPressure
    if ((ContentHash) -ne $contentHash) { throw "Game content changed during the series." }
}
