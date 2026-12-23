# Immersion motion replay

Capture replay CSV and desktop video, then compare the motion channels and images. Both builds must implement the replay contract in [CONTRACT.md](CONTRACT.md); prepare the same save, settings, weapon and install resources for both runs. The runner backs up and restores `user_ogsr.ltx`.

Requires Windows, PowerShell 7, Python 3 (standard library), ffmpeg with ddagrab, NVENC, libx264, signalstats and drawtext, and an NVIDIA GPU for capture. The game must run in a client rectangle entirely on one monitor. Desktop capture and the game need to remain visible. `-WhatIf` prints the planned launch and capture without changing files.

| Runner parameter | Meaning |
| --- | --- |
| `-Install` | Game directory; defaults to `OGSR_TEST_INSTALL`. |
| `-Exe` | Built engine executable; copied under a separate name. |
| `-Scenario` | Replay script path. |
| `-Label` | Output subdirectory name. |
| `-OutDir` | Parent output directory; each label must be new. |
| `-Save` | Save name; defaults to newest `_appdata_/savedgames/*.sav`. |
| `-Fps` | Capture frame rate, default 60. |
| `-TimeoutSec` | Overall timeout, default 120 seconds. |
| `-ExtraArgs` | Additional engine command line. |
| `-RepoRoot` | Checkout used for the install check. Defaults to the checkout containing the script. |
| `-StrictInstall` | Stop if install files differ from the checkout. |

Example, using paths for your own install and builds:

```powershell
pwsh tools/immersion_test/run_replay.ps1 -Install <install> -Exe <original-exe> -Scenario tools/immersion_test/scenarios/hip_flick.imr -Label A -OutDir <runs> -Save <save>
pwsh tools/immersion_test/run_replay.ps1 -Install <install> -Exe <branch-exe> -Scenario tools/immersion_test/scenarios/hip_flick.imr -Label B -OutDir <runs> -Save <save>
python -I tools/immersion_test/analyze.py <runs>/A <runs>/B --out <comparison>
```

**Use a separate install for each branch.** Give each its own `_appdata_` and the matching shaders and `config/pip_scopes.ltx` from that checkout's `Game/Resources_SoC_1.0006/gamedata`. Mismatched shaders can leave a flat lens in both builds. Pass `-RepoRoot` to check against a different checkout. The runner checks the loose scope files even with `-WhatIf` and warns on differences. Use `-StrictInstall` to stop on a mismatch. A locally tuned config also counts as a difference. After capture, check `install_warnings.txt` for unknown fork commands in `game.log`.

Omit the second run for a single-run report. Run `pwsh tools/immersion_test/selftest/selftest.ps1` to regenerate synthetic runs and analyze them.

Each run contains `video.mp4`, the replay CSV, `game.log`, and `meta.json`. A comparison contains `report.html`, marker strips, `side_by_side.mp4` and `side_by_side_slow.mp4`. The report plots `.out` in contract units and mouse counts. Its settling threshold is 5% of the channel's whole-run peak, measured through the end of the run; later moves can therefore affect settling. RMS compares nearest timestamps within half a sample period. Clamp shading combines channels within each plotted group. Videos align to the start of the brightest run of at least two consecutive bright frames (YAVG >= 230); inspect for false positives or a missed flash if the scene itself is bright. Frame capture rate and render rate differ, so the alignment is limited by capture sampling.

Scenarios are UTF-8 lines described in [CONTRACT.md](CONTRACT.md). Put `fixed_dt` and `settle` first, `marker` before each move, and `quit` last. Mouse deltas are raw counts; tune magnitudes in-game. Release held actions explicitly.

DXGI output index ordering can differ from Windows display enumeration, particularly with multiple adapters. Check that the video shows the game and includes the initial white flash. If capture starts late, increase the scenario's `settle` delay.

For motion-only A/B runs, lock game FPS to `1/fixed_dt` and set capture FPS to the same rate (60 for the supplied scenarios). Physics, zoom progress and `t_ms` use real time while ImmersionMotion uses `fixed_dt`.

Additional scenarios: `ads_fine` covers small ADS movements and strafing; `ads_transition` covers zoom transitions; `fire` covers firing and weapon switches; `move_misc` covers sprinting, crouching and jumping. `ads_flick_30` and `ads_flick_144` repeat ADS flicks at 30 and 144 Hz. No 30 FPS lock token exists, so the 30 Hz scenario sets only `fixed_dt`; set an external 30 FPS cap for comparable real-time physics.

## Moving scope benchmarks

*Benchmark and install instructions by GPT-6.3 Astra.*

Build both revisions with replay benchmark support. Use identical saves with a working PiP scope equipped, matching graphics settings and the same window size. Keep both windows visible during their respective runs. From the repository root, adjust the example paths and save name, then run this preflight.

```powershell
$pair = @{
    RepoRootA = 'D:\src\base'
    RepoRootB = 'D:\src\candidate'
    ExeA      = 'D:\src\base\bin_x64\xrEngine.exe'
    ExeB      = 'D:\src\candidate\bin_x64\xrEngine.exe'
    InstallA  = 'D:\games\scope-base'
    InstallB  = 'D:\games\scope-candidate'
    Scenario  = 'tools\immersion_test\scenarios\scope_flick.imr'
    Save      = 'scope_test'
    OutDir    = 'D:\runs\flick-01'
    StrictInstall = $true
}
& .\tools\immersion_test\run_scope_pair.ps1 @pair -WhatIf
```

Run both builds and generate the comparison with one command.

```powershell
& .\tools\immersion_test\run_scope_pair.ps1 @pair
```

Open `comparison/report.html` under the output directory. Use a fresh directory for each pair. Repeat with `scope_walk.imr` for movement while zoomed and `scope_cycles.imr` for zoom transitions.

### Same-build optimization pairs

