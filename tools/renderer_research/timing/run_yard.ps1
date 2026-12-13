# Standalone R5 yard timing series. Adapted from the run_r5.ps1 serial
# pattern: dry run by default, one disposable install, one shared T3 lock
# held for the whole launch, restore exe/profile/env in finally.
#
# Differences from run_r5.ps1 (deliberate):
# - No replay (.imr), no save (.sav), no fixed bench CSV.
# - No large game-content hash scan: the yard scene is compiled into the
#   exe, so provenance is exe + profile-before.ltx + archived game.log.
# - Per-run pixel dumps in test mode: OGSR_R5_PIXELS points at the
#   '<runDir>/image' prefix, exe writes '<prefix>.40.rgba',
#   '<prefix>.120.rgba', '<prefix>.220.rgba'.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Game,
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{40}$')][string]$Revision,
    [Parameter(Mandatory)][string]$Output,
    [Parameter(Mandatory)][ValidateSet('test', 'bench')][string]$Mode,
    [string]$Order = '',
    [string]$Lock = "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1",
    [switch]$DebugLayer,
    [switch]$Execute
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$BenchDefault = '0a,0r,1a,1b,1r,2r,2b,2a,3b,3a,3r,4r,4a,4b,5a,5r,5b'
$TestDefault = '0a,0r'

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
function Names([string]$dir, [string]$filter) {
    @(Get-ChildItem -LiteralPath $dir -File -Filter $filter | ForEach-Object { $_.Name })
}
function Arguments([string]$id) {
    $render = if ($id.EndsWith('r')) { '-r5' } else { '-r4' }
    $yard = if ($Mode -eq 'test') { '-r5_yard_test' } else { '-r5_yard_bench' }
    $dbg = if ($DebugLayer) { ' -dxdbg' } else { '' }
    "-nodlssg $yard $render$dbg"
}

if ($DebugLayer -and $Mode -ne 'test') { throw '-DebugLayer is only supported in test mode.' }

$ids = if ([string]::IsNullOrWhiteSpace($Order)) {
    if ($Mode -eq 'test') { $TestDefault } else { $BenchDefault }
} else { $Order }
$ids = @($ids.Split(',') | ForEach-Object { $_.Trim() } | Where-Object { $_ })
if ($ids.Count -eq 0) { throw 'Order must not be empty.' }
foreach ($id in $ids) { if ($id -notmatch '^[0-9][abr]$') { throw "Invalid run id: $id." } }

$gamePath = Full $Game; $exePath = Full $Exe; $outputPath = Full $Output
if ((Inside $outputPath $gamePath) -or (Inside $gamePath $outputPath)) { throw 'Output and game paths must not overlap.' }
if (Test-Path -LiteralPath $outputPath) { throw 'Output must not already exist.' }
$parent = Split-Path -Parent $outputPath
if (-not (Test-Path -LiteralPath $parent -PathType Container)) { throw 'Output parent must exist.' }
NoLinks $parent
foreach ($p in @($gamePath, $exePath)) { NoLinks $p }
$engine = Join-Path $gamePath 'bin_x64/xrEngine.exe'
$profile = Join-Path $gamePath 'profile-before.ltx'
$userProfile = Join-Path $gamePath '_appdata_/user_ogsr.ltx'
$logs = Join-Path $gamePath '_appdata_/logs'
foreach ($p in @($engine, $profile, $userProfile, $logs)) { NoLinks $p }
if ((Inside $exePath $gamePath) -or (Inside $exePath $outputPath)) { throw 'Executable must be outside game and output.' }
if (Get-Process -Name 'xrEngine' -ErrorAction SilentlyContinue) { throw 'An xrEngine process is already running.' }
$inputs = [ordered]@{}
foreach ($p in @($exePath, $profile)) { $inputs[$p] = Hash $p }
$exeHash = $inputs[$exePath]; $profileHash = $inputs[$profile]
$rev = $Revision.ToLowerInvariant()

function AssertInputs {
    foreach ($entry in $inputs.GetEnumerator()) {
        if ((Hash $entry.Key) -ne $entry.Value) { throw "Input changed: $($entry.Key)" }
    }
}

if (-not $Execute) {
    Write-Host "Dry run: output $outputPath; mode $Mode"
    foreach ($id in $ids) {
        $extra = if ($Mode -eq 'test') { " pixels=$outputPath/$id/image.{40,120,220}.rgba" } else { '' }
        Write-Host "$id $(Arguments $id)$extra"
    }
    return
}

$marker = Join-Path $gamePath '.r4-disposable'
if (-not (Test-Path -LiteralPath $marker -PathType Leaf)) { throw 'Live execution requires game/.r4-disposable.' }
NoLinks $marker
[IO.Directory]::CreateDirectory($outputPath) | Out-Null
$hadPixels = $false
$oldPixels = $null
if (Test-Path Env:OGSR_R5_PIXELS) { $hadPixels = $true; $oldPixels = $env:OGSR_R5_PIXELS }

