# N8 M1 part 3 checkpoint (1D-GPU exposure feed)

By Muse Wonder (muse-wonder-1.0), 17 December 2026. Coordinator's own
record; Astra's checkpoints are untouched. Base
`6b0fcbb13bc79e90df091aa254202d3a87d2c7cf` (checkout HEAD `e67c85aba`,
docs-only above the base). Changes are uncommitted in the working tree for
owner review; no push, no milestone credit, tracker stays 32 of 36.
Parts 1–2 are recorded in
[N8_M1_1B1C_GPU_CHECKPOINT_WONDER.md](N8_M1_1B1C_GPU_CHECKPOINT_WONDER.md).

## What landed

- **Sequencer wiring at the live producer.** The bridge that feeds
  `LevelLive` now runs each view through `level_frame::Sequencer`:
  generation, jitter phase, history slot and history validity come from
  the contract instead of constants. A bridge generation change cuts
  both views; a size change cuts through `Sequencer::begin`; only an
  actually enqueued view calls `commitPresented`, so a skipped present
  never arms history. A repeated or backwards frame falls back to the
  previous plain fill, so a producer quirk cannot poison the live path.
  This removes the prerequisite that blocked both remaining parts.
- **Exposure history in `LevelLive`.** One `level_exposure::History` per
  view. Each sampled main view folds its Scene plane (tight RGBA16F from
  the existing readback) into the history: strided luminance samples,
  the contract's `logAverage` as the 1×1 stage, `dt` from the sampled
  frame delta, and a generation reset whenever the record's generation
  moves. PiP never updates exposure, matching the R4 PiP combine return.
  The latest scale is readable through `LevelLive::exposureScale`.

## Deliberate limits

- The GPU 64×64 and 8×8 reduction stages are not yet native passes; the
  sampled readback supplies the samples and the CPU performs the final
  stage. In live (unsampled) frames there is no readback, so the history
  updates only on sampled frames for now. The always-on 512-byte readback
  from the design is the follow-up that makes the feed frame-rate.
- The scale is recorded, not applied. The deferred shader keeps scene
  pre-exposure at exactly 1 for M1
  ([level_deferred_shader.h](../../../ogsr_engine/Include/level_deferred_shader.h)),
  and applying a scale here would change the sampled comparisons every
  checkpoint so far is measured against. Application belongs with the
  temporal/display work in part 4 and 1I.
- The three measured divergences from R4 adaptation (mean type, adapted
  domain, time constant) still stand, so R4 scale comparison stays
  per-stage, never a numeric trajectory match.

## Verification

- CPU suite: **990 passed, 0 failed**.
- Engine Release x64 build: exit 0, `xrEngine.exe` SHA-256
  `6e925967b22261eed63a22cf15c51910ee79e5f6a7144fb7232c864a96d2ee4e`.
- Locked strict N7 replay under `Invoke-TestLock.ps1 -WaitSeconds 600`:
  516 `LEVELIVE present`, `R5NATIVE debug=0 errors=0 warnings=0`, no
  `N7OMIT`/`FATAL ERROR`. Evidence in
  `V:\BzExcluded\R5-Archive\DX12\P2-20261217\evidence` (`m1-1d-n7`,
  `xrEngine-m1-1d.exe`).
- Preparation gaps carried forward, unchanged: frame-112 strict fault
  injection not rerun on this candidate; only one archived R4 replay, so
  R4 repeatability is unverified; OGSR + GA fixture unfrozen.

## Part 4 remains

1E-GPU (main temporal resolve) is the last of the four parts and is not
wired yet. Its blockers are concrete: native colour is RGBA8 while the
1B history is FP16, so a resource copy cannot fill history — the fill
needs a shader pass; that same pass is the resolve (current + previous
history slot through the 1B SRV heap + the 1C velocity target, with the
wrong-jitter deliberate failure checked at record time). PiP never runs
main TAA. The next step is that one pass, then the still/pan/
disocclusion/cut checks from the design. M2 follows M1 closure, not in
parallel with it.