*Capture-free timing and profile automation by OpenAI GPT-6.3 Astra.*

Use the same binary and checkout for both sides of `$pair` above. Keep separate disposable installs. The following preflight checks the pair without launching anything.

```powershell
& .\tools\immersion_test\run_scope_pair.ps1 @pair -OptimizationPair -TimingOnly -ReverseOrder -WhatIf
```

After launch approval, omit `-WhatIf` to measure one pair. Use a fresh `OutDir` for every pair. Alternate runs with and without `-ReverseOrder` to balance launch order. A always means all seven switches off and B always means on with `-OptimizationPair`. Omit `-TimingOnly` for a separate video pass. Without `-OptimizationPair`, each side keeps its existing settings.

`-OptimizationPair` requires matching executable hashes, strict install checks and matching profiles after normalizing the switches. It saves `staged.ltx` and `exit.ltx` per side and checks the exit settings. These files show disk state only. The runner restores the original profile in cleanup and verifies both profile and save hashes. If PowerShell itself is killed during a run, close the test process and restore any surviving `user_ogsr.ltx.backup` from that side's output to its `_appdata_\user_ogsr.ltx` before retrying. Save changes trigger an error. Recreate a changed disposable save from the original.

`-TimingOnly` skips ffmpeg and requires a replay benchmark. Use the supplied scope scenarios with explicit segments ending in `seg_end`. The timing analyzer requires at least 100 counted frames and an aimed PiP pass, so keep negative controls in the visual suite. It checks matching inputs, segments, complete frame sequences and valid snapshots. It writes per-segment and overall statistics and B minus A deltas to `comparison/summary.json`. Average FPS is 1000 divided by mean frame time in milliseconds. The 1% low uses the mean of the slowest 1% of frames rounded up. A single pair gives descriptive results only. Matching replay input does not establish matching world positions.

The pair runner checks the SHA-256 of both save files before launching. If you omit `-Save`, it looks for A's newest save by name in B. Specify the name without `.sav` to make repeated runs reproducible.

These scenarios use `cmd pip_bench replay`. Leave external FPS caps off. The replay drives input at a fixed step and the bench records real frame times in a separate `.bench.csv`. Desktop recording adds load to both runs. The static bench remains available separately in [run_scope_bench.ps1](../run_scope_bench.ps1).

Repeat the reference run to estimate noise. Inspect flagged images before drawing conclusions. A faster build can traverse less world distance during the same number of input steps, and the desktop capture can miss short-lived frames. In particular, the zoom value can reach 1 while the lens is still moving into view. Check the strip for a displaced lens before treating a large difference near zoom entry as a rendering regression.

### Inventory and stationary fixture check

*Author — OpenAI GPT-6.3 Astra*

Use the same-build pair above with the new engine on both sides. Select a fresh output directory and run this preflight before requesting launch approval.

```powershell
$pair.Scenario = 'tools/immersion_test/scenarios/scope_inventory.imr'
& .\tools\immersion_test\run_scope_pair.ps1 @pair -OptimizationPair -TimingOnly -ScopeInventory -WhatIf
```

After approval, omit `-WhatIf` for two stationary launches. The scenario leaves location, god mode and inventory unchanged. It measures a single aimed window for fixture qualification. Keep using the separate stationary benchmark for the historical three-window metric.

The engine exports selected fields from merged settings before playback (`ogsr_engine/xrGame/ImmersionReplay.cpp:313`). The runner archives `resolved.inventory` and creates `inventory.json` with built-ins, default and alternate references, replacements, unreferenced items and unresolved cases. See `ogsr_engine/xrGame/Weapon.cpp:367`, `ogsr_engine/xrGame/WeaponMagazined.cpp:1800` and `ogsr_engine/COMMON_AI/clsid_game.h:104`. Treat these as candidates. A single observed identity may have several possible sources. Do not mark those sources covered without setup evidence.

Each `fixture.json` reports the observed identity, environment, first and last counted pose, runtime settings and aimed pass count. The check requires a stable identity, valid aimed PiP passes and matching staged mode on every frame when specified. The pair compares inventory and fixture metadata. For the stationary scenario (segment `still`), every counted frame must be aimed with PiP running. Position must stay within 0.001 world units of the initial sample, with identical yaw, pitch and positive PiP FOV. The same limits apply between starting poses. These checks do not qualify moving scenarios. GA uses `WP_SCOPE` alongside engine support for `W_SCOPE`. Read config hints from the resolved scope section. Inspect findings even when both runs succeed. Reprocess an archived run with `python -I tools/immersion_test/scope_inventory.py <run-folder>`.

### Reading the lens check

At zoom ≥ 0.95 the analyzer samples the central 12% of the frame width and 26% of its height. This rectangle fits inside the GA test lens at 16:9. The analyzer downsamples it to 48 × 48 grayscale pixels and checks three things.

- A standard deviation below 2.5 (`--flat-std`) flags a uniform frame immediately.
- A median absolute Laplacian of 2 or less (`--flat-lap`) for at least 8 consecutive zoomed video frames (`--flat-run`) flags missing scene detail. This catches smooth shading behind a sharp reticle. A genuinely featureless surface can also trigger it.
- Mean absolute brightness difference above 10 (`--mad-thr`) flags a pair for inspection. This measures differences in the scene as well as rendering changes. Compare against a repeat of A before attributing a difference to B.

Review the red borders in the side-by-side video and the examples in `strip_flagged.png`. See `summary.json` for machine-readable results. To change the sample without relaunching either build, pass fractional left, top, width and height to the analyzer. For example, from the output directory with `$repo` set to the checkout root, run

```powershell
python -I "$repo/tools/immersion_test/analyze.py" A B --out recheck --lens-roi 0.40,0.40,0.20,0.20 --fail-on-flags
```

