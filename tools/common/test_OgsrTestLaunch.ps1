<#
.SYNOPSIS
  Offline tests for tools/common/OgsrTestLaunch.psm1 and the scripts that use it
  (run_scope_bench.ps1, immersion_test/run_replay.ps1, immersion_test/run_scope_pair.ps1).

.DESCRIPTION
  No game, no real install, no tracy, no ffmpeg: everything runs against temp fixtures (a fake checkout
  and fake installs). Where a script launches "the game", the fixture exe is a copy of whoami.exe, which
  exits at once; that exercises the failure/cleanup paths. Exit code 0 = all passed.

  pwsh -NoProfile -File tools\common\test_OgsrTestLaunch.ps1 [-Filter <substring>]
#>
[CmdletBinding()]
param([string]$Filter = '')
$ErrorActionPreference = 'Stop'
$toolsDir = Split-Path -Parent $PSScriptRoot
$realRepo = Split-Path -Parent $toolsDir
$benchScript = Join-Path $toolsDir 'run_scope_bench.ps1'
$replayScript = Join-Path $toolsDir 'immersion_test\run_replay.ps1'
$pairScript = Join-Path $toolsDir 'immersion_test\run_scope_pair.ps1'
Import-Module (Join-Path $PSScriptRoot 'OgsrTestLaunch.psm1') -Force

$root = Join-Path ([IO.Path]::GetTempPath()) ("ogsr_launch_test_" + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Path $root | Out-Null
$stubExe = Join-Path $env:SystemRoot 'System32\whoami.exe'
$latin1 = [Text.Encoding]::GetEncoding(28591)

$script:passed = 0; $script:failed = @()
function Check([string]$Name, [bool]$Condition, [string]$Detail = '') {
    if ($Condition) { $script:passed++ } else { $script:failed += $Name; Write-Host "  FAIL: $Name $Detail" -ForegroundColor Red }
}
# Runs a script block; returns @{ Error = <message or $null>; Output = <all streams as text> }.
function Invoke-Captured([scriptblock]$Block) {
    $err = $null; $out = ''
    try { $out = (& $Block *>&1 | Out-String) } catch { $err = $_.Exception.Message; $out = "$out" }
    return @{ Error = $err; Output = $out }
}
function Test-Case([string]$Name, [scriptblock]$Body) {
    if ($Filter -and $Name -notlike "*$Filter*") { return }
    Write-Host "== $Name"
    try { & $Body } catch { $script:failed += $Name; Write-Host "  FAIL: $Name threw: $($_.Exception.Message)" -ForegroundColor Red }
}
function Get-Tree([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path)) { return '<absent>' }
    return ((Get-ChildItem -LiteralPath $Path -Recurse -File | Sort-Object FullName |
        ForEach-Object { "$($_.FullName)|$($_.Length)|$((Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash)" }) -join "`n")
}

# --- fixtures ------------------------------------------------------------------------------------------------------
$fixtureCounter = 0
function New-FixtureRepo([string]$Tag = 'repo') {
    $script:fixtureCounter++
    $r = Join-Path $root "$Tag$($script:fixtureCounter)"
    $gd = Join-Path $r 'Game\Resources_SoC_1.0006\gamedata'
    New-Item -ItemType Directory -Force (Join-Path $gd 'shaders\r3'), (Join-Path $gd 'config'), (Join-Path $r 'bin_x64'), (Join-Path $r 'tools'), (Join-Path $r 'ogsr_engine\Layers\xrRender') | Out-Null
    Set-Content -LiteralPath (Join-Path $gd 'shaders\r3\3dss_a.h') 'a-$Tag'
    Set-Content -LiteralPath (Join-Path $gd 'shaders\r3\pip_b.h') 'b'
    Set-Content -LiteralPath (Join-Path $gd 'shaders\r3\unrelated.h') 'u'
    Set-Content -LiteralPath (Join-Path $gd 'config\pip_scopes.ltx') 'cfg'
    Copy-Item $stubExe (Join-Path $r 'bin_x64\xrEngine.pipbase.exe')
    Copy-Item $stubExe (Join-Path $r 'bin_x64\xrEngine.pipopt.exe')
    Set-Content -LiteralPath ([IO.Path]::ChangeExtension((Join-Path $r 'bin_x64\xrEngine.pipbase.exe'), '.pdb')) 'pdb'
    Set-Content -LiteralPath (Join-Path $r 'ogsr_engine\Layers\xrRender\xrRender_console.cpp') @(
        'CMD4(CCC_Integer, "r_3dss_pip_opt_one", &a, 0, 1);', 'CMD4(CCC_Integer, "r_3dss_pip_opt_two", &b, 0, 1);')
    # stand-in for prepare_scope_test.ps1: copies the branch's pip files + writes a user config
    Set-Content -LiteralPath (Join-Path $r 'tools\prepare_scope_test.ps1') @'
param([string]$Install, [string]$Save, [string]$GameArgs)
$src = Join-Path (Split-Path -Parent $PSScriptRoot) 'Game\Resources_SoC_1.0006\gamedata'
if (-not $env:STUB_PREPARE_SKIP_COPY) { Copy-Item -Recurse -Force (Join-Path $src '*') (Join-Path $Install 'gamedata') }
Set-Content -LiteralPath (Join-Path $Install '_appdata_\user_ogsr.ltx') 'rs_fullscreen off'
'@
    return $r
}
function New-FixtureInstall([string]$Repo, [string]$Tag = 'install', [switch]$Matching) {
    $script:fixtureCounter++
    $i = Join-Path $root "$Tag$($script:fixtureCounter)"
    New-Item -ItemType Directory -Force (Join-Path $i 'bin_x64'), (Join-Path $i '_appdata_\savedgames'), (Join-Path $i '_appdata_\logs'), (Join-Path $i 'gamedata') | Out-Null
    Set-Content -LiteralPath (Join-Path $i '_appdata_\savedgames\test.sav') 'sav'
    if ($Matching) { Copy-Item -Recurse -Force (Join-Path $Repo 'Game\Resources_SoC_1.0006\gamedata\*') (Join-Path $i 'gamedata') }
    return $i
}

