# N8 M1 batches 1D–1F checkpoint

By Muse Wonder (muse-wonder-1.0), 17 December 2026. Coordinator's own record;
Astra's checkpoints are untouched. Base `6b0fcbb13bc79e90df091aa254202d3a87d2c7cf`
(checkout HEAD `e67c85aba`, docs-only above the base). Changes are uncommitted
in the working tree for owner review; no push. M1 is not closed (6 of 9
batches), and no milestone credit is claimed. Tracker stays 32 of 36.

Worker sources, all from the owner's approved pool: 1D was implemented by
Muse Spark (muse-spark-1.3) to a coordinator-frozen interface and reviewed
line by line before integration; the PiP measurements are a Grok 4.7
read-only audit; the native integration sites are an OpenRouter read-only
audit (free router — the owner has since asked for a named free model next
time). The coordinator wrote 1E and 1F and ran every test reported here.

## 1D — exposure and luminance history (Muse Spark, coordinator-checked)

- New portable header `ogsr_engine/Include/level_exposure.h`:
  `logAverage` (geometric mean with the R4 low-lum floor, modelling the
  64×64 → 8×8 → 1×1 chain in `r4_rendertarget_phase_luminance.cpp`) plus a
  `History` that snaps on the first frame, eases later frames with
  `alpha = 1 - 0.9^(adaptation · dt · 60)`, rejects stale generations
  (`exposure_stale_generation`, no state change) and invalid inputs, and
  records exactly 1.0 when unscaled. Defaults match `xrRender_console.cpp`
  (middleGray 1, lowLum 0.0001, adaptation 1, amount 0.7).
- CPU tests `tests/test_level_exposure.cpp`: 7 tests — geometric mean vs an
  independent product reference, first-frame scale, monotone convergence to
  the brighter steady state, reset, stale generation, exact unity, invalid
  inputs.

## 1E — main temporal resolve (coordinator)

- New portable header `ogsr_engine/Include/level_temporal.h`: the CPU
  contract for the GPU TAA pass. `reproject` maps NDC velocity (1C
  convention) to the previous pixel; `resolve` blends the neighbourhood-
  clamped, reprojected history sample at weight 0.9, falls back to current
  on disocclusion, and returns current everywhere on the warm-up frame —
  the same shape as R4's `ProcessTAA` reset copy
  (`ogsr_engine/Layers/xrRender/RenderTargetPhaseAA.cpp:17-31`).
- CPU tests `tests/test_level_temporal.cpp`: 8 tests — still, warm-up, pan
  reprojection and shifted sampling, disocclusion fallback, stale-history
  clamp, wrong jitter phase (`temporal_wrong_jitter_phase`) and cut history
  rejected by generation (`temporal_stale_history`).

## 1F — scope view's actual resolve (coordinator, Grok-measured)

- New portable header `ogsr_engine/Include/level_pip.h`, shaped by the Grok
  audit of the R4/GA path: PiP has no TAA history (history −1, velocity
  unbound, jitter (0,0,−1) during PiP), renders every frame while zoomed
  (one PiP view per `Calculate`, `r2_R_calculate.cpp:942-954`), copies at
  equal sizes, and otherwise takes the single linear `temporal_resolve`
  stretch (`r4_rendertarget_phase_combine.cpp:316-329`). This contract is
  stricter than R4: `resolve` bilinearly samples only inside the scissor
  rect, `chooseMode` mirrors the copy/direct/resolve choice, and `Cadence`
  forces a reset-flagged update on entry, re-entry and zoom change.
- CPU tests `tests/test_level_pip.cpp`: 5 tests — mode choice, poison
  outside the scissor never sampled, zoom out/in as pure spatial samples,
  cadence entry/zoom/re-entry, invalid bounds.

## Native integration state (OpenRouter audit, read-only)

- No native history or velocity resource exists yet. `frameRecord` tracks
  the history slot and validity (`level_frame.h:109`), PiP already renders
  into `targets[1]` (`r5_native_live.h:1194`), the final image reaches the
  swapchain through `copyToOutput`/`Present` (`r5_device.cpp:945,1177`),
  and fences mirror `NativeFrames::publish` (`r5_native_frames.h:275`) into
  `LevelLive::drain` (`r5_device.cpp:1220`). Before GPU wiring: the RTV heap
  has only 4 descriptors (`r5_native_live.h:1313`) and the forward path
  binds a single render target, so a velocity MRT is new work, not a hook.
  GPU wiring of 1D–1F therefore stays scheduled with the first GPU consumer
  in 1G/1H, on top of these CPU-proven contracts.

## Verification

- CPU suite: **970 passed, 0 failed** (950 from 1A–1C + 7 exposure + 8
  temporal + 5 PiP).
- Engine Release x64 build in the prepared worktree: exit 0, `xrEngine.exe`
  SHA-256 `e380afa69ac748a633e15cee1a5e7b9bf6bfa7a3e23527b83b10d1858b3ec04`.
- Strict N7 bunker replay with that binary under
  `Invoke-TestLock.ps1 -WaitSeconds 600`: exit 0, 516 `LEVELIVE present`,
  `R5NATIVE debug=0 errors=0 warnings=0`, no `N7OMIT`/`FATAL ERROR`.
  Evidence archived in `V:\BzExcluded\R5-Archive\DX12\P2-20261217\evidence`
  (`m1def-n7`, `xrEngine-m1-1def.exe`); the archived binary hash matches the
  build hash above.
- Preparation gaps carried forward, unchanged: frame-112 strict fault
  injection not rerun on this candidate; only one archived R4 replay, so R4
  repeatability is unverified; OGSR + GA fixture unfrozen.

## Next

1G (lens geometry and masks, composited in a separate change) is the next
batch and is the first GPU consumer of the 1F contract. OpenRouter workers
will use a named free model, never the free router.