The analyzer pairs frames by elapsed replay steps after the flash, then locates each sample in its own video. The side-by-side video plays both captures in real time from their flashes, so the two views may drift apart. For matching replay positions use the flagged strip.

By default the analyzer samples 600 frame pairs for long runs, retains additional flagged pairs and shows up to 16 examples in the strip. Use `--max-samples` and `--max-strip` to adjust these limits. With `--fail-on-flags`, error-level findings return exit code 3.

For a suite, group run folders by build with matching scenario names, for example `A/flick`, `B/flick`, `A/walk` and `B/walk`. Passing those parent folders to the same analyzer produces `index.html` with a section per scenario. Timing deltas are B minus A. Negative frame-time deltas mean B was faster.

### Live validation on 2026-12-12

GPT-6.3 Astra ran the GA `test` save at 2560 × 1440 DLAA with 60 FPS desktop capture. Both installs used the same Release x64 executable (SHA-256 prefix `624dadc19b49c780`) with the seven optimization switches off in A and on in B. Each pair had identical non-flash inputs, matching replay and benchmark frame indices, valid snapshots and no missing aimed PiP passes. The zoom scenario completed ten cycles per side.

| Scenario | Counted frames per side | A mean ms | B mean ms | Pairs above MAD 10 out of 600 |
|---|---:|---:|---:|---:|
| Flick | 3,060 | 11.03 | 9.61 | 66 |
| Walk | 2,200 | 11.30 | 10.82 | 388 |
| Zoom cycles | 2,000 | 9.53 | 9.12 | 47 |

These are harness checks from single recorded runs. Background analysis overlapped some captures. The flick 1% low fell from 69.15 to 65.70 FPS despite the lower mean frame time. Use repeated runs without capture for performance decisions.

The revised detector found no flat frames in the six captures or a repeat of walk A. Comparing walk A with that repeat flagged **431 of 600** image pairs. Movement and zoom timing can change the visible scene even with identical input. Use the images for diagnosis and keep threshold failures visible.

As a negative control, the archived PR #8 `fix_ads_flick_30` log exposed all seven unknown optimization commands. The original whole-region variance check missed every broken frame. The revised defaults flagged 160 of 163 zoomed video frames and `--fail-on-flags` returned 3.

### Isolated GA setup probes

*Author — OpenAI GPT-6.3 Astra*

Generate inputs offline from an archived GA inventory. Use fresh directories. The default chooses one source per scope plus location probes. Add `--all-pairs` to generate every configured source for calibration. Check `plan.json` for unpaired IDs. Only the generated cases belong in this runner.

```powershell
$root = 'E:\Gry\OGSR-issue10'
python -I tools/immersion_test/scope_cases.py "$root/inventory-01/A/inventory.json" "$root/inputs-01"
$files = (Get-ChildItem "$root/inputs-01/*.imr" -File | Sort-Object Name).FullName
# Live step only after approval. The runner takes the shared lock internally.
& ./tools/immersion_test/run_fixtures.ps1 -Install "$root/A" -Exe bin_x64/xrEngine.exe -Scenario $files -OutDir "$root/qualification-01" -Mode Off
```

Each case starts from the same disposable `test` save. The runner holds the shared PowerShell 7 lock through process exit and cleanup, then analyzes the archive outside the lock. Never nest the lock.

On another machine, point `OGSR_TEST_LOCK` at the shared `Invoke-TestLock.ps1` wrapper before starting the matrix. For a direct `run_fixtures.ps1` invocation, `-TestLockPath` takes precedence. The default is `$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1`. A missing wrapper stops the run before launch. For other game, GPU and focus tests on this PC use the wrapper in `$HOME/.t3/projects/t3-setup/test-lock/README.md`. Build and analyze offline without it.

The analyzer requires one fresh spawn and equip sequence in the game log, the expected source mapping, a matching active object ID, god mode, matching destination and weather, full zoom, 100 stationary samples and the final sample marker. The benchmark setting stays enabled on controls, while the actual PiP pass must remain absent. A rejected setup does not establish a renderer regression. Check `game.log` and the paired CSVs. These short probes do not establish timing or visual equivalence.
For a coverage audit, run `python -I tools/immersion_test/fixture_report.py <inputs> <batch> [<another-batch> ...] --out <report.json>`. It rechecks the raw data, compares the archived scenario with the generated file, and rejects mixed executable, save, profile, optimization or resolved inventory fingerprints. Use separate reports for A and B, or pass `--repeat <on-batch>` to the Off audit to validate a second run of each continuity scene with all seven switches on. Missing or duplicate cases fail the audit. Unpaired sections are listed separately for investigation.

For a new GA survey, copy the calibration scenario generated for `wpn_addon_scope_pso__wpn_ak74` as `scope_survey.imr` and run it alone through the same locked runner. This reserved filename adds navigation and weather diagnostics to the game log. It samples every eleventh walkable vertex within 125 units and reports static ray lengths up, +Z, +X, −Z and −X from eye height, capped at 150. It also checks the GA orphan section and attempts a separate inventory spawn if a visual is configured. Keep the survey out of timing runs.

## Tagged route captures

*Author — OpenAI GPT-6.3 Astra*

Use the Phase 5 generated fixture as input. Keep the stationary qualification as a separate preflight. The default route enters, holds, pans and reverses horizontally and vertically, flicks, recovers and exits. Add `--traverse` for forward, lateral and return movement, `--zoom` for two 32-step wheel sweeps on adjustable PiP fixtures, and `--cycles` for two interrupted entries followed by crouched holds. Each script tick is one presented game frame. The 10 ms input clock differs from wall time.

