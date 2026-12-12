# R4 vs R5 series runner

Author: muse-spark-1.3 (Muse Code)

`run_r5.ps1` runs a fixed serial R4 vs R5 series on one disposable install. It defaults to a read-only dry run; it hashes the inputs and prints every command. Supply PowerShell 7, a disposable game install, the identical instrumented executable used for every arm by default, its full 40-hex source revision, and a fresh output path whose parent exists:

```powershell
pwsh -File tools/renderer_research/timing/run_r5.ps1 `
  -Game E:/Gry/disposable-game -Exe E:/builds/r/xrEngine.exe `
  -Revision <40-hex> -Output E:/results/r5-01
```

For an actual run, first create an explicit `.r4-disposable` file in the game root and add `-Execute`. Close all xrEngine processes. The install requirements are the same as `run_overhead.ps1`: `bin_x64/xrEngine.exe`, `_appdata_/user_ogsr.ltx`, `profile-before.ltx`, `_appdata_/savedgames/test.sav`, `_appdata_/immersion_replay/r4_static.imr`, and existing logs and replay directories. No new install files are required. The runner replaces the executable and resets the profile for each launch. It restores both original files in `finally`; copies named `original-xrEngine.exe` and `original-user_ogsr.ltx` remain in the output for manual recovery after interruption or restoration failure. Do not run anything else against the install concurrently. A terminated PowerShell process or machine failure cannot execute `finally`.

The default order is `0a 0r 1a 1b 1r 2r 2b 2a 3b 3a 3r 4r 4a 4b 5a 5r 5b`; `0a` and `0r` are warmups. Arms `a`/`b` run the R4 path; arm `r` adds only the exact flag ` -r5`. Every command also has `-nodlssg` and the fixed replay/start arguments; `-r4_stationary` is never passed. The `-r5` flag is passed through exactly as given; engine support for it is unverified in this checkout. By default all arms use the same `-Exe`/`-Revision` and the same installed profile. Optionally, `-AExe` with `-ARevision` and `-BExe` with `-BRevision` give the `a`/`b` arms separate executables; each pair must be given together, and `r` arms always use the default pair. Pass `-Order` to override the run list for smoke (for example `-Order @('0a','0r')`); analysis of a partial order is descriptive only.

Each completed run has `id/run.json`, `id/game.log`, and the benchmark CSV named in the log. `run.json` uses the `pressure.ps1` schema including all input and artifact SHA-256 hashes (`pressure` is always null; the arm is recorded in `id` and `args`). Each launch runs under the shared T3 lock with one game process per lease (`-Owner "OGSR R5 / <id>"`, `-WaitSeconds 600`, overridable via `-Lock`); hashing and archiving stay outside the lease. The runner requires one newly named log and one newly named bench CSV and checks the logged CSV path. A failure stops the series; output is not resumable and must not be reused. Every run must pass `legacy.py` validation; the runner does not interpret benchmark rows or establish measurement validity.
