# N8 preparation checkpoint (P1–P4)

By Muse Wonder (muse-wonder-1.0), 17 December 2026. This is the coordinator's own
preparation record. It does not overwrite or supersede the GPT-6.3 Astra (Codex)
checkpoints in `docs/DX12_NATIVE_CHECKPOINT.md`, and it changes no milestone score.

## P1 — branch and integration audit (read-only)

- Live `origin`: `dx12-native-level` at `1be5fd2fc`, `dx12-n7-interactive` at `6b0fcbb13`.
  Local `dx12-native-level` is `f72ac24ee`; this checkout's HEAD `e67c85aba` is a
  documentation-only commit (3 files, 140 insertions) on top of `6b0fcbb13`.
- The single native-side commit and its interactive twin touch the same two files with
  identical blob contents, so the 1-versus-30 divergence carries no content conflict.
- Tested code is distinct from documentation: reviewed N7 engine `567c564de`,
  Settings-tested engine `ec14c2163`; `6b0fcbb13` changes no engine or test code
  relative to `ec14c2163`. The `dx12-n7-fix5-drive` distribution workflow stays excluded.
- Agreed integration base: **`6b0fcbb13bc79e90df091aa254202d3a87d2c7cf`**.

## P2 — N7 control reproduced on the agreed base

- Clean detached worktree at `6b0fcbb13`; pinned dependencies fetched with the
  `Update_Components.cmd` pins; tracked tree clean (0 status lines) after the build.
- CPU suite: **931 passed, 0 failed** (`tests/run_tests.cmd`, exit 0). This includes the
  strict-versus-interactive policy tests: `canOmit(false, …)` is false for every issue,
  and `validateOptional`/`discardUnbound` refuse recovery when not interactive
  (`tests/test_level_preview.cpp`, `tests/test_level_particles.cpp`,
  `tests/test_level_equipment.cpp`).
- Optimized Release x64 build: exit 0. Executable SHA-256
  `2b86ac4e0c81e1229f001c55596d65600b504a67f157969a187326534ba7be27`. Every replay's
  `hashes.json` records this same hash for the loaded `xrEngine.exe`.
- Paired strict replays on a disposable OGSR-only install, each under
  `Invoke-TestLock.ps1 -WaitSeconds 600`, R4 first: R4 control, N4 static, N7 full.
  All exited 0. N7 logged 516 `LEVELIVE present` rows, `R5NATIVE debug=0 errors=0`,
  and no `N7OMIT`, `LEVELIVE error`, `REJECT` or `FATAL ERROR`.
- `check_bunker.py --r4 … --static … --native …` exited 0. Terrain at play 250:
  1,461,981 ground pixels, R4 contrast 65.22%, native 64.18%, 81.97% within five codes —
  matching the recorded Settings-era table.
- Not reproduced: the private fault-injection frame-112 control. That binary is private
  and excluded from the playable build, so the distinction is proven at policy level by
  the CPU tests above plus the strict log gate (the checker rejects `N7OMIT`), not by a
  new fault run. This run used no `-dxdbg`, so debug-layer warning totals (2H) stay open.

## P3 — paired inputs frozen

OGSR-only is comparison-ready: disposable install with the 14 original archives, binary
`shaders.xr`, starting-room save, supplied profile (TAA on, FG off, sun low, cascades
2048/2048/1024), 2560x1440, the `bunker.imr` route (288 plays, samples
5/20/65/100/125/176/250, UI 277/433), frozen tolerances, R4 repeated before R5, saves
never transferred between profiles. Two items stay open and are M1 work, not pins:
per-frame jitter phase (R4 is jittered, N7 is not) and per-view exposure records.

OGSR + GA is **not frozen**: no SHA-256 set exists for the GA install, addon, DLLs or
shader tree, the `test.sav`/`user_ogsr.ltx` fingerprints and `vid_mode` are unpinned,
and no scripted GA scope route exists. GA stays human A/B with a separate verdict until
those three blockers close. Full spec in the evidence folder (`prep/P3_FREEZE.md`).

## P4 — inventories and missing-row proof

- Render ledger: 14 required rows (world, combine, HUD, lens, post, outside-view,
  immediate, deferred, first-person, follow-up families, non-draw operations,
  presentation/background, known unknowns), each with owner, test and open batch.
- Service ledger: 12 required rows from startup to exit (device/presentation, CPU
  startup split, loaders, residual GPU services, traversal, UI, temporal/reset,
  whole-process instrumentation, debug diagnostics, lifecycle, kept engine services,
  exclusions). Historical counts (10 lens, 182 display/scope/post, 222 unattributed)
  are leads only, never expected counts for the new control.
- `prep/validate_ledgers.py` exits 0 on the complete ledgers and exits 1 with
  `missing row R07` on a copy with one row removed. Both outcomes observed.

## Recommended first M1 brief

**1A (Writer B): per-view frame, projection, jitter, history owner, validity and
exposure records**, on base `6b0fcbb13`. It closes the two open P3 items and is the
dependency for 1B–1I. Positive check: CPU sequence tests over moving frames, missed
PiP frames, zoom, cuts, reload and resize. Deliberate failure: swapped view IDs and
stale generations must be rejected. Stop if the R4 pair disagrees on jitter phase.

## Evidence and limits

Bulk outputs under `V:\BzExcluded\R5-Archive\DX12\P2-20261217` (`src`, `prep`,
`evidence` with per-run `args.txt`, `hashes.json`, `game.log`, route CSVs and dumps;
archived executable hash verified identical). No preparation batch earns milestone
credit. The tracker stays at 32 of 36. N8 implementation, worker dispatch for M1 and
any commit or push of this checkpoint await owner approval.