```powershell
$root = 'E:/Gry/OGSR-issue10'
$out = "$root/next-capture"  # fresh directory
New-Item -ItemType Directory $out
$t = 'tools/immersion_test'
python -m venv "$out/venv"
$py = "$out/venv/Scripts/python.exe"
& $py -m pip install opencv-python-headless==5.1.0.95 numpy==2.5.5
python -I "$t/scope_route.py" "$root/phase5/full/wpn_addon_scope_pso__wpn_ak74.imr" "$out/calibration.imr" --traverse
foreach ($label in 'ref','repeat','candidate') {
    $install,$mode = if ($label -eq 'candidate') { 'B','On' } else { 'A','Off' }
    & "$t/run_fixtures.ps1" -Install "$root/$install" -Exe bin_x64/xrEngine.exe -Mode $mode -Scenario "$out/calibration.imr" -OutDir "$out/$label" -CaptureRoute
}
& $py -I "$t/scope_video.py" "$out/ref/calibration" "$out/reference.json"
& $py -I "$t/scope_video.py" "$out/ref/calibration" "$out/repeat/calibration" "$out/reference-check"
& $py -I "$t/scope_video.py" "$out/ref/calibration" "$out/candidate/calibration" "$out/comparison"
& $py -I -m unittest discover -s "$t/selftest" -p 'test_*.py'
```

Obtain operator approval for the live block. The fixture runner takes the shared lock internally per launch, checks for other processes and waits through cleanup. Leave the client visible. Capture uses the full client rectangle, NVENC CQ 17 at 90 Hz, and a 60 FPS game cap. Keep timing passes separate. All Python analysis runs offline on the CPU. The normal standard-library suite skips the OpenCV tests when dependencies are absent.

One input audits the CSVs, route, timestamps and recording. Two inputs also screen matched video and write `report.json`, MJPEG review clips at half speed, and PNG strips for first, worst and last ticks. Each strip shows reference, comparison and a heatmap with reference rings. Source URIs and presentation timestamps point back to the full recordings. Exit 0 means screened, 2 means review, 3 means incomplete, and processing errors raise exceptions. Check both events and invalid ticks even on exit 2. Never infer a pass for an absent image.

The current profile uses 640 × 360 luminance on 16:9 video. The verified calibration inner radius is 57 pixels. Supply a visually verified `--radius` for other circular PiP optics. Controls use full-frame checks only. The tracker fits a dark housing and scores the candidate against the reference mask. Read region arrays as mean absolute difference, peak 11 × 11 mean difference and pixel count above 50. The central disk is a reticle proxy. Inspect fine or color-only changes at native resolution. Unmatched poses, ambiguous reference fits and failed background correlation are excluded with reasons. Treat all spatial thresholds as provisional until the pilot.

### Phase 7 pilot

Use PowerShell 7 from the checkout with the Phase 6 video environment and the same two disposable GA installs. The pilot scripts below acquire the shared mutex inside each individual launch and release after cleanup. Do not wrap them again. Get operator approval before live runs. The following example uses a fresh directory, a previously exported inventory and one recording rate for every route. The historical 90 fps calibration runs are separate.

```powershell
$base = 'E:/Gry/OGSR-issue10'
$dest = "$base/pilot-fresh"
$t = 'tools/immersion_test'
$py = "$base/phase6/venv/Scripts/python.exe"
& $py -I "$t/scope_pilot.py" "$base/inventory-01/A/inventory.json" "$dest/cases"
if ($LASTEXITCODE) { throw 'Pilot generation failed' }
$cases = (Get-ChildItem "$dest/cases/*.imr" | Sort-Object Name).FullName
foreach ($batch in 'ref','repeat','candidate') {
    $side, $mode = if ($batch -eq 'candidate') { 'B','On' } else { 'A','Off' }
    & "$t/run_fixtures.ps1" -Install "$base/$side" -Exe bin_x64/xrEngine.exe -Scenario $cases -OutDir "$dest/$batch" -Mode $mode -CaptureRoute -CaptureFps 120
}
# Run after capture, with no background decoder or other heavy workload.
& "$t/run_pilot_timing.ps1" -InstallA "$base/A" -InstallB "$base/B" -OutDir "$dest/timing"
```

The timing script validates six pairs, saves a summary and throws on an inconclusive or failed gate. Recompute offline with `python -I tools/immersion_test/pilot_timing.py <timing-root> <fresh-json>`. The analyzer regenerates derived inventory and fixture JSON from the raw evidence. The post-run NVIDIA snapshots are advisory and taken after release. They cannot establish GPU load or clock stability during the measurement.

For offline comparisons use the existing tagged video analyzer and the pilot summary tool. Inspect same-mode reports before interpreting candidate results. All reports preserve exclusions and events. The summary command is descriptive and has no acceptance exit code.

```powershell
$reports = foreach ($batch in 'repeat','candidate') {
    foreach ($path in $cases) {
        $case = [IO.Path]::GetFileNameWithoutExtension($path)
        $opts = @()
        if ($case -eq 'special') { $opts = @('--radius','70') }
        if ($case -in 'interior','window') { $opts = @('--radius','75') }
        $out = "$dest/reports/$batch/$case"
        if (Test-Path $out) { throw "Use fresh output for $case" }
        & $py -I "$t/scope_video.py" "$dest/ref/$case" "$dest/$batch/$case" $out @opts | Out-Host
        if ($LASTEXITCODE -notin 0,2,3 -or !(Test-Path "$out/report.json")) { throw "Analysis failed for $case" }
        $out
    }
}
& $py -I "$t/pilot_coverage.py" @reports --out "$dest/coverage.json"
```

See [pilot results and interpretation](../../docs/optimization/PHASE7_PILOT.md). A recording rate of 120 fps requires encoder and display headroom. It cannot guarantee that desktop capture sees every presented frame.

## Phase 8 stationary matrix

Author — OpenAI GPT-6.3 Astra

Run from the repo root. Use the Phase 6 Python environment with NumPy and OpenCV. The base directory contains the two isolated installs A and B and the original `inventory-01/A/resolved.inventory`. Only `run` launches games. Obtain operator approval first. Each launch calls `run_fixtures.ps1`, which acquires the shared PowerShell lock internally and releases it after cleanup. Never wrap the matrix in a second lock. Avoid concurrent software encoding during live tests and keep all offline processing outside the lock.

