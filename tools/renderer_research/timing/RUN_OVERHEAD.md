# Overhead series runner

Author: GPT-6.1-Terra

`run_overhead.ps1` prepares a fixed serial overhead series. It defaults to a read-only dry run; it hashes the inputs and prints every command. Supply PowerShell 7, a disposable game install, two built executables outside the install, their full 40-hex source revisions, and a fresh output path whose parent exists:

```powershell
pwsh -File tools/renderer_research/timing/run_overhead.ps1 `
  -Game E:/Gry/disposable-game -CleanExe E:/builds/clean/xrEngine.exe `
  -HookExe E:/builds/hook/xrEngine.exe -CleanRevision <40-hex> `
  -HookRevision <40-hex> -Output E:/results/overhead-01
```

For an actual run, first create an explicit `.r4-disposable` file in the game root and add `-Execute`. Close all xrEngine processes. The install must contain `bin_x64/xrEngine.exe`, `_appdata_/user_ogsr.ltx`, `profile-before.ltx`, `_appdata_/savedgames/test.sav`, `_appdata_/immersion_replay/r4_static.imr`, and existing logs and replay directories. The runner replaces the executable and resets the profile for each launch. It restores both original files in `finally`; copies named `original-xrEngine.exe` and `original-user_ogsr.ltx` remain in the output for manual recovery after interruption or restoration failure. Do not run anything else against the install concurrently. A terminated PowerShell process or machine failure cannot execute `finally`.

The order is `0a 0c 1a 1b 1c 1d 1q 1s 2s 2q 2d 2c 2b 2a 3c 3a 3s 3q 3b 3d 4d 4b 4q 4s 4a 4c 5b 5q 5a 5c 5d 5s`. The 0 runs are warmups. a/b use the same clean executable; c uses the instrumented executable without flags; d adds `-r4_stationary`; q adds `-r4_capture -r4_capture_pip_window` to d; s adds `-r4_gap -r4_sun` to q. Every command also has `-nodlssg` and the fixed replay/start arguments. There are no extra warmups.

Each completed run has `id/run.json`, `id/game.log`, and the benchmark CSV named in the log. Metadata records revisions, input and archived artifact SHA-256 hashes, exact arguments, offset timestamps and exit code. The runner requires one newly named log and one newly named bench CSV and checks the logged CSV path. A failure stops the series; output is not resumable and must not be reused. It does not interpret benchmark rows or establish measurement validity.

The content hash is SHA-256 of a UTF-8 manifest: ordinal-sorted lowercase game-relative paths with `/` separators, a tab, lowercase file SHA-256, and LF per line. It covers files recursively in `gamedata` and `mods`, DLLs directly in `bin_x64`, `fsgame.ltx`, and root archives with extensions `.sq_*`, `.db*`, `.xdb*`, or `.pack`. It is checked before and after the series; input executable, reference profile, save and replay hashes are checked each launch. Hashing large installs can take time. Reparse points in the checked paths or content are rejected.
