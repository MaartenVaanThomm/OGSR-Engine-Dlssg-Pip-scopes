# R4 vs R5 series runner

Author: muse-spark-1.3 (Muse Code) · Handoff update by GPT-6.3 Astra (Codex)

`run_r5.ps1` runs a fixed serial R4 vs R5 series on one disposable install. It defaults to a read-only dry run; it hashes the inputs and prints every command. Supply PowerShell 7, a disposable game install, the identical instrumented executable used for every arm by default, its full 40-hex source revision, and a fresh output path whose parent exists:

```powershell
pwsh -File tools/renderer_research/timing/run_r5.ps1 `
  -Game E:/Gry/disposable-game -Exe E:/builds/r/xrEngine.exe `
  -Revision <40-hex> -Output E:/results/r5-01
```

For an actual run, first create an explicit `.r4-disposable` file in the game root and add `-Execute`. Close all xrEngine processes. The install requirements are the same as `run_overhead.ps1`: `bin_x64/xrEngine.exe`, `_appdata_/user_ogsr.ltx`, `profile-before.ltx`, `_appdata_/savedgames/test.sav`, `_appdata_/immersion_replay/r4_static.imr`, and existing logs and replay directories. No new install files are required. The runner replaces the executable and resets the profile for each launch. It restores both original files in `finally`; copies named `original-xrEngine.exe` and `original-user_ogsr.ltx` remain in the output for manual recovery after interruption or restoration failure. Do not run anything else against the install concurrently. A terminated PowerShell process or machine failure cannot execute `finally`.

The default order is `0a 0r 1a 1b 1r 2r 2b 2a 3b 3a 3r 4r 4a 4b 5a 5r 5b`; `0a` and `0r` are warmups. Arms `a`/`b` run the R4 path; arm `r` adds only the exact flag ` -r5`. Every command also has `-nodlssg` and the fixed replay/start arguments; `-r4_stationary` is never passed. The [measured build](../../../docs/renderer/phases/PHASE_5.md#stationary-gameplay) runs R4 scene commands through D3D11On12 with native D3D12 composition under `-r5`. Use `-MatchedTaa` to reproduce the published gameplay comparisons. By default all arms use the same `-Exe`/`-Revision` and the same installed profile. Optionally, `-AExe` with `-ARevision` and `-BExe` with `-BRevision` give the `a`/`b` arms separate executables; each pair must be given together, and `r` arms always use the default pair. Pass `-Order` to override the run list for smoke (for example `-Order @('0a','0r')`); analysis of a partial order is descriptive only.

Each completed run has `id/run.json`, `id/game.log`, and the benchmark CSV named in the log. `run.json` uses the `pressure.ps1` schema including all input and artifact SHA-256 hashes (`pressure` is always null; the arm is recorded in `id` and `args`). Each launch runs under the shared T3 lock with one game process per lease (`-Owner "OGSR R5 / <id>"`, `-WaitSeconds 600`, overridable via `-Lock`); hashing and archiving stay outside the lease. The runner requires one newly named log and one newly named bench CSV and checks the logged CSV path. A failure stops the series; output is not resumable and must not be reused. Every run must pass `legacy.py` validation; the runner does not interpret benchmark rows or establish measurement validity.

## Matched TAA mode (`-MatchedTaa`)

Opt-in. Without the switch the runner behaves exactly as above: same default order, same `run.json` schema, no `s` arm, no shader staging. With the switch, every launch stages the TAA sibling profile and a reticle shader set, so all arms render the same lens path; only the shader set differs:

```powershell
pwsh -File tools/renderer_research/timing/run_r5.ps1 `
  -Game E:/Gry/disposable-game -Exe E:/builds/r/xrEngine.exe `
  -Revision <40-hex> -Output E:/results/r5-taa-01 -MatchedTaa
```

Before any launch, the runner derives `profile-taa.ltx` in the fresh output by changing only the single `r_aa_mode st_opt_dlss` line of `profile-before.ltx` to `r_aa_mode st_opt_taa` (Latin-1 byte-preserving, exactly one such line required), archives the three original game `3dss_reticle.{vs,gs,ps}` shaders from `gamedata/shaders/r3/` to `output/stock/`, and generates the precision overlay via `../frozen/lens_precision.py` to `output/precise/`. The dry run prints the TAA profile hash and the per-arm shader set (`stock` or `precise`) and writes nothing.

The default order becomes `0s 0a 0r 1s 1a 1b 1r 2r 2b 2a 2s 3b 3s 3r 3a 4r 4a 4s 4b 5a 5r 5b 5s`; arms `a`/`b`/`r` stage the `precise` overlay while arm `s` stages the original `stock` shader. Pass `-Order` for an arbitrary subset for smoke (for example `-Order @('0s','0a')`); an `s` id without `-MatchedTaa` is rejected. Each launch still holds one T3 lock per process: inside the lease it stages the executable, the TAA profile, and the selected shader set, verifies all hashes before and after the run, and restores the original game executable, user profile, and all three shaders immediately in the per-launch `finally`. `run.json` keeps the identical schema except `profile_sha256` is the staged TAA profile and a `shaders` object (`vs`/`gs`/`ps` hashes of the actually selected files) is appended; `content_sha256` is always the base original game content before and after. Do not run anything else against the install concurrently; concurrent staging from a second process is not supported.

### Extra workload and diagnostics

Add `-Movement -MatchedTaa` to run [the three-segment script](R5_MOTION.md).
Use a fresh output directory and pass `--matched-taa --segment off`,
`--matched-taa --segment zoom` or `--matched-taa --segment walk` to
r5_pairs.py. The replay file must be absent in the install. Each launch
creates its own copy and removes it on exit. The runner archives both
CSVs. A change to the checked-in replay requires pinning the matching
source revision before analyzing an older series.

For a separate diagnostic launch use `-Order 0r -DebugLayer` or
`-Order 0a,0r -SampleMemory`. Memory sampling uses per-process Windows
GPU performance counters, which update asynchronously. Treat the largest
sample as a lower bound. Keep these runs outside the timing series.
The yard runner also accepts `-SampleMemory` with `-Order '0a,0r'`.
Its order argument is a comma-delimited string. The gameplay runner
takes a PowerShell string array. Inspect R5INFO for debug messages.

## Stationary engine timeline

Use a build containing 784422bf8 or later for this diagnostic. The
pinned 35ce756b9 timing binary predates the markers. In PowerShell 7
run the following with the same arguments as the matched TAA series,
a new output directory and a matching diagnostic revision.

```powershell
& ./run_r5.ps1 -Game $game -Exe $diagnostic -Revision $revision -Output $output -MatchedTaa -Timeline -Order 0a,0r -Execute
foreach ($id in '0a','0r') {
    $dir = Join-Path $output $id
    $run = Get-Content "$dir/run.json" -Raw | ConvertFrom-Json
    python -B ./engine_timeline.py "$dir/game.log" "$dir/$($run.csv)"
    if ($LASTEXITCODE) { throw "Timeline failed for $id" }
}
```

The runner sets both `-r4_stationary` and `-r5_timeline` and rejects
movement mode. Never include these launches in the clean paired series.
The validator requires a single alignment marker, 256 ordered complete
rows at the selected engine frames and positive clock frequencies.
Check startup, renderer, TAA and shutdown markers and input hashes
separately. A missing block, disjoint interval or unresolved query is
a failed observation. Preserve the log and retry in a fresh directory.
See [engine timeline interpretation](../../../docs/renderer/phases/PHASE_5.md#engine-timelines)
for the CPU and GPU boundaries. Authored by GPT-6.3 Astra (Codex).