```powershell
$b = 'E:/Gry/OGSR-issue10'
$py = "$b/phase6/venv/Scripts/python.exe"
$m = 'tools/immersion_test/scope_matrix.py'
$root = "$b/phase8"
$name = 'calibration__wpn_addon_scope_pso__wpn_ak74'
# Once per fresh output root
& $py -I $m plan $b $root
# After approval, supply one to eight distinct names from manifest.json
& $py -I $m run $b $root $name
# Offline integrity scan and report refresh
& $py -I $m check $b $root
```

Open `index.html` for the case table and links. `coverage.json` includes every pending, partial or measured case and unpaired IDs. The manifest fixes the executable, harness files, source inventory, save, input profiles, scripts and schedule. It covers each source pairing at calibration and one representative per available scope in six more scenes. Movement here is a stationary camera sweep. The timing window is the Phase 5 still fixture, 100 counted frames per launch. The seven-scene schedule excludes walking, interrupted transitions, extra graphics modes and other maps. See [the broader plan](../../docs/optimization/EXPANDED_TEST_PLAN.md).

Each case records two independent Off references and one On candidate at 120 fps acquisition, then six alternating capture-free pairs. The timing report uses Phase 7 statistical gates. Controls must show no aimed PiP passes. Compare Off/Off before interpreting Off/On. Read the excluded ticks, transition gaps, flags and paired clips. A missing mask prevents regional comparison. The three pilot radii are provisional and limited to their specific source pairings. Controls use full-frame checks only. Human review remains mandatory.

Repeat the same run command to resume. Each completed launch and comparison has a sibling SHA-256 file. A mismatch or an unsealed folder stops the run. Inspect failures, verify cleanup and archive the affected unsealed folder outside the matrix before retrying. Preserve evidence of failures. Use a fresh root for a deliberate rerun or changed inputs. Keep the 20 GiB reserve and 2 GiB working allowance on the output volume. These are preflight checks before each new step, not a size guarantee. The full integrity scan reads every recorded byte.

### Calibrating additional lens masks

Author — OpenAI GPT-6.3 Astra

Use the existing matrix root on V: and the Python environment above. The capture command stages the same Off reference as the matrix runner and uses the same per-launch lock. It accepts up to eight named PiP calibration representatives. A subsequent matrix run checks the seal and reuses the recording. Run inspection outside the lock and away from timing measurements.

```powershell
$root = 'V:/OGSR-issue10/phase8'
$masks = 'tools/immersion_test/archive/masks.py'
$name = 'calibration__wpn_addon_scope_detector__wpn_ak74'
& $py -I $masks capture $root $name
& $py -I $masks inspect $root $name --out 'V:/OGSR-issue10/masks-01'
```

Inspection proposes the radius with the best worst correlation across the six segment midpoints. It then fits every captured sweep tick and saves the midpoints plus the weakest frame in `preview.png`. Compare the raw left column against the boundary on the right. Check missing ticks, low scores and center stability in `fit.json`. To inspect a different radius, repeat inspection with `--radius` in 640 × 360 pixels and a fresh output directory. A high score can track the wrong ring. The proposal does not change the manifest or qualify another pairing. Keep unverified masks pending. For a visually confirmed radius use the offline paired analyzer with `--radius` and separate report directories.

### Offline compact copies

After a batch, choose fresh output names outside the case folder. The first command packages all non-media evidence and the manifest in a ZIP and verifies each member by SHA-256. The second uses CPU libx264 at CRF 23, checks every frame timestamp and decoded tag against the original and writes a receipt. A failed conversion is unusable even if a partial file exists. Neither command removes originals. Keep approved references and unresolved evidence. A review copy is lossy and cannot substitute for original pixels in comparison or for a resumable case.

```powershell
$archive = 'tools/immersion_test/archive/compact.py'
& $py -I $archive traces $root $name "$root/$name.zip"
& $py -I $archive proxy "$root/$name/ref/video/video.mp4" "$root/$name-review.mp4"
```

### Representative Phase 8 runs

OpenAI GPT-6.3 Astra

