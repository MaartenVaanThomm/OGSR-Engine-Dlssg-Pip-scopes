# Level-life fixtures and window probe helper (N5)

Action scripts and original window probe: GPT-6.3 Astra (Codex).
`Invoke-WindowProbe.ps1` helper and this README: Qwen3.8-Max.

Small ASCII fixtures plus one reusable PowerShell 7 helper used to drive and
observe the live-game runs whose logs the sibling
[`level_life.py`](../README.md) validator judges. Everything here is a
reference copy: no captures, run logs, machine paths or private runner
wrappers are included, and nothing in this folder is executable by CI.

## Contents

| File | Role |
|---|---|
| `n5-free.imr` | Single-load free-roam run: reverse/forward/strafe segments plus a smooth mouse turn, then `quit`. Produces the `main` LEVELIVE views a cycle needs. |
| `n5-window.imr` | Single-load window-probe run: emits `marker minimize` (the trigger for `Invoke-WindowProbe.ps1`), performs an in-level resize pair `vid_mode 1280x720` → `vid_mode 2560x1440` (each with `vid_restart`), emits `marker before_restore` / `marker restored`, walks forward, then `quit`. |
| `n5-longwindow.imr` | Same window-probe run with the waits around the probe extended to 8000/4000/8000 ms (instead of 1500/2000/1400 ms), so slow debug-layer resizes cannot consume the minimization/restore interval the helper needs. Use this variant for `-dxdbg` / debug-layer runs. |
| `n5-cycle1.imr` | Cycle 1 of 3 of the same-process level-life chain: walk, then `cfg_load n5-load2`. |
| `n5-load2.ltx` | Loads cycle 2: stop replay, `disconnect`, re-`start server(test/single/alife/load) client(localhost)`, run `immersion_replay\n5-cycle2.imr`. |
| `n5-cycle2.imr` | Cycle 2 of 3: walk, then `cfg_load n5-load3`. |
| `n5-load3.ltx` | Loads cycle 3 the same way, running `immersion_replay\n5-cycle3.imr`. |
| `n5-cycle3.imr` | Cycle 3 of 3: walk, then `quit` (single shutdown). |
| `Invoke-WindowProbe.ps1` | Reusable minimize/restore window probe; runs against an already-launched game **inside the coordinator's lease** (see Safety). |

The `.imr` / `.ltx` files are byte-exact copies of the coordinator-authored
scripts used for the recorded N5 evidence (SHA-256 at copy time; git may
normalise line endings per repo policy — `.ltx` is `text=crlf` in
`.gitattributes`, the engine parser accepts either ending):

```text
716897995ABCFC3CA03A81FEE502BD4E091AF87FC255E282857C6BD0E6537EFC  n5-free.imr
0D0E548018C9EC8E1AE91BC34D0FECF3BA7AAC06E00D766E385B1E11E4F88DD3  n5-window.imr
8E2EDC5279359186104D0211B95E52339AFE3031F28642079537597F3E7ABE4A  n5-longwindow.imr
FD102D4E230904A475EFA88EB369E472B4C3AEE3B94B56CAB56808752EEE264F  n5-cycle1.imr
231AA842C021460E2A2803B7055462CAA1F0A0BBAD3CC5AEDFA5CCE99C9426A3  n5-cycle2.imr
DEF394F16879FC3E630911C78747BA6EABED1643489944399DF4B91732CC869B  n5-cycle3.imr
E80BFE28C984980796E2F8B87F04CFA3B08BDD34DA14DCD8A8884FF32CC0E806  n5-load2.ltx
07D004C5ED70D0DDBAA8B139FE66FE92252F16BC454B8E9A95BE32F328EBC346  n5-load3.ltx
```

## Reproduce the lifecycle runs

**Integration instructions verified by GPT-6.3 Astra (Codex).** Use an isolated install with the pinned Cordon save and profile. Place scripts ending in `.imr` under `_appdata_/immersion_replay/`. Place the two `.ltx` files directly under `_appdata_/` so `cfg_load` can find them. Keep one T3 test lease through launch, child exit, cleanup and restoration. Only install fixtures at unused paths and remove only the copies you placed there.

Use this argument string from the install's `bin_x64` directory. Add `-dxdbg` for the diagnostic pass. For the three-generation run substitute `n5-cycle1.imr` and omit the window helper.

```text
-nodlssg -r5_native -level_live -level_live_no_import -r4_lens_trace -level_materials -level_surface -level_foliage -level_atmosphere -immersion_replay immersion_replay\n5-longwindow.imr -start server(test/single/alife/load) client(localhost)
```

