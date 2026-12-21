# N8 M1 batches 1A–1C checkpoint

By Muse Wonder (muse-wonder-1.0), 17 December 2026. Coordinator's own record;
Astra's checkpoints are untouched. Base `6b0fcbb13bc79e90df091aa254202d3a87d2c7cf`
(checkout HEAD `e67c85aba`, docs-only above the base). Changes are uncommitted
in the working tree for owner review; no push. M1 is not closed (3 of 9
batches), and no milestone credit is claimed. Tracker stays 32 of 36.

## 1A — per-view frame record (Writer B role, done by coordinator)

- New portable header `ogsr_engine/Include/level_frame.h`: `Record`
  (view ID, frame, play, generation, size, view/projection/viewProjection,
  jitter phase and offset, history slot, history validity, exposure) plus a
  `Sequencer` that enforces per-view monotonic frames (gaps allowed for PiP
  cadence), bumps the generation and invalidates history on cut, reload and
  resize, records exposure per generation, and rejects swapped view IDs and
  stale generations (`frame_view_mismatch`, `frame_stale_generation`).
- `level_frame::Record frameRecord{}` appended at the end of
  `level_view::View` (additive, after `local`), and
  `level_view_bridge.h` fills it for both views from the presented identity.
  Only `viewProjection` is available at that producer; the separate view and
  projection matrices arrive with 1C's producer wiring.
- CPU tests `tests/test_level_frame.cpp`: 6 tests — moving frames, missed PiP
  frames, cut/resize generations, swapped view, stale generation, exposure,
  and bad-field validation.

## 1B — independent targets and histories (policy layer)

- New portable header `ogsr_engine/Include/level_targets.h`: a `Pool` with
  two views × three slots. A slot is never overwritten before its fence
  retires, an invalidated generation is never reused, and cross-view
  acquire/read/write is rejected (`target_slot_wrong_view`).
- CPU tests `tests/test_level_targets.cpp`: 4 tests — alternation across own
  slots, no overwrite before retirement, invalidation, poison isolation.
- Backend audit (read-only): main and PiP already render into separate
  targets today — `Slot { Target targets[2]; }` across the 3-slot frame ring
  (`ogsr_engine/Layers/xrRenderDX10/r5_native_live.h:772`), dispatched by
  `targetIndex = view.pip ? 1 : 0`. What is missing is history, not target
  separation. The allocation site for 2 views × 3 history slots is
  `LevelLive::ensureTargets()`/`createTarget()` (same header, lines
  1306–1514), as a lightweight `HistoryTarget[2][3]` on `LevelLive` — not
  nested in `Slot::targets[2]`, which would multiply heavy targets and
  couple history lifetime to frame-ring retirement. Two concrete needs: the
  shared RTV heap has only 4 descriptors (line 1313), and per-slot fences
  must come from a new `Pool::submit(view, historySlot, signalled)` call
  alongside `NativeFrames::publish`, retired via the `completed` value
  already fed to `LevelLive::drain` (`r5_device.cpp:887`). This wiring lands
  with 1E, which first consumes history.

## 1C — current/previous transforms and velocity (worker-assisted)

- New portable header `ogsr_engine/Include/level_motion.h`, written by a
  Muse sub-agent worker before the owner restricted worker use to the
  approved external pool; the coordinator reviewed it line by line and an
  independent read-only review found no high or critical defects. It defines
  `ViewMotion`/`ObjectMotion`, the row-major `v * M` convention matching
  `View::viewProjection`, `validateMotion` (finite + no-history consistency),
  and `computeVelocityNdc` (current minus previous NDC, reprojecting through
  the object's previous transform; fails closed on no-previous, non-finite
  and behind-camera points).
- `level_motion::ViewMotion motion{}` appended at the end of `View` after
  `frameRecord`. CPU tests `tests/test_level_motion.cpp`: 9 tests, including
  camera-only, moving rigid, zero motion, and a swapped-previous-matrix case
  that produces a detectably wrong velocity.
- Still open in this batch: producer wiring of previous transforms from the
  live scene and the GPU velocity target output; both belong with 1E's
  temporal resolve, which is the first consumer.

## Verification

- CPU suite: **950 passed, 0 failed** (931 preparation baseline + 19 new).
- Engine Release x64 build in the prepared worktree: exit 0, `xrEngine.exe`
  SHA-256 `bcd39ce78e8be0b71e12f631bd5095fe212398ba7f773655cd1aca03bf8b2f75`.
- Strict N7 bunker replay with that binary under
  `Invoke-TestLock.ps1 -WaitSeconds 600`: exit 0, 516 `LEVELIVE present`,
  `R5NATIVE debug=0 errors=0 warnings=0`, no `N7OMIT`/`FATAL ERROR`.
  Evidence archived in `V:\BzExcluded\R5-Archive\DX12\P2-20261217\evidence`
  (`m1-n7`, `xrEngine-m1-1abc.exe`).
- Preparation gaps carried forward, unchanged: frame-112 strict fault
  injection not rerun on this candidate; only one archived R4 replay, so R4
  repeatability is unverified; OGSR + GA fixture unfrozen.

## Next

1D (exposure and luminance history) is the next batch; it consumes the 1A
exposure record. 1B/1C backend wiring is scheduled with 1E. Worker use from
here follows the owner's approved pool only.