# ===== module ==================================================================================================

Test-Case 'module: Resolve-OgsrRepoRoot' {
    $r = New-FixtureRepo
    Check 'explicit root resolves' ((Resolve-OgsrRepoRoot -RepoRoot $r -Default $realRepo) -eq (Resolve-Path $r).Path)
    Check 'default used when empty' ((Resolve-OgsrRepoRoot -RepoRoot '' -Default $r) -eq (Resolve-Path $r).Path)
    Check 'missing folder throws' ((Invoke-Captured { Resolve-OgsrRepoRoot -RepoRoot (Join-Path $root 'nope') -Default $r }).Error -match 'not found')
    Check 'not a checkout throws' ((Invoke-Captured { Resolve-OgsrRepoRoot -RepoRoot $root -Default $r }).Error -match 'Not an OGSR checkout')
}

Test-Case 'module: Test-OgsrInstallFiles match / mismatch / strict' {
    $r = New-FixtureRepo; $i = New-FixtureInstall $r -Matching
    $ok = Test-OgsrInstallFiles -Install $i -RepoRoot $r
    Check 'match' $ok.Match
    Check 'unrelated shader is not checked' (-not (Test-Path (Join-Path $i 'gamedata\shaders\r3\unrelated.h')) -or $ok.Match)
    Set-Content (Join-Path $i 'gamedata\shaders\r3\3dss_a.h') 'changed'
    Remove-Item (Join-Path $i 'gamedata\config\pip_scopes.ltx')
    $warn = @(); $bad = Test-OgsrInstallFiles -Install $i -RepoRoot $r -WarningVariable warn 3>$null
    Check 'mismatch reported' ((-not $bad.Match) -and $bad.Different -contains 'shaders\r3\3dss_a.h' -and $bad.Missing -contains 'config\pip_scopes.ltx')
    Check 'mismatch only warns' ($warn.Count -ge 1)
    $strict = Invoke-Captured { Test-OgsrInstallFiles -Install $i -RepoRoot $r -StrictInstall }
    Check 'strict throws' ($strict.Error -match 'Install differs from checkout')
}

Test-Case 'module: Unknown command detection' {
    $log = Join-Path $root 'unknown.log'
    Set-Content -LiteralPath $log @(
        '! Unknown command: r_3dss_pip_opt_lens_bounds', '! Unknown command: g_immersion_scale', 'Unknown command: pip_bench_run',
        'Unknown command: immersion_replay', 'Unknown command: r_something_else', 'r_3dss_pip_opt_x registered fine', 'unrelated')
    $hits = Find-OgsrUnknownCommandLines -LogPath $log
    Check 'four fork lines found' ($hits.Count -eq 4) "got $($hits.Count)"
    Check 'unrelated unknown ignored' (-not ($hits -match 'r_something_else'))
    $dest = New-Item -ItemType Directory (Join-Path $root 'warn_dest')
    $w = @(); $h = Write-OgsrInstallLogWarnings -LogPath $log -DestDir $dest.FullName -WarningVariable w 3>$null
    Check 'warning file written' (Test-Path (Join-Path $dest 'install_warnings.txt'))
    Check 'warning emitted' ($w.Count -eq 1 -and $w[0].Message -match 'belong to another build')
    Check 'hits returned' ($h.Count -eq 4)
    $clean = Join-Path $root 'clean.log'; Set-Content $clean 'all fine'
    $d2 = New-Item -ItemType Directory (Join-Path $root 'warn_dest2')
    Check 'clean log: no hits, no file' ((@(Write-OgsrInstallLogWarnings -LogPath $clean -DestDir $d2.FullName).Count -eq 0) -and -not (Test-Path (Join-Path $d2 'install_warnings.txt')))
}

Test-Case 'module: Copy-OgsrExe / New-OgsrLaunchLine' {
    $bin = New-Item -ItemType Directory (Join-Path $root 'bin1')
    $exe = Join-Path $root 'src_a.exe'; Copy-Item $stubExe $exe; Set-Content ([IO.Path]::ChangeExtension($exe, '.pdb')) 'pdb'
    $d = Copy-OgsrExe -Exe $exe -BinDir $bin.FullName -Name 'xrEngine_x'
    Check 'exe copied' ((Test-Path $d) -and $d -eq (Join-Path $bin 'xrEngine_x.exe'))
    Check 'pdb copied' (Test-Path (Join-Path $bin 'xrEngine_x.pdb'))
    $exe2 = Join-Path $root 'src_b.exe'; Copy-Item $stubExe $exe2
    [void](Copy-OgsrExe -Exe $exe2 -BinDir $bin.FullName -Name 'xrEngine_y')
    Check 'no pdb is fine' ((Test-Path (Join-Path $bin 'xrEngine_y.exe')) -and -not (Test-Path (Join-Path $bin 'xrEngine_y.pdb')))
    Check 'launch line, -start last' ((New-OgsrLaunchLine -Prefix @('-nodlssg', '', ' -immersion_replay x ') -Save 'test') -ceq '-nodlssg -immersion_replay x -start server(test/single/alife/load) client(localhost)')
    Check 'launch line, bench prefix' ((New-OgsrLaunchLine -Prefix @('-$cfg_load pip_bench') -Save 's') -ceq '-$cfg_load pip_bench -start server(s/single/alife/load) client(localhost)')
    Check 'launch line, no prefix' ((New-OgsrLaunchLine -Save 's') -ceq '-start server(s/single/alife/load) client(localhost)')
}