& $Lock -Owner "OGSR yard / $Mode" -WaitSeconds 600 -Run {
    $originalEngine = [IO.File]::ReadAllBytes($engine)
    $originalProfile = [IO.File]::ReadAllBytes($userProfile)
    try {
        foreach ($id in $ids) {
            AssertInputs
            if (Get-Process -Name 'xrEngine' -ErrorAction SilentlyContinue) { throw 'Renderer busy' }
            $runDir = Join-Path $outputPath $id
            if (Test-Path -LiteralPath $runDir) { throw "$id output already exists." }
            [IO.Directory]::CreateDirectory($runDir) | Out-Null
            $pixelsPrefix = Join-Path $runDir 'image'
            $beforeLogs = @()
            $started = [DateTimeOffset]::Now
            $ended = $started
            $process = $null
            try {
                Copy-Item -LiteralPath $exePath -Destination $engine -Force
                Copy-Item -LiteralPath $profile -Destination $userProfile -Force
                if ((Hash $engine) -ne $exeHash -or (Hash $userProfile) -ne $profileHash) { throw 'Installed executable or profile mismatch.' }
                if ($Mode -eq 'test') {
                    $env:OGSR_R5_PIXELS = $pixelsPrefix
                } elseif ($hadPixels) {
                    Remove-Item Env:OGSR_R5_PIXELS -ErrorAction SilentlyContinue
                }
                $beforeLogs = Names $logs 'xray*.log'
                $started = [DateTimeOffset]::Now; $ended = $started
                $process = Start-Process -FilePath $engine -ArgumentList (Arguments $id) -WorkingDirectory (Join-Path $gamePath 'bin_x64') -WindowStyle Hidden -PassThru
                $exited = $process.WaitForExit(90000)
                $ended = [DateTimeOffset]::Now
                if (-not $exited) {
                    try { $process.Kill() } catch { }
                    $process.WaitForExit(10000) | Out-Null
                    throw "$id timed out after 90s."
                }
                if ($process.ExitCode -ne 0) { throw "$id exited with code $($process.ExitCode)." }
                if ((Hash $engine) -ne $exeHash) { throw "$id executable changed." }
                AssertInputs
                $newLogs = @(Get-ChildItem -LiteralPath $logs -File -Filter 'xray*.log' | Where-Object { $_.Name -notin $beforeLogs })
                if ($newLogs.Count -ne 1) { throw "$id did not produce exactly one new log." }
                NoLinks $newLogs[0].FullName
                Copy-Item -LiteralPath $newLogs[0].FullName -Destination (Join-Path $runDir 'game.log')
                $logHash = Hash (Join-Path $runDir 'game.log')
                if (-not (Select-String -LiteralPath (Join-Path $runDir 'game.log') -Pattern 'R5YARD.*end.*frames=360')) { throw "$id missing R5YARD end frames=360." }
                if ($Mode -eq 'test') {
                    foreach ($frame in @('40', '120', '220')) {
                        if (-not (Test-Path -LiteralPath "$pixelsPrefix.$frame.rgba" -PathType Leaf)) { throw "$id missing image.$frame.rgba." }
                    }
                }
                $meta = [ordered]@{ id = $id; revision = $rev; exe_sha256 = $exeHash; profile_sha256 = $profileHash; log_sha256 = $logHash; started = $started.ToString('o'); ended = $ended.ToString('o'); exit = 0; args = (Arguments $id) }
                $meta | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $runDir 'run.json') -Encoding utf8NoBOM
            } catch {
                $failure = $_.Exception.Message
                try {
                    $stray = @(Get-ChildItem -LiteralPath $logs -File -Filter 'xray*.log' | Where-Object { $_.Name -notin $beforeLogs })
                    if ($stray.Count -ge 1 -and -not (Test-Path -LiteralPath (Join-Path $runDir 'game.log'))) {
                        Copy-Item -LiteralPath $stray[0].FullName -Destination (Join-Path $runDir 'game.log') -ErrorAction SilentlyContinue
                    }
                } catch { }
                $logHash = $null
                if (Test-Path -LiteralPath (Join-Path $runDir 'game.log')) { $logHash = Hash (Join-Path $runDir 'game.log') }
                $exitCode = 1
                try { if ($process -and $process.HasExited) { $exitCode = $process.ExitCode } } catch { }
                $meta = [ordered]@{ id = $id; revision = $rev; exe_sha256 = $exeHash; profile_sha256 = $profileHash; log_sha256 = $logHash; started = $started.ToString('o'); ended = $ended.ToString('o'); exit = $exitCode; args = (Arguments $id) }
                $meta | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $runDir 'run.json') -Encoding utf8NoBOM
                throw "$id failed: $failure"
            } finally {
                try { [IO.File]::WriteAllBytes($engine, $originalEngine) } finally { [IO.File]::WriteAllBytes($userProfile, $originalProfile) }
            }
        }
    } finally {
        try { [IO.File]::WriteAllBytes($engine, $originalEngine) } finally { [IO.File]::WriteAllBytes($userProfile, $originalProfile) }
        if ($hadPixels) { $env:OGSR_R5_PIXELS = $oldPixels } else { Remove-Item Env:OGSR_R5_PIXELS -ErrorAction SilentlyContinue }
    }
}