Use one writer per matrix. The [selection](../../docs/optimization/EXPANDED_TEST_PLAN.md#phase-8-selection) covers 161 representative cases. Only 21 record video. The two commands that launch games are `run` (one to eight explicit names) and `queue` (resumable sample). Both use the fixture runner's per-launch lock. Leave the outer shell unlocked. Use the isolated video Python environment.

```powershell
$py = 'E:/Gry/OGSR-issue10/phase6/venv/Scripts/python.exe'
$root = 'V:/OGSR-issue10/phase8'
$selected = 'tools/immersion_test/archive/selected.py'
& $py -I $selected list $root
& $py -I $selected check $root calibration__wpn_addon_scope_pso__wpn_ak74
# Only with game approval
& $py -u -I $selected queue $root
```

The queue checks inputs before each case. It starts with one timing-only control, then prioritizes video and runs remaining timing cases. It stops on a failed step, a timing gate classified as regression or a PAUSE file in the matrix root at a case boundary. Let the active test finish cleanup. Resume with the same command after resolving the cause. Existing regressions stop the queue again until reviewed. Use explicit `run` for independent cases. A second writer can invalidate evidence checks.

Timing-only cases live under `timing-only/<case>` with six AB/BA pairs and per-launch seals. Original video cases keep their original layout. Offline `check` with no names verifies both sets and writes `selected.json` with primary results. The legacy matrix index excludes timing-only cases. The queue writes `queue.json` after each case with verified results from this invocation, including supplemental screens. Remaining names may already have sealed evidence from earlier runs.

For the 11 provisional calibration masks, `archive/screen.py` verifies source seals and writes separate AA and AB reports under the output directory. Review `screen.json` for weak fits, center jumps, exclusions and flags. Inspect the accompanying clips. The mask applies only to its named pair. To reproduce a single screen offline after the case completes, run the following command.

```powershell
& $py -I tools/immersion_test/archive/screen.py $root "$root/scores" calibration__wpn_addon_scope_detector__wpn_ak74
```

For offline `masks.py inspect`, `--radius` sets the scoring boundary and `--tracking` sets an independent housing radius. Use `--narrow` for a narrow dark rim. All units are pixels at 640 × 360. Neither screening nor timing confers human acceptance.

#### Review snapshot

Run `& $py -I tools/immersion_test/archive/review.py $root` to refresh `representative.html` on V:. This offline command reads summaries and the current queue checkpoint. It checks summary hashes for video cases and matches timing-only results to the queue. It skips unfinished reports and leaves all evidence intact. Rebuild the snapshot after new cases finish. The report links to full timing samples, comparison data, flagged intervals and clean samples. A missing or unresolved case blocks sign-off. Use the complete integrity checks after the queue stops.

For a fresh reproduction after the queue exits, choose an unused directory on V: and a case ID from the report or list. Keep the approved build and profiles unchanged. The following example repeats the calibration case using the per-launch lock. The second command launches the game and requires approval.

```powershell
$fresh = Join-Path 'V:/OGSR-issue10' ('recheck-' + (Get-Date -Format yyyyMMdd-HHmmss))
& $py -I tools/immersion_test/scope_matrix.py plan E:/Gry/OGSR-issue10 $fresh
if ($LASTEXITCODE -eq 0) {
    & $py -I $selected run $fresh calibration__wpn_addon_scope_pso__wpn_ak74
}
```

Record the build hash, exact case ID, comparison, tick range and verdict in the review notes outside the sealed evidence folders. Inspect the original color recordings for small detail and color changes. The analysis strips are reduced grayscale previews.

#### Interrupted launches and brightness checks

If the timing runner exits before creating its destination and a game or capture process is still present, the coordinator waits outside the lock for up to 600 seconds. It allows up to two retries, each through the original fixture runner and mutex. A partial destination still requires inspection. On resume, the queue keeps the previous checkpoint visible while verifying its completed prefix. A changed result or prior regression stops the run.

For a broad change that also affects Off/Off, compare the later Off recording with On. Keep the primary results and all original thresholds. Run offline between timing batches. The optional still probe reads tick 250 for the available supplemental calibration masks. It is a diagnostic only. The full comparison verifies case seals, uses the same masks and writes separate reports under later-off. The review snapshot shows those reports alongside AA and AB.

```powershell
& $py -I tools/immersion_test/archive/still_probe.py $root 'V:/OGSR-issue10/still-250-fresh'
& $py -I tools/immersion_test/archive/repeat_ab.py $root "$root/later-off" calibration__wpn_addon_scope_kashtan__wpn_ak74
& $py -I tools/immersion_test/archive/review.py $root
```


## Attachment menu tests

*Author — Kimi K3.2 Flash*

These scenarios and `menu_check.py` exercise the weapon attachment menu through replay input commands (`key`, `cursor`, `give`), not by calling the actor directly. They never patch `wpn_attach_menu.script` or engine code. Thresholds below are constants in `menu_check.py`; failing checks on a build are reported as results, not worked around.

Every attachment-menu scenario starts with `fixed_dt 0.01`, `settle 3500`, `cmd r_fps_lock fpslock60`. The 60 FPS lock is needed because `InspectMotion` advances on real `Device.fTimeDelta` while script `wait` uses `fixed_dt`: unthrottled ~300 FPS makes a 2 s script hold only ~0.6 s real, shorter than the 0.64 s `menuReady` (phase 0.8) threshold. Instant commands run on one CSV row until a `wait` breaks the frame loop, so each state `marker` line is immediately followed by `wait` (≥20 ms, since `wait 10` finishes inside one `fixed_dt` budget and does not break) to isolate marker rows from later actions.

| Scenario | Install (save, menu key) | Input sequence and purpose |
|---|---|---|
| `menu_smoke.imr` | OGSR-pr9 (`pr9`, `kC`) | Idle, hold `kC` 2 s script time with `open`/`held` markers, `cursor 345 190` over a card, release, `closed`, 1.5 s settle. |
| `menu_toggle.imr` | OGSR-pr9 | Six fast `kC` down/up presses 100–300 ms apart (`burst_start`..`burst_end`), then 1.5 s settle. Hold-mode re-entry/`wait_release` behaviour. |
| `menu_walk.imr` | OGSR-pr9 | Bound forward `kW` held, sprint toggle `kX` tapped via `key`, menu opened while moving and kept open for 2 s, then closed. Camera blocking is **untested**: replay `mouse` dispatches straight to the actor, so no `mouse` is sent. |
| `menu_blocked.imr` | OGSR-pr9 | With menu open, press fire (`mouse1`), aim (`mouse2`), reload bound key (`kR`), slot `k4` (`wpn_4`) and next weapon `kT` (`wpn_next`). `k1`–`k3` are menu hotkeys so `k4` and `kT` test non-menu slot actions. |
| `menu_fire_after_close.imr` | OGSR-pr9 | `cmd hud_crosshair_hard on`, aim off. Five separate open/close cycles firing one `mouse1` shot after `wait 50/150/250/400/900` ms script time (`shot_<D>` marker). Finding B4. |
| `menu_ads_after_close.imr` | OGSR-pr9 | Control aim with no menu (`mouse2` held, `ctrl_settled`), then menu open/close, `wait 50`, aim held (`b5_ads_start`) until `b5_settled`. Finding B5. |
| `menu_addon_basic.imr` | OGSR-pr9 | `give wpn_addon_scope`; detach then re-attach current scope on `wpn_val` with `k3`. Then drops original active item in memory (`kBACKSLASH`, save file unchanged), `give wpn_ak74` and `give wpn_addon_silencer`, equips with `k2`, toggles silencer twice with `k1`. |
| `menu_scope_swap.imr` | OGSR-pr9-ga (`pr9ga`, default `kB`) | Drops active item in memory (`kG`), `give wpn_ak74`, `wpn_addon_scope_pso`, `wpn_addon_scope_kobra`; equips with `k2`; attaches PSO via menu (`k3`), cycles with `kRIGHT`, swaps with `k3`, waits 2 s, closes. Finding B2. |
| `menu_swap_close_100ms.imr` | OGSR-pr9-ga (`pr9ga`, `kB`) | `give wpn_addon_scope_kobra`, open menu, 4× `kRIGHT` to Kobra, press `k3` and release `kB` ~100 ms later; swap must complete Kobra attach while menu stays closed. |
| `menu_swap_back_to_pso.imr` | OGSR-pr9-ga | Swap PSO→Kobra via menu, then reopen and swap Kobra→PSO (`kRIGHT` once + `k3`), checking both directions. |
| `menu_swap_switch_weapon.imr` | OGSR-pr9-ga | `wpn_abakan_pso` given, equipped via inventory double-click and gets PSO attached via menu (`abakan_pso_ready`), switch back to AK-74 (`ak_ready`), start PSO→Kobra swap, switch to `wpn_abakan_pso` via `k2` ~150 ms script time after k3 and wait 4 s. Second weapon must keep its PSO and no inventory item may be lost. |
| `menu_console.imr` | OGSR-pr9 | Opens console via `key kGRAVE`, injects `kC` down/up while console open, closes console with `cmd hide` (`Level().IR_OnKeyboardPress` cannot reach console's input editor callbacks to close it). Finding B6. |

`menu_check.py <run dir> [<reference run dir>] --out <dir>` uses only Python 3 stdlib plus ffmpeg (and imports `analyze.load` for flash-aligned still timing). It fails loudly (exit 2, never a silent pass) on missing `meta.json`/`game.log`/`video.mp4`/CSV, an empty CSV, missing required columns, ragged rows or missing required markers, and writes outputs into `--out` even when rule checks or findings fail:

- Preconditions and findings are both checks: every scenario with a finding adds a `finding_not_reproduced` check. `summary.json` and stdout print `PASS`/`FAIL` lines with measured numbers; exit code **0** only when all precondition/rule checks pass AND every finding verdict is `not reproduced`, exit code **1** on any precondition failure OR a finding verdict of `reproduced` or `inconclusive` (both runs checked when a reference run is given), exit code **2** on structural input errors.
- `stills/<marker>.png` for every marker label (or `stills/A/` and `stills/B/` with two runs), aligned to the video's white-flash onset.
- With a reference run: `side_by_side.mp4` (A left, B right, labelled, aligned on flash) and `index.html` linking both original videos and the side-by-side video with check tables and marker stills. For `menu_smoke` pairs `summary.json` also records per-`hud_*` noise (`idle_std` per run and nearest-sample `noise_rms_a_b` computed with `analyze.py`'s formula).
- `column_changes.json`: every CSV row where `active_section`, `scope_section`, `addon_flags` or `inv_count` changes (plus per-column counts in `summary.json`).

Checks and finding verdict rules (all thresholds are constants at the top of `menu_check.py`):

- `menu_smoke`: `ui_menu` 0→1→0; `hud_*` excursion from pre-open idle mean >0.05 rad (angles) or >0.01 m (positions) while `ui_menu=1`; post-close last-500 ms mean within 0.01 rad / 0.005 m of idle mean.
- `menu_toggle`: menu opens during burst (`ui_menu` max = 1) and `ui_menu` has zero transitions in the final 1 s. Burst transition count and final `ui_menu` are reported.
- `menu_walk`: `ui_menu=1` on all interior rows between `walk_open` and `walk_open_late`, and real actor horizontal movement from `actor_x`/`actor_z` CSV columns in that open window has path length > 0.5 m, mean speed > 0.4 m/s and mean speed > 2× stopped mean speed (stopped window starts at `stopped`+100 ms). To get `actor_x`/`actor_z`/`actor_y` columns in a non-timing scenario, `menu_walk.imr` adds `cmd pip_bench replay` as a leading command after `cmd r_fps_lock fpslock60` and then re-applies non-leading `cmd r_fps_lock fpslock60` after `marker bench_started` + `wait 20` because `PipBench_ReplayStart` executes `r_fps_lock nofpslock` after leading commands. `cam_y` is jump/land/crouch impulse-driven and is not a walking proxy. Camera blocking is reported as untested.
- `menu_blocked`: `ui_menu=1` throughout `[open, presses_end]`; `ammo` min = max = baseline, `active_section` identical, `zoom` max |deviation| ≤ 0.001.
- `menu_fire_after_close` (B4): preconditions (menu opened and closed each cycle, `ammo` drops ≥1 within 200 ms after each shot) must hold, else finding verdict is `inconclusive`. Finding is `reproduced` when `hypot(shot_yaw_err, shot_pitch_err)` at `shot_50` or `shot_150` exceeds `max(0.01, 1.5*err_900 + 0.002)` rad, else `not reproduced`. Signed yaw/pitch errors and actual `t_ms` offsets after close are also reported.
- `menu_ads_after_close` (B5): compares the B5 aim transition against the control aim transition time-aligned to each aim start (aim start = first row in the segment window where frame-to-frame `zoom` rises by >0.05). Preconditions: control settled `zoom` >0.5 and both aim starts found, `b5_open` `ui_menu=1`, menu closed (`ui_menu=0`) between `b5_closed` and `b5_ads_start`, and at least 10 B5 hold rows with `zoom >= 0.99` (up to `b5_settled`+150 ms) inside the overlap of both contiguous `zoom >= 0.99` spans relative to each aim start, each linearly interpolated between bracketing control `t_ms` rows (0 unmatched rows). Finding is `reproduced` if over those rows `max |hud_yaw/y/pitch/roll diff|` > 0.02 rad or `max |hud_x/y/z diff|` > 0.01 m, else `not reproduced` (plus `zoom` >= 0.99 gating); `inconclusive` if any precondition/match check fails. Any verdict other than `not reproduced` fails the overall check (exit 1).
- `menu_addon_basic`: scope phase keeps one `active_section`, scope bit (`addon_flags & 1`) goes 1→0→1 with `scope_section` emptied at detach and non-empty at re-attach, and `inv_count` rises on detach then falls on re-attach. Silencer phase requires `active_section == wpn_ak74` at all four markers, silencer bit (`addon_flags & 4`) toggles on first press and back on second, `inv_count` changes on toggle and returns (`inv_1 != inv_ready`, `inv_2 == inv_ready`).
- `menu_scope_swap` (B2): preconditions: `active_section == wpn_ak74` at `equipped`, menu open at `menu_open` and `kobra_selected` and closed after `after_close`, and `scope_section == wpn_addon_scope_pso` with scope bit at `pso_attached` (else scenario precondition check fails and finding is `inconclusive`). Given preconditions, `reproduced` if on the settled window `[after_2s, after_close]` any row lacks `scope_section == wpn_addon_scope_kobra` (swap did not finish kobra attach during the 2 s wait) or drops scope bit (`addon_flags & 1`), or net `inv_count` change (`after_close` minus `kobra_selected`) ≠ 0, or full `inv_sections` at `after_2s`/`after_close` ≠ `kobra_selected` with Kobra moved from bag to weapon, PSO moved from weapon to bag and old/new weapon variant exchanged (`inv_sections_exact_exchange`); otherwise `not reproduced`. GA's `scope_respawn_wpn_addon_scope_*` config maps scope attach to weapon section variants (`wpn_ak74`→`wpn_ak74_pso` for PSO, `wpn_ak74_cobra` for kobra), so `active_section` changes from `scope_respawn` are reported in detail and `column_changes.json` rather than treated as anomalies on their own. Scenario uses four `kRIGHT` steps after PSO because `scope_names` order places `pso2`, detector and night scopes between PSO and kobra.
  - Inventory item sections before/after are provided by the appended `inv_sections` harness column (last CSV column, after `ammo`): sorted `section:count` entries of `inventory().m_all` joined by `;` and written via `WriteField`, documented in `CONTRACT.md`. `menu_check.py` prints `INV_SECTIONS` lines and saves `inv_sections_at_markers` in `summary.json`; B2 also compares full `inv_sections` multisets (not just `inv_count`). Without `inv_sections`, exact sections cannot be listed by an existing console command, `game.log` lines or older CSV columns; `inv_count` alone cannot separate a lost scope from a duplicated weapon, and `scope_section` is `CWeapon::GetScopeName()` (set at construction from `scope_name`; GA `scope_respawn` respawns a new variant weapon object with its own `scope_name`).
- `menu_swap_close_100ms`: menu open before `k3` and closed from `menu_closed_100` onward (`ui_menu=0` max after close = 0), `pso_attached_before_swap` (`scope_section=wpn_addon_scope_pso`, scope bit set) at `kobra_selected`, and all rows in `[after_wait-1000, after_wait]` have `scope_section=wpn_addon_scope_kobra`, scope bit set and `ui_menu=0`. Full `inv_sections` at `after_wait` must equal `kobra_selected` with Kobra→weapon, PSO→bag and weapon variant exchanged (`inv_count` unchanged).
- `menu_swap_back_to_pso`: first swap puts Kobra on weapon (`scope_section=wpn_addon_scope_kobra`, scope bit set) at `after_first_swap`; `ui_menu` 1 at `back_selected`/`after_back` and 0 at `closed_end`; all rows `[after_back, closed_end]` have `scope_section=wpn_addon_scope_pso` and scope bit set; `inv_sections` at `closed_end` equals `after_first_swap` with PSO→weapon and Kobra→bag (and weapon variant exchanged) and `inv_count` back to `before`/`after_first_swap` value.
- `menu_swap_switch_weapon`: preconditions `abakan_pso_ready` has `active_section=wpn_abakan_pso` with PSO attached (`scope_section` and scope bit), `ak_ready` and `kobra_selected` have PSO on AK, `wpn_abakan_pso:1` present in `inv_sections` and `active_section` reaches `wpn_abakan_pso` within `[weapon_switched-50, weapon_switched+600]` ms. Pass requires all rows in `[after_4s-1500, after_4s]` to keep `active_section=wpn_abakan_pso`, `scope_section=wpn_addon_scope_pso` and scope bit set (`second_weapon_kept_its_pso`), and `inv_sections` at `after_4s` to equal the exact post-detach cancel state of `kobra_selected` (`wpn_ak74_pso`→`wpn_ak74` base replacement, detached PSO added to `m_all` (+1 count in `m_all` and `inv_count`), Kobra still in bag, every other section unchanged, `inv_count` at `kobra_selected`+1).
- `menu_console` (B6): scenario check requires a `ui_menu=0` baseline before console and non-empty windows. Finding `reproduced` if `ui_menu` reaches 1 either while the console is open after injecting the menu key or after `cmd hide` closes the console; `not reproduced` if `ui_menu` stays 0 throughout. Both `ui_menu` maxima and last-1s mean are printed to distinguish transient opening from a stuck menu.

Offline self-test (synthetic tiny videos and CSVs, includes deliberately bad rule, missing-marker, empty-CSV and missing-file inputs, plus B4 verdict unit cases): `python -I tools/immersion_test/selftest/test_menu_check.py`.
