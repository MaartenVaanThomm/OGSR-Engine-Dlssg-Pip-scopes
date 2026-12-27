[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Game,
    [Parameter(Mandatory)][string]$Output,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{40}$')][string]$Revision,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{64}$')][string]$ExeHash,
    [Parameter(Mandatory)][ValidateSet('control','cpu-detail')][string]$Mode,
    [ValidatePattern('^[0-9a-fA-F]{64}$')][string]$ExpectedContentHash,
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

function Names([string]$dir, [string]$filter) {
    @(Get-ChildItem -LiteralPath $dir -File -Filter $filter | ForEach-Object { $_.Name })
}
function AssertInputs {
    foreach ($entry in $inputs.GetEnumerator()) {
        NoLinks $entry.Key
        if ((Hash $entry.Key) -ne $entry.Value) { throw "Input changed: $($entry.Key)" }
    }
}
$gamePath = Full $Game; $outputPath = Full $Output
if ((Inside $outputPath $gamePath) -or (Inside $gamePath $outputPath)) { throw 'Output and game paths must not overlap.' }
if (Test-Path -LiteralPath $outputPath) { throw 'Output must not already exist.' }
$parent = Split-Path -Parent $outputPath
if (-not (Test-Path -LiteralPath $parent -PathType Container)) { throw 'Output parent must exist.' }
NoLinks $parent; NoLinks $gamePath
$engine = Join-Path $gamePath 'bin_x64/xrEngine.exe'
$profile = Join-Path $gamePath 'profile-before.ltx'
$userProfile = Join-Path $gamePath '_appdata_/user_ogsr.ltx'
$save = Join-Path $gamePath '_appdata_/savedgames/test.sav'
$imr = Join-Path $gamePath '_appdata_/immersion_replay/r4_static.imr'
$logs = Join-Path $gamePath '_appdata_/logs'
$replays = Join-Path $gamePath '_appdata_/immersion_replay'
foreach ($path in @($engine, $profile, $userProfile, $save, $imr, $logs, $replays)) { NoLinks $path }
if ($foreign = @(Get-Process xrEngine -ErrorAction SilentlyContinue)) { throw ('A renderer this script did not start is running (not stopped): ' + (($foreign | ForEach-Object { "pid=$($_.Id) path=$($_.Path) start=$(if ($_.StartTime) { $_.StartTime.ToString('o') })" }) -join '; ')) }
$inputs = [ordered]@{}
foreach ($path in @($engine, $profile, $save, $imr)) { $inputs[$path] = Hash $path }
if ($inputs[$engine] -ne $ExeHash.ToLowerInvariant()) { throw 'Installed executable hash does not match -ExeHash.' }
$contentHash = ContentHash
if ($ExpectedContentHash -and $contentHash -ne $ExpectedContentHash.ToLowerInvariant()) { throw 'Game content hash does not match -ExpectedContentHash.' }
# Latin-1 maps every byte to one character, preserving all non-ASCII bytes and line endings.
$bytes = [IO.File]::ReadAllBytes($profile)
$encoding = [Text.Encoding]::Latin1
$text = $encoding.GetString($bytes)
$pattern = '(?im)^([ \t]*r_mt_sun_draw[ \t]+)on(?=[ \t]*(?:;[^\r\n]*)?\r?$)'
$matches = [regex]::Matches($text, '(?im)^[ \t]*r_mt_sun_draw\b[^\r\n]*')
if ($matches.Count -ne 1 -or [regex]::Matches($text, $pattern).Count -ne 1) { throw 'Expected exactly one r_mt_sun_draw on line.' }
$inline = $encoding.GetBytes([regex]::Replace($text, $pattern, '${1}off'))
$inlineHash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($inline)).ToLowerInvariant()
$order = '0s 0i 1a 1b 2b 2a 3a 3b 4b 4a 5a 5b'.Split(' ')
$flags = if ($Mode -eq 'cpu-detail') { '-r4_cpu -r4_cpu_detail' } else { '' }
$command = "-nodlssg -r4_stationary $flags -immersion_replay immersion_replay\r4_static.imr -start server(test/single/alife/load) client(localhost)"
if (-not $Execute) {
    Write-Host "Dry run: output $outputPath; executable $($inputs[$engine]); content $contentHash; inline $inlineHash"
    foreach ($id in $order) { Write-Host "$id $command" }
    return
}
$marker = Join-Path $gamePath '.r4-disposable'
if (-not (Test-Path -LiteralPath $marker -PathType Leaf)) { throw 'Live execution requires game/.r4-disposable.' }
NoLinks $marker
[IO.Directory]::CreateDirectory($outputPath) | Out-Null
$originalProfile = [IO.File]::ReadAllBytes($userProfile)
[IO.File]::WriteAllBytes((Join-Path $outputPath 'original-user_ogsr.ltx'), $originalProfile)
[IO.File]::WriteAllBytes((Join-Path $outputPath 'inline.ltx'), $inline)
try {
    foreach ($id in $order) {
        AssertInputs
        if ($foreign = @(Get-Process xrEngine -ErrorAction SilentlyContinue)) { throw ('A renderer this script did not start is running (not stopped): ' + (($foreign | ForEach-Object { "pid=$($_.Id) path=$($_.Path) start=$(if ($_.StartTime) { $_.StartTime.ToString('o') })" }) -join '; ')) }
        NoLinks $userProfile
        $isInline = $id.EndsWith('b') -or $id -eq '0i'
        $armBytes = if ($isInline) { $inline } else { $bytes }
        $armHash = if ($isInline) { $inlineHash } else { $inputs[$profile] }
        [IO.File]::WriteAllBytes($userProfile, $armBytes)
        if ((Hash $userProfile) -ne $armHash) { throw 'Installed profile mismatch.' }
        $beforeLogs = Names $logs 'xray*.log'; $beforeCsv = Names $replays '*.bench.csv'
        $started = [DateTimeOffset]::Now
        $process = Start-Process -FilePath $engine -ArgumentList $command -WorkingDirectory (Join-Path $gamePath 'bin_x64') -WindowStyle Hidden -PassThru -Wait
        $ended = [DateTimeOffset]::Now
        if ($process.ExitCode -ne 0) { throw "$id exited with code $($process.ExitCode)." }
        $newLogs = @(Get-ChildItem -LiteralPath $logs -File -Filter 'xray*.log' | Where-Object { $_.Name -notin $beforeLogs })
        $newCsv = @(Get-ChildItem -LiteralPath $replays -File -Filter '*.bench.csv' | Where-Object { $_.Name -notin $beforeCsv })
        if ($newLogs.Count -ne 1 -or $newCsv.Count -ne 1) { throw "$id did not produce exactly one new log and bench CSV." }
        NoLinks $newLogs[0].FullName; NoLinks $newCsv[0].FullName; NoLinks $userProfile
        $paths = @(Select-String -LiteralPath $newLogs[0].FullName -Pattern '\[pip_bench\] replay started tag=\S+ fixed_dt=\S+ csv=(.+)$' | ForEach-Object { $_.Matches[0].Groups[1].Value.Trim() })
        if ($paths.Count -ne 1 -or -not (Full $paths[0]).Equals((Full $newCsv[0].FullName), [StringComparison]::OrdinalIgnoreCase)) { throw "$id logged CSV path mismatch." }
        AssertInputs
        Copy-Item -LiteralPath $newLogs[0].FullName -Destination (Join-Path $outputPath "$id-$($newLogs[0].Name)")
        Copy-Item -LiteralPath $newCsv[0].FullName -Destination (Join-Path $outputPath "$id-$($newCsv[0].Name)")
        Copy-Item -LiteralPath $userProfile -Destination (Join-Path $outputPath "$id-end.ltx")
        $meta = [ordered]@{ revision=$Revision.ToLowerInvariant(); mode=$id; command=$command; exe=$inputs[$engine]; profile=$armHash; save=$inputs[$save]; scenario=$inputs[$imr]; content_sha256=$contentHash; start=$started.ToString('o'); pid=$process.Id; exit=[int]$process.ExitCode; end=$ended.ToString('o') }
        $meta | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outputPath "$id.json") -Encoding utf8NoBOM
    }
} finally {
    try {
        if ((ContentHash) -ne $contentHash) { throw 'Game content changed during the series.' }
    } finally {
        NoLinks $userProfile
        [IO.File]::WriteAllBytes($userProfile, $originalProfile)
        if ((Hash $userProfile) -ne [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($originalProfile)).ToLowerInvariant()) { throw 'Original profile restoration failed; recovery copy is in output.' }
    }
}