Test-Case 'module: Get-OgsrLatestLog' {
    $d = New-Item -ItemType Directory (Join-Path $root 'logs1')
    $now = Get-Date
    foreach ($spec in @(@('xray_old.log', -600), @('xray_mid.log', -300), @('other.txt', -10))) {
        $p = Join-Path $d $spec[0]; Set-Content $p 'x'; (Get-Item $p).LastWriteTime = $now.AddSeconds($spec[1])
    }
    Check 'no fresh log -> null' ($null -eq (Get-OgsrLatestLog -LogsDir $d -Since $now.AddSeconds(-100) -Filter 'xray_*.log'))
    Check 'fallback -> newest' ((Get-OgsrLatestLog -LogsDir $d -Since $now.AddSeconds(-100) -Filter 'xray_*.log' -FallbackToNewest).Name -eq 'xray_mid.log')
    $p = Join-Path $d 'xray_new.log'; Set-Content $p 'x'; (Get-Item $p).LastWriteTime = $now.AddSeconds(-50)
    Check 'fresh newest wins' ((Get-OgsrLatestLog -LogsDir $d -Since $now.AddSeconds(-100) -Filter 'xray_*.log').Name -eq 'xray_new.log')
    Check 'missing dir -> null' ($null -eq (Get-OgsrLatestLog -LogsDir (Join-Path $root 'nodir')))
}

Test-Case 'module: config backup / restore' {
    $d = New-Item -ItemType Directory (Join-Path $root 'cfg1')
    $cfg = Join-Path $d 'user.ltx'; $bytes = [byte[]](0x61, 0xE9, 0x0D, 0x0A, 0xFF)
    [IO.File]::WriteAllBytes($cfg, $bytes)
    $s = New-OgsrConfigBackup -Path $cfg
    [IO.File]::WriteAllText($cfg, 'game rewrote it')
    Restore-OgsrConfigBackup -State $s; Restore-OgsrConfigBackup -State $s
    Check 'in-memory restore is byte-exact and idempotent' (([IO.File]::ReadAllBytes($cfg) -join ',') -eq ($bytes -join ','))
    $bak = Join-Path $d 'user.ltx.backup'
    $s2 = New-OgsrConfigBackup -Path $cfg -BackupPath $bak
    Check 'backup file written' (Test-Path $bak)
    Remove-Item $cfg
    Restore-OgsrConfigBackup -State $s2
    Check 'restored from backup file and backup removed' ((([IO.File]::ReadAllBytes($cfg) -join ',') -eq ($bytes -join ',')) -and -not (Test-Path $bak))
    $none = Join-Path $d 'absent.ltx'
    $s3 = New-OgsrConfigBackup -Path $none
    Set-Content $none 'created by game'
    Restore-OgsrConfigBackup -State $s3
    Check 'config that did not exist is removed' (-not (Test-Path $none))
    Restore-OgsrConfigBackup -State $s3
    Check 'second restore of absent config is harmless' (-not (Test-Path $none))
}

Test-Case 'module: Stop-OgsrProcess' {
    $p = Start-Process -FilePath (Get-Process -Id $PID).Path -ArgumentList '-NoProfile', '-Command', 'Start-Sleep 60' -PassThru -WindowStyle Hidden
    Check 'running before' (-not $p.HasExited)
    Stop-OgsrProcess -Process $p
    $p.Refresh(); Check 'killed' $p.HasExited
    Stop-OgsrProcess -Process $p; Stop-OgsrProcess -Process $null
    Check 'stopping a dead/null process is harmless' $true
}

Test-Case 'module: Wait-OgsrStableWindow' {
    $p = Start-Process -FilePath (Get-Process -Id $PID).Path -ArgumentList '-NoProfile', '-Command', 'Start-Sleep 60' -PassThru -WindowStyle Hidden
    try {
        $script:n = 0
        $probe = { param($proc) $script:n++; if ($script:n -lt 3) { [pscustomobject]@{ Handle = 1; X = 0; Y = 0; Width = 800; Height = 600 } } else { [pscustomobject]@{ Handle = 1; X = 5; Y = 6; Width = 1280; Height = 720 } } }
        $r = Wait-OgsrStableWindow -Process $p -DeadlineUtc ([DateTime]::UtcNow.AddSeconds(10)) -StableSec 0.3 -PollMs 50 -Probe $probe
        Check 'returns the stable rect' ($r.Width -eq 1280 -and $r.X -eq 5)
        $moving = { param($proc) $script:n++; [pscustomobject]@{ Handle = 1; X = $script:n; Y = 0; Width = 1280; Height = 720 } }
        $t = Invoke-Captured { Wait-OgsrStableWindow -Process $p -DeadlineUtc ([DateTime]::UtcNow.AddSeconds(1)) -StableSec 0.5 -PollMs 50 -Probe $moving }
        Check 'a moving window times out' ($t.Error -match 'Timed out waiting for a stable game window')
        $small = { param($proc) [pscustomobject]@{ Handle = 1; X = 0; Y = 0; Width = 640; Height = 480 } }
        Check 'a small window never counts' ((Invoke-Captured { Wait-OgsrStableWindow -Process $p -DeadlineUtc ([DateTime]::UtcNow.AddSeconds(1)) -StableSec 0.2 -PollMs 50 -Probe $small }).Error -match 'Timed out')
    } finally { Stop-OgsrProcess -Process $p }
    $dead = Start-Process $stubExe -PassThru -WindowStyle Hidden -RedirectStandardOutput (Join-Path $root 'whoami.out'); $dead.WaitForExit()
    $e = Invoke-Captured { Wait-OgsrStableWindow -Process $dead -DeadlineUtc ([DateTime]::UtcNow.AddSeconds(5)) -PollMs 50 -Probe { $null } }
    Check 'exited process throws' ($e.Error -match 'Game exited before opening a stable window')
}

