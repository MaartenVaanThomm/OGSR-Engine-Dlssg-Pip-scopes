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
| `-StrictInstall` | Stop if install files differ from the checkout. |

Example, using paths for your own install and builds:

```powershell
pwsh tools/immersion_test/run_replay.ps1 -Install <install> -Exe <original-exe> -Scenario tools/immersion_test/scenarios/hip_flick.imr -Label A -OutDir <runs> -Save <save>
pwsh tools/immersion_test/run_replay.ps1 -Install <install> -Exe <branch-exe> -Scenario tools/immersion_test/scenarios/hip_flick.imr -Label B -OutDir <runs> -Save <save>
python -I tools/immersion_test/analyze.py <runs>/A <runs>/B --out <comparison>
```

**Use an install whose gamedata matches the branch under test.** Loose `gamedata\shaders` and `gamedata\config\pip_scopes.ltx` from another branch can render wrong lens frames (for example single flat-colour frames inside the scope) that look like a regression in both builds. Keep one install per branch, copy the branch's `Game/Resources_SoC_1.0006/gamedata/shaders` and `config/pip_scopes.ltx` into it, The runner checks the relevant loose shaders and config against the checkout before launch, including with `-WhatIf`; it warns by default or stops with `-StrictInstall`. After a run, it checks `game.log` for unknown fork commands and saves any hits to `install_warnings.txt`.

Omit the second run for a single-run report. Run `pwsh tools/immersion_test/selftest/selftest.ps1` to regenerate synthetic runs and analyze them.

Each run contains `video.mp4`, the replay CSV, `game.log`, and `meta.json`. A comparison contains `report.html`, marker strips, `side_by_side.mp4` and `side_by_side_slow.mp4`. The report plots `.out` in contract units and mouse counts. Its settling threshold is 5% of the channel's whole-run peak, measured through the end of the run; later moves can therefore affect settling. RMS compares nearest timestamps within half a sample period. Clamp shading combines channels within each plotted group. Videos align to the start of the brightest run of at least two consecutive bright frames (YAVG >= 230); inspect for false positives or a missed flash if the scene itself is bright. Frame capture rate and render rate differ, so the alignment is limited by capture sampling.

Scenarios are UTF-8 lines described in [CONTRACT.md](CONTRACT.md). Put `fixed_dt` and `settle` first, `marker` before each move, and `quit` last. Mouse deltas are raw counts; tune magnitudes in-game. Release held actions explicitly.

DXGI output index ordering can differ from Windows display enumeration, particularly with multiple adapters; verify the captured monitor. The recording setup assumes the replay's settle delay leaves enough time to start ffmpeg and requires a live-game validation.

For A/B runs, lock game FPS to `1/fixed_dt` and set capture FPS to the same rate (60 for the supplied scenarios). Physics, zoom progress and `t_ms` use real time while ImmersionMotion uses `fixed_dt`.

Additional scenarios: `ads_fine` covers small ADS movements and strafing; `ads_transition` covers zoom transitions; `fire` covers firing and weapon switches; `move_misc` covers sprinting, crouching and jumping. `ads_flick_30` and `ads_flick_144` repeat ADS flicks at 30 and 144 Hz. No 30 FPS lock token exists, so the 30 Hz scenario sets only `fixed_dt`; set an external 30 FPS cap for comparable real-time physics.
