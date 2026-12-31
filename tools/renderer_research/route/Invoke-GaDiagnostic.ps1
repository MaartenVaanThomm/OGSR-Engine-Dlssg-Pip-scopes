#requires -Version 7.0
# N8 M1 part 11 GA paired runner (Muse Wonder). Adapted from
# E:\BzExcluded\R5\Build\native-N0-20261213\n7-live.ps1, but runs on an isolated
# writable copy of the GA install: the historical fixture is never
# written. The R5 diagnostic runner restores staged inputs after
# each launch; each run separately under the T3 test lock.
# Derived from N8D R1 (GLM 5.3 Flash). Diagnostic prefixes by GPT-6.3 Astra.
# See README.md. Only the original full campaign can qualify a milestone.
param(
    [Parameter(Mandatory)][ValidatePattern('^[a-z0-9][a-z0-9_-]{0,31}$')][string]$Tag,
    [Parameter(Mandatory)][string]$Exe,
    [ValidateSet('Early','Turn','Walk','Acceptance')][string]$Through = 'Acceptance',
    [ValidatePattern('^[1-9][0-9]{0,3}(,[1-9][0-9]{0,3})*$')][string]$Frames = '250,251',
    [switch]$DxDbg,
    [switch]$DryRun
)
$ErrorActionPreference = 'Stop'
$gaCopy = 'D:\BzExcluded\R5\GA'
$scratchRoot = 'D:\BzExcluded\R5\GQ'
# Keep only the engine command line short. Never create drive-root paths.
function Assert-ShortPaths {
    foreach ($alias in 'D:\GA','D:\GQ') {
        $link = Get-Item -LiteralPath $alias -Force
        $expected = if ($alias -eq 'D:\GA') { $gaCopy } else { $scratchRoot }
        if ($link.LinkType -ne 'Junction' -or $link.Target -ne $expected -or
            ((Get-Item -LiteralPath $expected -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Unexpected GA diagnostic path $alias"
        }
    }
}
Assert-ShortPaths
$launchGame = 'D:\GA\bin_x64\xrEngine.exe'
$OutRoot = 'D:\BzExcluded\R5\R5-Scratch\DX12'
$Mode = 'r5'
$last = ($Frames.Split(',') | ForEach-Object { [int]$_ } | Measure-Object -Maximum).Maximum
if ($last -gt 1900) { throw 'Frame outside Cordon replay' }
$length = if ($Through -eq 'Early' -and $last -le 260) { 'short' }
          elseif ($Through -in 'Early','Turn' -and $last -le 530) { 'medium' }
          else { 'full' }
$end = @{short=300; medium=560; full=1910}[$length]
$routeHash = @{
    short='8EA5D13A22DD67F9073310FE9E441B41A8D560255927E5BEE21A3D8FB5AC2B80'
    medium='DA4F34A70B905E79AE96B87F08A9047D7D04F2B17AB1B009B049925C9946E1FA'
    full='D621CBF130B432B4187E5F1290F7CFDFDBFF382FE7827C7D18963FE29919821E'
}[$length]
$Exe = (Get-Item -LiteralPath $Exe -ErrorAction Stop).FullName
$n = 'E:\BzExcluded\R5\Build\native-N0-20261213'
# Require a local fixed D: or E: install with no linked path components.
if (-not [IO.Path]::IsPathFullyQualified($GaCopy)) { throw 'GaCopy must be absolute' }
$ga = [IO.Path]::GetFullPath($GaCopy)
if ($ga -notmatch '^[DE]:\\') { throw 'GaCopy must be an absolute path on D: or E:' }
$drive = [IO.DriveInfo]::new($ga.Substring(0, 3))
if (!$drive.IsReady -or $drive.DriveType -ne [IO.DriveType]::Fixed) { throw 'GaCopy drive must be a physical fixed drive' }
$component = $drive.RootDirectory.FullName
foreach ($part in $ga.Substring(3).Split('\', [StringSplitOptions]::RemoveEmptyEntries)) {
    $component = Join-Path $component $part
    $item = Get-Item -LiteralPath $component -Force
    if (($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -or $item.LinkType) { throw "GaCopy contains a reparse point: $component" }
}
$rootItem = Get-Item -LiteralPath $drive.RootDirectory.FullName -Force
if (($rootItem.Attributes -band [IO.FileAttributes]::ReparsePoint) -or $rootItem.LinkType) { throw 'GaCopy drive root is a reparse point' }
$game = Join-Path $ga 'bin_x64\xrEngine.exe'
$usr = Join-Path $ga '_appdata_\user_ogsr.ltx'
$pref = Join-Path $ga '_appdata_\vis_prefetch.ltx'
$runDir = Join-Path $OutRoot $Tag

if (!(Test-Path (Join-Path $ga '.r4-disposable'))) { throw 'Wrong install' }
if ((Get-FileHash (Join-Path $ga '_appdata_\savedgames\test.sav')).Hash -ne
    '7BD26E8808CD0A81D2CE005F40715968FC89279173359CA079CEED5B1E471799') { throw 'save hash' }
$profile = 'E:\BzExcluded\R5\Build\r5-game-motion\profile-taa.ltx'
if ((Get-FileHash $profile).Hash -ne
    'E8254422D22C9E4DBCE57D140ADAB57731D4725144679F35B2C82F82AC1119FE') { throw 'profile hash' }
$pin = Join-Path $n 'pinned-vis-prefetch.ltx'
if ((Get-FileHash $pin).Hash -ne
    '704508BB247E831CFDE9B77CDA01D84CD00442869EDA0ADC4B94A64D549BA058') { throw 'prefetch hash' }
if ((Get-FileHash (Join-Path $ga '_appdata_\immersion_replay\cordon.imr')).Hash -ne
    'CE35BB79D0CD6DED20C2296E851A6E7087D9458B1E94C3067765E6E79E18C296') { throw 'route hash' }

$fixture = Join-Path $PSScriptRoot 'fixtures\cordon.imr'
if ((Get-FileHash $fixture).Hash -ne 'CE35BB79D0CD6DED20C2296E851A6E7087D9458B1E94C3067765E6E79E18C296') { throw 'Fixture drift' }
$lines = Get-Content -LiteralPath $fixture
$replay = 'immersion_replay\cordon.imr'
if ($length -ne 'full') {
    # Stop while zoomed or after the turn. Keep all earlier commands identical.
    $commands = if ($length -eq 'short') { $lines[0..7] + @('wait 1700','quit') }
                else { $lines[0..14] + @('wait 100','quit') }
}
"GA $length through replay frame $end, expected presents $($end+387)"
# Preflight the engine's fixed command buffer before creating any directories.
function Get-LaunchArguments([string]$scratch) {
    $sample = Join-Path $scratch 'l'
    $uiSample = Join-Path $scratch 'u'
    if ($length -ne 'full') { $replay = Join-Path $scratch 'c.imr' }
    $flags = "-r5_native -level_live -level_live_no_import -level_live_dir $sample -level_live_frames $Frames -level_materials -level_surface -level_foliage -level_atmosphere -level_rigid -level_skin -level_light_inputs -level_hands -level_deferred -level_sun -level_fx -level_grade_present -level_ui -level_ui_dir $uiSample -level_ui_frames 30"
    if ($DxDbg) { $flags = "$flags -dxdbg" }
    $argLine = "-nodlssg $flags -immersion_sim -immersion_reference -immersion_replay $replay -start server(test/single/alife/load) client(localhost)"
    return $argLine
}
$scratch = 'D:\GQ\xx'
$argLine = Get-LaunchArguments $scratch
if (($launchGame.Length + 3 + $argLine.Length) -ge 512) { throw 'argument line too long' }
if ($DryRun) {
    "DRYRUN ga tag=$Tag mode=$Mode exe=$Exe"
    "DRYRUN install=$ga (shared D:\GA, .r4-disposable guard verified, exe/profile/prefetch saved and restored after the run)"
    "DRYRUN out=$runDir scratch=$scratch"
    "DRYRUN argline: $argLine"
    "DRYRUN runtime steps under lock (owner 'OGSR DX12 / GA $Tag', WaitSeconds 600, not nested): backup exe/ltx/prefetch -> stage candidate -> launch -> restore -> capture logs/replay -> archive scratch trees to $runDir with file counts"
    "DRYRUN expected route $routeHash"
    "DRYRUN OK (no launch)"
    return
}
if (!$DryRun) {
    foreach ($dir in 'D:\BzExcluded\R5\R5-Scratch',$OutRoot) {
        if (!(Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Path $dir | Out-Null }
        if ((Get-Item -LiteralPath $dir).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Linked output root' }
    }
    New-Item -ItemType Directory -Path $runDir -ErrorAction Stop | Out-Null
}
# Atomic rename claims a short path without reusing another run's files.
$staging = (New-Item -ItemType Directory -Path (Join-Path $runDir 'stage')).FullName
for ($attempt = 0; $attempt -lt 32; $attempt++) {
    $scratch = Join-Path 'D:\GQ' ([guid]::NewGuid().ToString('N').Substring(0, 2))
    try { [IO.Directory]::Move($staging, $scratch); break }
    catch [IO.IOException] { if (!(Test-Path -LiteralPath $scratch)) { throw } }
}
if (Test-Path -LiteralPath $staging) { throw 'Unable to claim scratch directory' }
$sample = Join-Path $scratch 'l'
$uiSample = Join-Path $scratch 'u'
New-Item -ItemType Directory -Path $uiSample | Out-Null
if ($length -ne 'full') {
    $replay = Join-Path $scratch 'c.imr'
    $commands | Set-Content -LiteralPath $replay -Encoding ascii
}
$argLine = Get-LaunchArguments $scratch
$exeHash = (Get-FileHash -LiteralPath $Exe).Hash
$argLine | Set-Content (Join-Path $runDir 'args.txt')

# Capture shared evidence while holding the lock, then archive private evidence
# after release. Preserve errors until the archive attempt has completed.
$failure = $null
try {
    & "$HOME/agent-mutex/Invoke-AgentMutex.ps1" -Owner "OGSR DX12 / GA $Tag" -WaitSeconds 600 -Run {
        $p = $null
        $backedUp = $false
        $before = @()
        $canCapture = $false
        try {
            Assert-ShortPaths
            if (Get-Process -Name 'xrEngine*' -ErrorAction SilentlyContinue) { throw 'Renderer busy' }
            Copy-Item -LiteralPath $game -Destination (Join-Path $runDir 'orig.exe')
            Copy-Item -LiteralPath $usr -Destination (Join-Path $runDir 'orig.ltx')
            $prefExisted = Test-Path -LiteralPath $pref
            if ($prefExisted) { Copy-Item -LiteralPath $pref -Destination (Join-Path $runDir 'orig-pref.ltx') }
            $backedUp = $true
            $evidenceDirs = @((Join-Path $ga '_appdata_\logs'), (Join-Path $ga '_appdata_\immersion_replay'))
            $before = @(Get-ChildItem -LiteralPath $evidenceDirs -File | Select-Object -ExpandProperty FullName)
            $canCapture = $true
            Copy-Item -LiteralPath $Exe -Destination $game -Force
            Copy-Item -LiteralPath $profile -Destination $usr -Force
            Copy-Item -LiteralPath $pin -Destination $pref -Force
            if ((Get-FileHash $game).Hash -ne $exeHash) { throw 'exe staging mismatch' }
            $p = Start-Process -FilePath $launchGame -WorkingDirectory (Join-Path $ga 'bin_x64') `
                -ArgumentList $argLine -WindowStyle Hidden -PassThru
            $elapsed = [Diagnostics.Stopwatch]::StartNew()
            while (!$p.WaitForExit(5000)) {
                if ($elapsed.Elapsed.TotalSeconds -gt 420) { throw 'Timeout' }
            }
            $p.WaitForExit()
            $exitCode = $p.ExitCode
            Set-Content -LiteralPath (Join-Path $runDir 'exit.txt') -Value $exitCode
            if ($exitCode -ne 0) { throw "exit $exitCode" }
            "GA $Tag exit 0 runtime $([int]$elapsed.Elapsed.TotalSeconds)s"
        } finally {
            try {
                if ($null -ne $p) {
                    $p.Refresh()
                    if (!$p.HasExited) { $p.Kill(); $p.WaitForExit() }
                }
            } finally {
                try {
                    if ($backedUp) {
                        try { Copy-Item -LiteralPath (Join-Path $runDir 'orig.exe') -Destination $game -Force }
                        finally {
                            try { Copy-Item -LiteralPath (Join-Path $runDir 'orig.ltx') -Destination $usr -Force }
                            finally {
                                if ($prefExisted) { Copy-Item -LiteralPath (Join-Path $runDir 'orig-pref.ltx') -Destination $pref -Force }
                                elseif (Test-Path -LiteralPath $pref) { Remove-Item -LiteralPath $pref -Force }
                            }
                        }
                    }
                } finally {
                    if ($canCapture) {
                        Get-ChildItem -LiteralPath $evidenceDirs -File |
                            Where-Object { $_.FullName -notin $before } |
                            Copy-Item -Destination $runDir
                    }
                }
            }
        }
    }
} catch { $failure = $_ }
try {
    # Move only our private trees on the same volume after the lock is released.
    if ($length -ne 'full') { [IO.File]::Move($replay, (Join-Path $runDir 'c.imr')) }
    $trees = @(@($sample, 'l'), @($uiSample, 'u'))
    $receipt = [ordered]@{ scratch = $scratch; archive = $runDir; replay = (Join-Path $ga '_appdata_\immersion_replay'); trees = @() }
    foreach ($tree in $trees) {
        $source = $tree[0]; $target = Join-Path $runDir $tree[1]
        if (!(Test-Path -LiteralPath $source)) { continue }
        [IO.Directory]::Move($source, $target)
        $files = @(Get-ChildItem -LiteralPath $target -File -Recurse -Force)
        $receipt.trees += @{ scratch = $source; archive = $target; files = $files.Count }
    }
    [IO.Directory]::Delete($scratch, $false)
    $receipt | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $runDir 'archive-receipt.json')
    $exeHash | Set-Content -LiteralPath (Join-Path $runDir 'exe-hash.txt')
} catch {
    if ($null -eq $failure) { $failure = $_ } else { Write-Warning "Evidence archive failed: $_" }
}
if ($null -ne $failure) { throw $failure }

# Fail on the log, not the exit code: every fatal run so far exited 0.
# A run passes only with no fatal/reject lines, a complete route and
# (native) a retirement line.
$logFile = Get-ChildItem $runDir -Filter 'xray*.log' | Select-Object -First 1
if (!$logFile) { throw "GA $Tag game log missing" }
$logText = Get-Content $logFile.FullName -Raw
if ($logText -match 'FATAL ERROR|LEVELIVE error|backend_rejected') {
    throw "GA $Tag failed in log (fatal/reject line present)"
}
if ($logText -notmatch 'R5NATIVE end presents=(\d+) retired=(\d+)') {
    throw "GA $Tag missing R5NATIVE retirement line"
}
$presents = [int64]$Matches[1]; $retired = [int64]$Matches[2]
if ($presents -le 0 -or $retired -ne $presents) {
    throw "GA $Tag retirement mismatch presents=$presents retired=$retired"
}
$routeFile = Get-ChildItem $runDir -Filter '*.route.csv' | Select-Object -First 1
if (!$routeFile) { throw "GA $Tag route missing" }
if ((Get-FileHash $routeFile.FullName).Hash -ne $routeHash) { throw "GA $Tag $length route mismatch" }
if ($presents -ne ($end+387) -or $logText -match 'N7OMIT|immersion_replay: error' -or
    $logText -notmatch "immersion_replay: done frames=$($end+1) " -or
    $logText -notmatch 'R5NATIVE debug=[01] errors=0 ') { throw 'Replay or renderer checks failed' }
foreach ($f in $Frames.Split(',')) {
    if (!(Test-Path -LiteralPath "$runDir\l\f$f\main.color.raw" -PathType Leaf)) { throw "Missing capture $f" }
}
"Verified $length route, $presents presents retired. Diagnostic evidence only."