Test-Case 'fixture launcher: shared lock is configurable and mandatory' {
    $launcher = Join-Path $toolsDir 'immersion_test/run_fixtures.ps1'
    $lock = Join-Path $root 'mock lock.ps1'
    $params = @{ Install=$root; Exe='missing.exe'; Scenario='probe.imr'; OutDir=$root; TestLockPath=$lock }
    $res = Invoke-Captured { & $launcher @params }
    Check 'missing lock fails before launch' ($res.Error -like 'Shared test lock script unavailable*')
    Set-Content $lock 'param($Owner, $WaitSeconds, [scriptblock]$Run) throw "locked by stub $Owner $WaitSeconds"'
    $res = Invoke-Captured { & $launcher @params }
    Check 'configured wrapper controls the launch' ($res.Error -eq 'locked by stub OGSR fixtures / probe 600')
}

Test-Case 'module: scenario bench detection / bench CSV' {
    $a = Join-Path $root 'a.imr'; Set-Content $a @('# c', 'fixed_dt 0.016', 'settle 3000', 'cmd r_fps_lock fpslock60', 'cmd pip_bench replay seg', 'wait 10')
    $b = Join-Path $root 'b.imr'; Set-Content $b @('fixed_dt 0.016', 'cmd r_fps_lock x', 'wait 10', 'cmd pip_bench replay')
    $c = Join-Path $root 'c.imr'; Set-Content $c @('cmd pip_bench replay # comment', 'quit')
    $d = Join-Path $root 'd.imr'; Set-Content $d @('cmd pip_bench_other 1', 'quit')
    Check 'trailing replay arguments rejected' (-not (Test-OgsrScenarioWantsBench -ScenarioPath $a))
    Set-Content $a @('cmd r_fps_lock fpslock60', 'cmd PiP_Bench REPLAY', 'wait 10')
    Check 'leading mixed-case bench command' (Test-OgsrScenarioWantsBench -ScenarioPath $a)
    Set-Content $a 'CMD pip_bench replay'
    Check 'script opcode is case sensitive' (-not (Test-OgsrScenarioWantsBench -ScenarioPath $a))
    Check 'only leading cmds count' (-not (Test-OgsrScenarioWantsBench -ScenarioPath $b))
    Check 'trailing comment ok' (Test-OgsrScenarioWantsBench -ScenarioPath $c)
    Check 'other pip_bench command is not replay' (-not (Test-OgsrScenarioWantsBench -ScenarioPath $d))
    $csv = Join-Path $root 'run.csv'; Set-Content $csv 'x'
    $since = Get-Date
    Check 'missing bench csv throws' ((Invoke-Captured { Get-OgsrBenchCsv -ReplayCsv $csv -Since $since }).Error -match 'Missing bench CSV')
    $bench = Join-Path $root 'run.bench.csv'; Set-Content $bench 'x'; (Get-Item $bench).LastWriteTime = $since.AddMinutes(-5)
    Check 'stale bench csv throws' ((Invoke-Captured { Get-OgsrBenchCsv -ReplayCsv $csv -Since $since }).Error -match 'Stale bench CSV')
    (Get-Item $bench).LastWriteTime = $since.AddSeconds(5)
    Check 'fresh bench csv found' ((Get-OgsrBenchCsv -ReplayCsv $csv -Since $since) -eq $bench)
}

# ===== run_scope_bench.ps1 =====================================================================================

Test-Case 'bench: -WhatIf plans, validates and changes nothing' {
    $r = New-FixtureRepo; $i = New-FixtureInstall $r   # install differs from the checkout (empty gamedata)
    $before = Get-Tree $i
    $beforeRepo = Get-Tree $r
    $res = Invoke-Captured { & $benchScript -Install $i -Exe opt -Ablate -NoTracy -RepoRoot $r -StrictInstall -WhatIf }
    Check 'no error even with -StrictInstall (the deploy fixes the install)' (-not $res.Error) $res.Error
    Check 'install untouched' ((Get-Tree $i) -eq $before)
    Check 'checkout untouched' ((Get-Tree $r) -eq $beforeRepo)
    Check 'plan lists both ablation tags' ($res.Output -match 'opt_no_r_3dss_pip_opt_one' -and $res.Output -match 'opt_no_r_3dss_pip_opt_two')
    Check 'plan shows the launch line, -start last' ($res.Output -match [regex]::Escape('-$cfg_load pip_bench -start server(test/single/alife/load) client(localhost)'))
    Check 'plan names the fixture checkout' ($res.Output -match [regex]::Escape((Resolve-Path $r).Path))
    Check 'plan section printed' ($res.Output -match 'Plan: 2 run')
}

