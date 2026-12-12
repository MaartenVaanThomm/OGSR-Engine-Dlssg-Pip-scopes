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

To isolate the optimization switches on one build, point both executable paths at the same binary and both repository paths at its checkout. Keep separate installs. Before launch, set all seven `r_3dss_pip_opt_*` entries in A's `_appdata_\user_ogsr.ltx` to 0 and B's to 1. The pair runner leaves that choice to you. Save a copy of each configuration with the results if you need to reproduce the comparison.

The pair runner checks the SHA-256 of both save files before launching. If you omit `-Save`, it looks for A's newest save by name in B. Specify the name without `.sav` to make repeated runs reproducible.

These scenarios use `cmd pip_bench replay`. Leave external FPS caps off. The replay drives input at a fixed step and the bench records real frame times in a separate `.bench.csv`. Desktop recording adds load to both runs. The static bench remains available separately in [run_scope_bench.ps1](../run_scope_bench.ps1).

Repeat the reference run to estimate noise. Inspect flagged images before drawing conclusions. A faster build can traverse less world distance during the same number of input steps, and the desktop capture can miss short-lived frames. In particular, the zoom value can reach 1 while the lens is still moving into view. Check the strip for a displaced lens before treating a large difference near zoom entry as a rendering regression.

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
