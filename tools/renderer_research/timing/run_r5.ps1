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
    foreach ($entry in $inputs.GetEnumerator()) {
        if ((Hash $entry.Key) -ne $entry.Value) { throw "Input changed: $($entry.Key)" }
    }
}
function Names([string]$dir, [string]$filter) {
    @(Get-ChildItem -LiteralPath $dir -File -Filter $filter | ForEach-Object { $_.Name })
}
function Arguments([string]$id) {
    $extra = if ($id.EndsWith('r')) { ' -r5' } else { '' }
    '-nodlssg' + $extra + ' -immersion_replay immersion_replay\r4_static.imr -start server(test/single/alife/load) client(localhost)'
}
if (($AExe -and -not $ARevision) -or ((-not $AExe) -and $ARevision)) { throw 'A exe and revision must be given together.' }
if (($BExe -and -not $BRevision) -or ((-not $BExe) -and $BRevision)) { throw 'B exe and revision must be given together.' }
if ($ARevision -and $ARevision -notmatch '^[0-9a-fA-F]{40}$') { throw 'Invalid A revision.' }
if ($BRevision -and $BRevision -notmatch '^[0-9a-fA-F]{40}$') { throw 'Invalid B revision.' }
if ($Order.Count -eq 0) { throw 'Order must not be empty.' }
foreach ($id in $Order) { if ($id -notmatch '^[0-9][abr]$') { throw "Invalid run id: $id." } }
$gamePath = Full $Game; $exePath = Full $Exe; $outputPath = Full $Output
$aExePath = if ($AExe) { Full $AExe } else { '' }
$bExePath = if ($BExe) { Full $BExe } else { '' }
if ((Inside $outputPath $gamePath) -or (Inside $gamePath $outputPath)) { throw 'Output and game paths must not overlap.' }
if (Test-Path -LiteralPath $outputPath) { throw 'Output must not already exist.' }
$parent = Split-Path -Parent $outputPath
if (-not (Test-Path -LiteralPath $parent -PathType Container)) { throw 'Output parent must exist.' }
NoLinks $parent
foreach ($p in @($gamePath, $exePath) + @($aExePath, $bExePath | Where-Object { $_ })) { NoLinks $p }
$engine = Join-Path $gamePath 'bin_x64/xrEngine.exe'
$profile = Join-Path $gamePath 'profile-before.ltx'
$userProfile = Join-Path $gamePath '_appdata_/user_ogsr.ltx'
$save = Join-Path $gamePath '_appdata_/savedgames/test.sav'
$imr = Join-Path $gamePath '_appdata_/immersion_replay/r4_static.imr'
$logs = Join-Path $gamePath '_appdata_/logs'
$replays = Join-Path $gamePath '_appdata_/immersion_replay'
foreach ($p in @($engine, $profile, $userProfile, $save, $imr, $logs, $replays)) { NoLinks $p }
if ((Inside $exePath $gamePath) -or (Inside $exePath $outputPath)) { throw 'Default executable must be outside game and output.' }
if ($aExePath -and ((Inside $aExePath $gamePath) -or (Inside $aExePath $outputPath))) { throw 'A executable must be outside game and output.' }
if ($bExePath -and ((Inside $bExePath $gamePath) -or (Inside $bExePath $outputPath))) { throw 'B executable must be outside game and output.' }
if (Get-Process -Name 'xrEngine' -ErrorAction SilentlyContinue) { throw 'An xrEngine process is already running.' }
$inputs = [ordered]@{}
foreach ($p in @($exePath) + @($aExePath, $bExePath | Where-Object { $_ }) + @($profile, $save, $imr)) { $inputs[$p] = Hash $p }
$exeHash = $inputs[$exePath]; $profileHash = $inputs[$profile]; $saveHash = $inputs[$save]; $imrHash = $inputs[$imr]
$aExeHash = if ($aExePath) { $inputs[$aExePath] } else { $exeHash }
$bExeHash = if ($bExePath) { $inputs[$bExePath] } else { $exeHash }
$aRev = if ($ARevision) { $ARevision.ToLowerInvariant() } else { $Revision.ToLowerInvariant() }
$bRev = if ($BRevision) { $BRevision.ToLowerInvariant() } else { $Revision.ToLowerInvariant() }
$rRev = $Revision.ToLowerInvariant()
$contentHash = ContentHash
if (-not $Execute) {
    Write-Host "Dry run: output $outputPath; content SHA256 $contentHash"
    foreach ($id in $Order) {
        $arm = $id.Substring($id.Length - 1)
        $kind = if ($arm -eq 'r') { 'r5' } else { 'r4' }
        $src = if ($arm -eq 'a' -and $aExePath) { 'A' } elseif ($arm -eq 'b' -and $bExePath) { 'B' } else { 'default' }
        Write-Host "$id $kind $src $(Arguments $id)"
    }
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
    foreach ($id in $Order) {
        AssertInputs
        $arm = $id.Substring($id.Length - 1)
        $source = if ($arm -eq 'a' -and $aExePath) { $aExePath } elseif ($arm -eq 'b' -and $bExePath) { $bExePath } else { $exePath }
        $expectedExe = if ($arm -eq 'a') { $aExeHash } elseif ($arm -eq 'b') { $bExeHash } else { $exeHash }
        $rev = if ($arm -eq 'a') { $aRev } elseif ($arm -eq 'b') { $bRev } else { $rRev }
        $times = & $Lock -Owner "OGSR R5 / $id" -WaitSeconds 600 -Run {
            if (Get-Process xrEngine,frozen11,frozen12,visibility11,visibility12 -ErrorAction SilentlyContinue) { throw 'Renderer busy' }
            try {
                Copy-Item -LiteralPath $source -Destination $engine -Force
                Copy-Item -LiteralPath $profile -Destination $userProfile -Force
                if ((Hash $engine) -ne $expectedExe -or (Hash $userProfile) -ne $profileHash) { throw 'Installed executable or profile mismatch.' }
                $beforeLogs = Names $logs 'xray*.log'; $beforeCsv = Names $replays '*.bench.csv'
                $started = [DateTimeOffset]::Now
                $process = Start-Process -FilePath $engine -ArgumentList (Arguments $id) -WorkingDirectory (Join-Path $gamePath 'bin_x64') -WindowStyle Hidden -PassThru
                if (-not $process.WaitForExit(90000)) {
                    $process.Kill($true)
                    $process.WaitForExit()
                    throw "$id timed out after 90 seconds."
                }
                $ended = [DateTimeOffset]::Now
                if ($process.ExitCode -ne 0) { throw "$id exited with code $($process.ExitCode)." }
                if ((Hash $engine) -ne $expectedExe) { throw "$id executable changed." }
                [pscustomobject]@{start=$started;end=$ended;logs=$beforeLogs;csv=$beforeCsv}
            } finally { try { [IO.File]::WriteAllBytes($engine, $originalEngine) } finally { [IO.File]::WriteAllBytes($userProfile, $originalProfile) } }
        }
        $started = $times.start; $ended = $times.end; $beforeLogs = $times.logs; $beforeCsv = $times.csv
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
        $meta = [ordered]@{ id=$id; pressure=$null; revision=$rev; exe_sha256=$expectedExe; profile_sha256=$profileHash; save_sha256=$saveHash; imr_sha256=$imrHash; content_sha256=$contentHash; args=(Arguments $id); started=$started.ToString('o'); ended=$ended.ToString('o'); exit=0; csv=$newCsv[0].Name; csv_sha256=(Hash (Join-Path $runDir $newCsv[0].Name)); log_sha256=(Hash (Join-Path $runDir 'game.log')) }
        $meta | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $runDir 'run.json') -Encoding utf8NoBOM
    }
} finally {
    try { if ((ContentHash) -ne $contentHash) { throw 'Game content changed during the series.' } }
    finally { try { [IO.File]::WriteAllBytes($engine, $originalEngine) } finally { [IO.File]::WriteAllBytes($userProfile, $originalProfile) } }
}