Test-Case 'bench: preflight failures touch nothing' {
    $r = New-FixtureRepo; $i = New-FixtureInstall $r
    $before = Get-Tree $i
    Remove-Item (Join-Path $r 'tools\prepare_scope_test.ps1')
    Check 'missing prepare script' ((Invoke-Captured { & $benchScript -Install $i -Exe base -NoTracy -RepoRoot $r }).Error -match 'prepare_scope_test')
    $r2 = New-FixtureRepo; Remove-Item (Join-Path $r2 'bin_x64\xrEngine.pipbase.exe')
    Check 'missing exe in the other checkout' ((Invoke-Captured { & $benchScript -Install $i -Exe base -NoTracy -RepoRoot $r2 }).Error -match 'Missing .*xrEngine.pipbase.exe')
    Check 'bad repo root' ((Invoke-Captured { & $benchScript -Install $i -Exe base -NoTracy -RepoRoot (Join-Path $root 'nope') }).Error -match 'Repo root not found')
    Check 'missing save' ((Invoke-Captured { & $benchScript -Install $i -Exe base -NoTracy -RepoRoot $r2 -Save nosuch }).Error -match 'Save not found')
    Check 'install untouched' ((Get-Tree $i) -eq $before)
}

Test-Case 'bench: run deploys, fails when the game makes no bench output, cleans up' {
    $r = New-FixtureRepo; $i = New-FixtureInstall $r
    $res = Invoke-Captured { & $benchScript -Install $i -Exe base -NoTracy -RepoRoot $r }
    Check 'fails with no summary csv' ($res.Error -match 'No pip_bench_base_\*_summary\.csv') $res.Error
    $bin = Join-Path $i 'bin_x64'
    Check 'exe + pdb deployed from the given checkout' ((Test-Path (Join-Path $bin 'xrEngine.exe')) -and (Test-Path (Join-Path $bin 'xrEngine.pipbase.exe')) -and (Test-Path (Join-Path $bin 'xrEngine.pdb')))
    Check 'gamedata deployed' (Test-Path (Join-Path $i 'gamedata\shaders\r3\3dss_a.h'))
    Check 'keypress_on_start off written' ((Get-Content (Join-Path $i '_appdata_\user_ogsr.ltx') -Raw) -match 'keypress_on_start off')
    Check 'pip_bench.ltx written' ((Get-Content (Join-Path $i '_appdata_\pip_bench.ltx') -Raw) -match 'pip_bench base quit')
}

Test-Case 'bench: -StrictInstall fails after deploy when the install still differs, before any launch' {
    $r = New-FixtureRepo; $i = New-FixtureInstall $r
    $env:STUB_PREPARE_SKIP_COPY = '1'
    try { $res = Invoke-Captured { & $benchScript -Install $i -Exe base -NoTracy -RepoRoot $r -StrictInstall } } finally { Remove-Item Env:\STUB_PREPARE_SKIP_COPY }
    Check 'strict throws on mismatch' ($res.Error -match 'Install differs from checkout') $res.Error
    Check 'game was not launched (no pip_bench.ltx)' (-not (Test-Path (Join-Path $i '_appdata_\pip_bench.ltx')))
}

Test-Case 'bench: -Ablate restores the prepared user config after a failed run' {
    $r = New-FixtureRepo; $i = New-FixtureInstall $r
    $res = Invoke-Captured { & $benchScript -Install $i -Exe opt -Ablate -NoTracy -RepoRoot $r }
    Check 'run failed' ([bool]$res.Error)
    $ltx = Get-Content (Join-Path $i '_appdata_\user_ogsr.ltx') -Raw
    Check 'prepared config back (stub line + keypress off)' ($ltx -match 'rs_fullscreen off' -and $ltx -match 'keypress_on_start off')
    Check 'opt presets written' ((Test-Path (Join-Path $i '_appdata_\pip_opt_off.ltx')) -and (Test-Path (Join-Path $i '_appdata_\pip_opt_on.ltx')))
}

# ===== run_replay.ps1 ==========================================================================================

function New-ReplayFixture([switch]$Matching, [string[]]$ScenarioLines = @('fixed_dt 0.016', 'cmd r_fps_lock fpslock60', 'quit')) {
    $r = New-FixtureRepo; $i = New-FixtureInstall $r -Matching:$Matching
    $exe = Join-Path $root "replay_exe_$fixtureCounter.exe"; Copy-Item $stubExe $exe
    $scn = Join-Path $root "scn_$fixtureCounter.imr"; Set-Content $scn $ScenarioLines
    return @{ Repo = $r; Install = $i; Exe = $exe; Scenario = $scn; Out = (Join-Path $root "out_$fixtureCounter") }
}

