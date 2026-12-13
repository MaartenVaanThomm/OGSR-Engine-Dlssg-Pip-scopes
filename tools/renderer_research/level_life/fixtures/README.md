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

## Placement: repo fixtures vs. the disposable install

These files are **not** loaded from the repo at runtime. The game runs out
of a disposable install (a `GA/` tree marked `.r4-disposable`, outside this
repo) whose user data root `_appdata_` holds:

- `_appdata_/immersion_replay/` — the engine resolves the CLI switch
  `-immersion_replay immersion_replay\<name>.imr` relative to `_appdata_`,
  and the `cfg_load n5-load2` / `immersion_replay immersion_replay\n5-cycle2.imr`
  lines inside the scripts resolve there too. To reproduce a run, the
  coordinator's private runner copies the needed fixtures from this folder
  into `_appdata_/immersion_replay/` before launch (and removes them during
  cleanup); install copies never fail-overwrite existing files.
- `_appdata_/logs/xray*.log` — fresh per-launch game logs; the log fed to
  `Invoke-WindowProbe.ps1` and later to `level_life.py` comes from here.
- `_appdata_/user_ogsr.ltx`, savegames, `vis_prefetch.ltx` — private runner
  territory; hashed and restored by the lease holder, never touched here.

The repo copies are the durable source of truth; the install copies are
disposable. The helper itself writes nothing except its fresh `-Output`
JSON and never installs fixtures.

## Repro outline (coordinator lease)

One lease per launch: the private runner acquires the outer T3 test lock,
verifies no renderer/capture processes are running, hashes the install,
installs fixtures and the build under test, launches xrEngine
`-PassThru` with e.g.

```text
-nodlssg -r5_native -immersion_replay immersion_replay\n5-window.imr -start server(test/single/alife/load) client(localhost)
```

then, while the lease and lock are still held, runs the helper against the
live process and its fresh log:

```powershell
pwsh -NoProfile -File tools/renderer_research/level_life/fixtures/Invoke-WindowProbe.ps1 `
    -GameProcessId <pid> `
    -Log <install>/_appdata_/logs/<fresh xray*.log> `
    -Output <archive>/window.json `
    -TimeoutSeconds 90
```

and afterwards waits for exit, restores the install, releases the lock and
cleans up. The resulting log is validated offline, e.g.:

```powershell
py -3 -B tools/renderer_research/level_life/level_life.py --log <run log> --cycles 1 --resizes 1280x720,2560x1440   # n5-window.imr / n5-longwindow.imr
py -3 -B tools/renderer_research/level_life/level_life.py --log <run log> --cycles 3                                 # n5-cycle1..3 chain
```

For debug-layer builds (`-dxdbg`), launch `n5-longwindow.imr` instead of
`n5-window.imr`: its 8000/4000/8000 ms waits keep the `minimize` →
`before_restore` interval wide enough for the probe even when resizes run
much slower under the debug layer.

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