Inside the same lease use the process returned by `Start-Process -PassThru` and the one new engine log in `_appdata_/logs/`. The helper requires a fresh output path. Allow the game to finish its script and perform cleanup even if the helper throws. Keep the probe failure as a failed test.

```powershell
& "$repo/tools/renderer_research/level_life/fixtures/Invoke-WindowProbe.ps1" -GameProcessId $game.Id -Log $freshLog -Output "$archive/window.json" -TimeoutSeconds 90
```

After cleanup validate the logs offline from the checkout. The startup resize is mandatory and separate. Each in-level restart produced two resize records. The shorter window script can lose its observation interval during a slow resize.

```powershell
py -3.11 -B tools/renderer_research/level_life/level_life.py --log $windowLog --cycles 1 --resizes "1280x720,1280x720,2560x1440,2560x1440" --output $windowReport
py -3.11 -B tools/renderer_research/level_life/level_life.py --log $reloadLog --cycles 3 --output $reloadReport
```

## Invoke-WindowProbe.ps1 contract

Parameters: `-GameProcessId <int>` (running xrEngine PID), `-Log <path>`
(fresh log file of that process, may not exist yet at call time),
`-Output <path>` (must not exist; never overwritten), `-TimeoutSeconds`
(default 90, bounds log appearance and marker wait).

The helper:

1. Verifies the PID is a running process named `xrEngine`.
2. Rejects a log created more than 2 s before the process start (stale log).
3. Tails the log incrementally (shared read, forward-only position, no full
   rereads; concurrent engine appends are expected) until a genuine
   `immersion_replay: marker minimize frame=<n>` line — the marker must sit
   at the start of the message part, i.e. at raw line start or after
   `[timestamp] [thread]` prefixes.
4. Resolves `MainWindowHandle` with bounded retry and verifies window
   ownership via `GetWindowThreadProcessId == pid`.
5. Records `initial` `IsIconic`, minimizes with `ShowWindowAsync(hwnd, 6)`,
   polls `IsIconic` (100 × 20 ms), records `observed`, holds 420 ms,
   records `held`, and **always** restores with `ShowWindowAsync(hwnd, 9)`
   in a `finally` (ownership re-verified, skipped only if the process
   died), then polls until non-iconic and records `after`.
6. Enforces the success contract `initial=false`, `minimized=true`,
   `held=true`, `after=false` and that the PID is still running, then
   writes the JSON:

```json
{
  "initial": false,
  "start": "<ISO 8601>",
  "minimized": true,
  "observed": "<ISO 8601>",
  "held": true,
  "after": false,
  "restored": "<ISO 8601>"
}
```

Any failure throws (no output file is written); the restore attempt still
runs.

## Safety

- The helper is only safe **inside** the coordinator's lease: the outer T3
  test lock must be held from before launch through process exit and
  install cleanup, one lease per launch. It performs no lock acquisition,
  no busy-process checks and no install verification itself.
- It never launches, stops, kills, restarts or sends keystrokes/input to
  any process. The only cross-process effects are two asynchronous window
  messages (minimize/restore) and `IsIconic` queries against the
  PID-verified owned xrEngine window, plus read-only log tailing.
- It overwrites nothing: `-Output` must be a fresh path, `-Log` is opened
  read-only with share modes that leave the engine's writes untouched, and
  fixture installation into `_appdata_` is exclusively the lease holder's
  job.
- CPU/user32 only: no GPU, D3D/DXGI, WARP, device or build interaction.

## Limitations

- One marker/one probe per invocation; the first genuine marker wins and
  later ones are ignored. The run must not exit before the probe finishes
  (the shipped scripts leave ≥ 2 s of margin after `marker minimize`).
- The probe needs real wall-clock time between `marker minimize` and
  `marker before_restore`. On a first debug-layer run both markers landed
  in the same frame — the slow debug resizes had consumed the 2000 ms
  interval — and the helper correctly failed closed without writing a
  result file. `n5-longwindow.imr` exists for exactly this case
  (8000/4000/8000 ms waits).
- Requires an interactive desktop session with a real top-level window;
  headless/service sessions and minimized-at-start windows fail closed.
- The log must be the append-only fresh file of this process; mid-run
  rotation or recreation is only partially handled (position reset) and a
  recreated file keeps its stale identity.
- `ShowWindowAsync` is asynchronous; state confirmation is `IsIconic`
  polling bounded at ~2 s per transition, so very slow window managers can
  fail the probe. Timestamps are local-clock ISO 8601, not aligned to the
  engine log clock.
- PID reuse is not defended beyond the process-name check; the exclusive
  lease is what makes the PID trustworthy.
- Fixture line endings may be normalised by git on checkout (`.ltx` is
  `text=crlf`); the recorded hashes are of the coordinator's originals.