Test-Case 'replay: -WhatIf prints the plan and writes nothing' {
    $f = New-ReplayFixture -Matching -ScenarioLines @('cmd pip_bench replay', 'quit')
    $before = Get-Tree $f.Install
    $res = Invoke-Captured { & $replayScript -Install $f.Install -Exe $f.Exe -Scenario $f.Scenario -Label A -OutDir $f.Out -RepoRoot $f.Repo -StrictInstall -WhatIf }
    Check 'no error' (-not $res.Error) $res.Error
    Check 'install untouched' ((Get-Tree $f.Install) -eq $before)
    Check 'no output folder' (-not (Test-Path $f.Out))
    Check 'launch line, -start last' ($res.Output -match [regex]::Escape('-nodlssg -immersion_replay immersion_replay\') -and $res.Output -match 'client\(localhost\)')
    Check 'bench requirement announced' ($res.Output -match 'pip_bench replay')
    Check 'install check ran' ($res.Output -match 'Install files match the checkout')
}

Test-Case 'replay: install mismatch warns, -StrictInstall throws even under -WhatIf, -RepoRoot picks the checkout' {
    $f = New-ReplayFixture   # install differs
    $warn = @()
    $res = Invoke-Captured { & $replayScript -Install $f.Install -Exe $f.Exe -Scenario $f.Scenario -Label A -OutDir $f.Out -RepoRoot $f.Repo -WhatIf }
    Check 'warns, no throw' ((-not $res.Error) -and $res.Output -match 'Install differs from checkout' -and $res.Output -match 'missing: shaders')
    $strict = Invoke-Captured { & $replayScript -Install $f.Install -Exe $f.Exe -Scenario $f.Scenario -Label A -OutDir $f.Out -RepoRoot $f.Repo -StrictInstall -WhatIf }
    Check 'strict throws' ($strict.Error -match 'Install differs from checkout')
    $m = New-ReplayFixture -Matching
    $other = New-FixtureRepo 'other'; Set-Content (Join-Path $other 'Game\Resources_SoC_1.0006\gamedata\shaders\r3\pip_b.h') 'different branch'
    $vs = Invoke-Captured { & $replayScript -Install $m.Install -Exe $m.Exe -Scenario $m.Scenario -Label A -OutDir $m.Out -RepoRoot $other -StrictInstall -WhatIf }
    Check 'same install vs another checkout differs' ($vs.Error -match 'different: shaders\\r3\\pip_b\.h') $vs.Error
}

Test-Case 'replay: failed launch cleans up (config restored, exe copied, meta written, backup removed)' {
    $f = New-ReplayFixture -Matching
    $cfg = Join-Path $f.Install '_appdata_\user_ogsr.ltx'
    [IO.File]::WriteAllBytes($cfg, [byte[]](0x72, 0xE9, 0x0D, 0x0A))
    $res = Invoke-Captured { & $replayScript -Install $f.Install -Exe $f.Exe -Scenario $f.Scenario -Label A -OutDir $f.Out -RepoRoot $f.Repo }
    Check 'throws, game exited' ($res.Error -match 'Game exited before opening a stable window') $res.Error
    Check 'config unchanged' (([IO.File]::ReadAllBytes($cfg) -join ',') -eq '114,233,13,10')
    $dest = Join-Path $f.Out 'A'
    Check 'backup file gone' (-not (Test-Path (Join-Path $dest 'user_ogsr.ltx.backup')))
    Check 'meta.json written with exit reason' ((Get-Content (Join-Path $dest 'meta.json') -Raw | ConvertFrom-Json).exit_reason -eq 'timeout')
    Check 'exe + scenario copied' ((Test-Path (Join-Path $f.Install 'bin_x64\xrEngine_immersion.exe')) -and (Test-Path (Join-Path $f.Install ('_appdata_\immersion_replay\' + (Split-Path $f.Scenario -Leaf)))))
    $again = Invoke-Captured { & $replayScript -Install $f.Install -Exe $f.Exe -Scenario $f.Scenario -Label A -OutDir $f.Out -RepoRoot $f.Repo }
    Check 'existing output refused' ($again.Error -match 'Output already exists')
}

Test-Case 'replay: a config that did not exist is not left behind' {
    $f = New-ReplayFixture -Matching
    $cfg = Join-Path $f.Install '_appdata_\user_ogsr.ltx'
    $null = Invoke-Captured { & $replayScript -Install $f.Install -Exe $f.Exe -Scenario $f.Scenario -Label B -OutDir $f.Out -RepoRoot $f.Repo }
    Check 'still absent' (-not (Test-Path $cfg))
}

# ===== run_scope_pair.ps1 ======================================================================================

# Stub replay: records its arguments, creates <OutDir>\<Label>; fails for the label in $env:PAIR_STUB_FAIL.
$stubReplay = Join-Path $root 'stub_replay.ps1'
Set-Content $stubReplay @'
[CmdletBinding(SupportsShouldProcess)]
param([Parameter(ValueFromRemainingArguments)]$Rest)
$label = $Rest[[array]::IndexOf($Rest, '-Label') + 1]; $out = $Rest[[array]::IndexOf($Rest, '-OutDir') + 1]
Add-Content -WhatIf:$false $env:PAIR_STUB_LOG ("replay " + ($Rest -join ' ') + $(if ($WhatIfPreference) { ' [WHATIF]' }))
if ($WhatIfPreference) { return }
if ($label -eq $env:PAIR_STUB_FAIL) { throw "stub replay failed for $label" }
New-Item -ItemType Directory -Force (Join-Path $out $label) | Out-Null
'@
$stubPython = Join-Path $root 'stub_python.cmd'
Set-Content $stubPython '@echo python %* >> "%PAIR_STUB_LOG%"'
function New-PairFixture([switch]$Matching) {
    $a = New-ReplayFixture -Matching:$Matching; $b = New-ReplayFixture -Matching:$Matching
    foreach ($x in $a, $b) {
        $sd = Join-Path $x.Install '_appdata_\savedgames'; New-Item -ItemType Directory -Force $sd | Out-Null
        [IO.File]::WriteAllText((Join-Path $sd 'old.sav'), 'old'); (Get-Item (Join-Path $sd 'old.sav')).LastWriteTime = (Get-Date).AddHours(-2)
        [IO.File]::WriteAllText((Join-Path $sd 'new.sav'), 'new')
    }
    return @{ A = $a; B = $b; Out = (Join-Path $root "pair_out_$fixtureCounter"); Log = (Join-Path $root "pair_$fixtureCounter.log") }
}
function Invoke-Pair($p, [hashtable]$Override = @{}, [switch]$WhatIf, [switch]$Strict) {
    $env:PAIR_STUB_LOG = $p.Log
    $args2 = @{ InstallA = $p.A.Install; InstallB = $p.B.Install; ExeA = $p.A.Exe; ExeB = $p.B.Exe; RepoRootA = $p.A.Repo; RepoRootB = $p.B.Repo
                Scenario = $p.A.Scenario; OutDir = $p.Out; Python = $stubPython; ReplayScript = $stubReplay }
    foreach ($k in $Override.Keys) { $args2[$k] = $Override[$k] }
    if ($Strict) { $args2.StrictInstall = $true }
    if ($WhatIf) { $args2.WhatIf = $true }
    return Invoke-Captured { & $pairScript @args2 }
}

Test-Case 'pair: runs A then B then analyze with the documented arguments' {
    $p = New-PairFixture -Matching
    $res = Invoke-Pair $p -Strict
    Check 'no error' (-not $res.Error) $res.Error
    $log = @(Get-Content $p.Log)
    Check 'three calls' ($log.Count -eq 3) ($log -join ' | ')
    Check 'A first with its install/exe/repo' ($log[0] -match '-Label A' -and $log[0] -match [regex]::Escape((Resolve-Path $p.A.Install).Path) -and $log[0] -match [regex]::Escape((Resolve-Path $p.A.Repo).Path) -and $log[0] -match '-StrictInstall')
    Check 'B second with its install/exe/repo' ($log[1] -match '-Label B' -and $log[1] -match [regex]::Escape((Resolve-Path $p.B.Install).Path) -and $log[1] -match [regex]::Escape((Resolve-Path $p.B.Exe).Path))
    Check 'analyze last: -I analyze.py A B --out comparison' ($log[2] -match '^python -I .*analyze\.py"? .*\\A .*\\B --out .*\\comparison\s*$')
}

Test-Case 'pair: -WhatIf validates, shows both plans and writes nothing' {
    $p = New-PairFixture -Matching
    $res = Invoke-Pair $p -WhatIf -Strict
    Check 'no error' (-not $res.Error) $res.Error
    Check 'output folder not created' (-not (Test-Path $p.Out))
    $log = @(Get-Content $p.Log)
    Check 'only the two replay plans, both under WhatIf, no analyze' ($log.Count -eq 2 -and ($log | Where-Object { $_ -match '\[WHATIF\]' }).Count -eq 2 -and -not ($log -match '^python'))
    Check 'plan printed' ($res.Output -match 'Plan: scenario' -and $res.Output -match 'analyze\.py')
}

Test-Case 'pair: validation happens before any launch' {
    $p = New-PairFixture -Matching
    $same = Invoke-Pair $p @{ InstallB = $p.A.Install }
    Check 'same install rejected' ($same.Error -match 'separate, non-nested')
    $nested = Invoke-Pair $p @{ InstallB = (Join-Path $p.A.Install 'bin_x64') }
    Check 'nested install rejected' ($nested.Error -match 'separate, non-nested')
    Check 'missing exe B' ((Invoke-Pair $p @{ ExeB = (Join-Path $root 'nope.exe') }).Error -match 'Exe B not found')
    Check 'missing scenario' ((Invoke-Pair $p @{ Scenario = (Join-Path $root 'nope.imr') }).Error -match 'Scenario not found')
    Check 'bad repo root B' ((Invoke-Pair $p @{ RepoRootB = (Join-Path $root 'nope') }).Error -match 'Repo root not found')
    New-Item -ItemType Directory -Force (Join-Path $p.Out 'B') | Out-Null
    Check 'existing output refused' ((Invoke-Pair $p).Error -match 'Output already exists')
    Remove-Item -Recurse (Join-Path $p.Out 'B')
    $differ = New-PairFixture   # B install does not match its checkout
    $good = New-FixtureInstall $differ.A.Repo 'good' -Matching
    $strict = Invoke-Pair $differ @{ InstallA = $good } -Strict
    Check 'strict: mismatching install B fails before any replay' ($strict.Error -match 'Install differs from checkout')
    Check 'no replay was launched in any of these' (-not (Test-Path $p.Log) -and -not (Test-Path $differ.Log))
    $warn = Invoke-Pair $differ @{ InstallA = $good }
    Check 'non-strict mismatch only warns and runs' ((-not $warn.Error) -and $warn.Output -match 'Install differs from checkout')
}

Test-Case 'pair: B is not started when A fails; analyze is skipped' {
    $p = New-PairFixture -Matching
    $env:PAIR_STUB_FAIL = 'A'
    try { $res = Invoke-Pair $p } finally { Remove-Item Env:\PAIR_STUB_FAIL }
    Check 'error surfaced' ($res.Error -match 'stub replay failed for A')
    $log = @(Get-Content $p.Log)
    Check 'only A ran' ($log.Count -eq 1 -and $log[0] -match '-Label A')
}

Test-Case 'pair: one shared save, identical in both installs, passed to both replays' {
    $p = New-PairFixture -Matching
    $res = Invoke-Pair $p
    Check 'default = newest save of A' ((-not $res.Error) -and $res.Output -match 'Shared save: new ') $res.Error
    $log = @(Get-Content $p.Log)
    Check 'both replays get -Save new' ($log[0] -match '-Save:? new\b' -and $log[1] -match '-Save:? new\b') ($log -join ' | ')
    $p2 = New-PairFixture -Matching
    $res2 = Invoke-Pair $p2 @{ Save = 'old.sav' } -WhatIf
    $log2 = @(Get-Content $p2.Log)
    Check 'explicit save (with .sav) used in dry run, both plans' ((-not $res2.Error) -and $log2.Count -eq 2 -and $log2[0] -match '-Save:? old\b' -and $log2[1] -match '-Save:? old\b') ($log2 -join ' | ')
}

Test-Case 'pair: missing or differing save fails before any launch or dry run' {
    foreach ($mode in @($false, $true)) {
        $p = New-PairFixture -Matching
        $miss = if ($mode) { Invoke-Pair $p @{ Save = 'nope' } -WhatIf } else { Invoke-Pair $p @{ Save = 'nope' } }
        Check "missing everywhere (WhatIf=$mode)" ($miss.Error -match "Save 'nope' not found")
        Remove-Item (Join-Path $p.B.Install '_appdata_\savedgames\new.sav')
        $onlyA = if ($mode) { Invoke-Pair $p @{ Save = 'new' } -WhatIf } else { Invoke-Pair $p @{ Save = 'new' } }
        Check "missing in B (WhatIf=$mode)" ($onlyA.Error -match "Save 'new' not found.*$([regex]::Escape((Split-Path $p.B.Install -Leaf)))")
        [IO.File]::WriteAllText((Join-Path $p.B.Install '_appdata_\savedgames\new.sav'), 'different')
        $diff = if ($mode) { Invoke-Pair $p @{ Save = 'new' } -WhatIf } else { Invoke-Pair $p }
        Check "different content (WhatIf=$mode)" ($diff.Error -match 'differs between the installs')
        Check "no replay launched or planned (WhatIf=$mode)" (-not (Test-Path $p.Log) -and -not (Test-Path $p.Out))
    }
    $q = New-PairFixture -Matching
    Remove-Item -Recurse (Join-Path $q.A.Install '_appdata_\savedgames')
    Check 'no save in A and none named' ((Invoke-Pair $q).Error -match 'No save found in install A' -and -not (Test-Path $q.Log))
}

Test-Case 'replay: timing-only failure restores legacy bytes after staging all switches' {
    $f = New-ReplayFixture -Matching -ScenarioLines @('cmd pip_bench replay','quit')
    $cfg = Join-Path $f.Install '_appdata_\user_ogsr.ltx'
    $original = [Text.Encoding]::Latin1.GetBytes("name $([char]233)`nr_3dss_pip_opt_skip_dead 1`nr_3dss_pip_opt_skip_dead 1")
    [IO.File]::WriteAllBytes($cfg, $original)
    $res = Invoke-Captured { & $replayScript -Install $f.Install -Exe $f.Exe -Scenario $f.Scenario -Label A -OutDir $f.Out -RepoRoot $f.Repo -TimingOnly -OptimizationMode Off }
    Check 'stub exit detected without capture' ($res.Error -match 'Replay did not produce a CSV: game exited') $res.Error
    Check 'exact profile restored' (([IO.File]::ReadAllBytes($cfg) -join ',') -eq ($original -join ','))
    $staged = Get-Content (Join-Path $f.Out 'A\staged.ltx') -Encoding Latin1
    Check 'seven distinct settings, all off' (@($staged -match '^r_3dss_pip_opt_\w+ 0$' | Sort-Object -Unique).Count -eq 7 -and $staged.Count -eq 8)
    Check 'legacy text preserved' ($staged[0] -ceq "name $([char]233)")
    $meta = Get-Content (Join-Path $f.Out 'A\meta.json') -Raw | ConvertFrom-Json
    Check 'no ffmpeg' ($meta.timing_only -and -not $meta.ffmpeg_command)
}

Test-Case 'pair: reverse timing order preserves modes, refuses unrelated differences' {
    $p = New-PairFixture -Matching
    foreach ($side in $p.A,$p.B) { Set-Content (Join-Path $side.Install '_appdata_\user_ogsr.ltx') 'same' }
    $options = @{TimingOnly=$true; OptimizationPair=$true; ReverseOrder=$true}
    $res = Invoke-Pair $p $options
    Check 'reverse pair completed' (-not $res.Error) $res.Error
    $log = @(Get-Content $p.Log)
    Check 'B on first' ($log[0] -match '-Label B' -and $log[0] -match '-OptimizationMode:? On' -and $log[0] -match '-TimingOnly') $log[0]
    Check 'A off second' ($log[1] -match '-Label A' -and $log[1] -match '-OptimizationMode:? Off') $log[1]
    Check 'timing analyzer always compares A to B' ($log[2] -match 'timing.py"? .*\\A .*\\B --out')
    $p.Out += '_new'
    Add-Content (Join-Path $p.B.Install '_appdata_\user_ogsr.ltx') 'different'
    Check 'profile mismatch rejected' ((Invoke-Pair $p $options).Error -match 'Profiles differ')
}

# ===== summary ===================================================================================================
Remove-Item -Recurse -Force $root -ErrorAction SilentlyContinue
Write-Host "`n$($script:passed) checks passed, $($script:failed.Count) failed"
if ($script:failed.Count) { Write-Host ($script:failed -join "`n") -ForegroundColor Red; exit 1 }
exit 0
