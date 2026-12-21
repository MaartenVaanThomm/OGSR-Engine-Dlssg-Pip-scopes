# N8 M1 parts 1–2 GPU checkpoint (1B history, 1C velocity increment)

By Muse Wonder (muse-wonder-1.0), 17 December 2026. Coordinator's own
record; Astra's checkpoints are untouched. Base
`6b0fcbb13bc79e90df091aa254202d3a87d2c7cf` (checkout HEAD `e67c85aba`,
docs-only above the base). Changes are uncommitted in the working tree for
owner review; no push, no milestone credit, tracker stays 32 of 36.

Worker sources, all from the owner's approved pool: Grok 4.7 designed the
1B history allocation (read-only); OpenRouter
`nvidia/nemotron-3-ultra-550b-a55b:free`, explicitly named and never the
free router, designed 1C velocity and left its design at
`N8_M1_1C_VELOCITY_DESIGN.md` in the
repo root; Muse Spark 1.3 designed 1D/1E. On owner instruction the Muse
worker was allowed to finish that design, and Muse is now removed from
the approved pool in project memory — harder work goes to OpenCode-Go or
Qwen provider models instead. The parallel answer for the owner: parts
1–3 parallelized cleanly as worker designs, part 4 could not, because it
consumes parts 1 and 2 and all three share
[r5_native_live.h](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_live.h).

## Part 1 — 1B-GPU history allocation (done, gated)

- `HistoryTarget[2 views][3 slots]` lives on `LevelLive` beside the frame
  ring, not inside `Slot::Target`: the history slot is `frame % 3`
  ([level_frame.h:109](../../../ogsr_engine/Include/level_frame.h:109)) while
  the ring slot is `(serial - 1) % 3`, and scene-target resets must not
  destroy history. Format is FP16, matching R4 `rt_Generic_0_prev`.
- Own RTV heap (6) and shader-visible SRV heap (6), descriptor index from
  the new `level_targets::historyDescriptorIndex`, locked by the CPU test
  `LevelTargets.HistoryDescriptorIndexLayout`. The scene RTV heap keeps
  its four descriptors in this part (later expanded by part 2 for
  velocity, below).
- `ensureHistory` rebinds a view only on size or generation change and
  refuses while any of that view's slots is in flight; `record()` retires
  completed slots first; the device waits on the busy fence before record
  (`pendingHistoryBusyFence`, mirroring `NativeFrames::begin`) and stamps
  the write with the signalled fence immediately after `Signal`
  (`publishHistory`), so a commit failure cannot leave a GPU-referenced
  slot looking free. Only the current write slot is cleared, with a
  per-view poison colour (main red, PiP green); `contentsValid` stays
  false until a real consumer writes history. Release happens only in
  idle `drain`/`reset`.
- Root-cause fix found by the first replay: the live bridge that actually
  feeds `LevelLive` never filled `frameRecord` — the 1A fill feeds the
  sampled draw path — so the first gated replay crashed with an
  invalid-parameter present. The record is now filled at the live
  producer in
  [level_live_bridge.h](../../../ogsr_engine/Layers/xrRenderPC_R4/level_live_bridge.h),
  mirroring the 1A fill; generation stays 1 until the Sequencer is wired
  there, and size changes still invalidate. Sequencer wiring at that
  producer remains an open prerequisite for parts 3–4.

## Part 2 — 1C-GPU velocity (first increment, gated)

- Per-target velocity texture (`R16G16_FLOAT`, R4's `rt_Velocity`
  format), created with the scene target, RTV in the scene heap, which
  grew from 4 to 6 descriptors (three per target: id, colour, velocity).
  Zero-cleared each frame on the main view in both the deferred and
  non-deferred paths. PiP velocity stays explicitly unbound, matching R4
  (`r4_rendertarget_phase_scene.cpp:38-44`): allocated, never bound,
  never cleared.
- The live bridge now produces `view.motion`: each view's previous
  view-projection is the last one that same view presented, and
  `hasPrevious` is false on a view's first frame, so velocity starts as
  the contract's zero-motion path rather than a guess. The views never
  share a previous matrix.
- Verified against the design's main blocker: forward constants are 44
  words with a 60-word ceiling
  ([r5_native_forward.h:69](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_forward.h:69)),
  so a 16-word previous view-projection fits exactly at 60. The deferred
  and forward shader writers that consume the target are **not** in this
  increment: deferred rigid/skin/surface shaders need a previous-clip
  interpolant plus a previous view-projection in their per-draw
  constants, and the forward pixel shader needs the same through its
  root constants. Vegetation has no previous-frame data in the portable
  contracts at all, so foliage/meadow velocity stays a follow-up, as the
  1C design records.

## Parts 3–4 — designs verified, GPU passes not yet wired

- 1D-GPU (exposure): the design splits R4's chain at the 8×8 stage —
  GPU stages replicate R4 arithmetically, the CPU does the header's
  geometric 1×1 through `level_exposure::History`, consumed at the next
  present so no new stall is added. Three measured divergences from R4
  (mean type, adapted domain, time constant) mean "compare consecutive
  scales with R4" cannot pass numerically as written; the comparison has
  to be per-stage. That decision, the always-on 512-byte readback, and
  the Sequencer prerequisite above are the blockers.
- 1E-GPU (temporal resolve): the first consumer of parts 1–2. It still
  needs a history fill (the native colour is RGBA8, history is FP16, so
  a plain resource copy cannot fill it — a shader copy or resolve pass
  is required), the previous-slot read through the 1B SRV heap, and the
  wrong-jitter deliberate failure at record time. PiP never runs main
  TAA. No scaffolding was added for either part: dead state that no GPU
  pass exercises would read as wiring it is not.

## Verification

- CPU suite: **990 passed, 0 failed** (989 previous plus the new
  descriptor-layout test).
- Engine Release x64 build after part 2: exit 0, `xrEngine.exe` SHA-256
  `938dd3070a17a93c023382456107c59890989f72e02e15743cc0122f21820826`
  (part 1 build: `bf36ee106ec17df04660564ea64fcc15f916c93249cea95ea0e869a7c0f346c9`).
- Locked strict N7 replay for both parts under
  `Invoke-TestLock.ps1 -WaitSeconds 600`: 516 `LEVELIVE present`,
  `R5NATIVE debug=0 errors=0 warnings=0`, no `N7OMIT`/`FATAL ERROR`.
  Evidence in `V:\BzExcluded\R5-Archive\DX12\P2-20261217\evidence`
  (`m1-1b-n7`, `m1-1c-n7`, `xrEngine-m1-1b.exe`, `xrEngine-m1-1c.exe`),
  with the pre-change control binary rerun to prove the part-1 crash was
  the new code, not the environment.
- Preparation gaps carried forward, unchanged: frame-112 strict fault
  injection not rerun on this candidate; only one archived R4 replay, so
  R4 repeatability is unverified; OGSR + GA fixture unfrozen.

## Next

Parts 3 and 4, in that order, once the per-stage exposure comparison is
accepted: Sequencer wiring at the live producer first, then the GPU
reduction and readback, then the temporal resolve as the first history
consumer. M2 follows M1 closure, not in parallel with it.
