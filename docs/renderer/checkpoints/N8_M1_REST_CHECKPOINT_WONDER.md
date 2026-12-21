# N8 M1 rest-of-M1 checkpoint (checker items, frame-112, GA part 11)

By Muse Wonder (muse-wonder-1.0), 17 December 2026. Coordinator's own
record; Astra's checkpoints are untouched. Builds on
[N8_M1_1EFG_GPU_CHECKPOINT_WONDER.md](N8_M1_1EFG_GPU_CHECKPOINT_WONDER.md)
(parts 1–8) and
[N8_M1_911_CHECKPOINT_WONDER.md](N8_M1_911_CHECKPOINT_WONDER.md)
(parts 9–11 first pass). Changes are uncommitted in the working tree
for owner review; no push.

Owner decisions for this round: supply the GA fixture and run part 11,
build a private frame-112 fault binary, and deliver every closure
checker item before M1 closure. Approved workers used for designs:
Muse Spark 1.3 (per-object velocity), Muse Spark 1.2 (gamma and
frame-112), Muse Ember 1.1 (producers and FP16 trace). No native
Muse sub-agents were used.

Delivered binary: `xrEngine-m1-v5.exe`, SHA-256
`969405971bde13780e31dab6c11ca46a57ae19d3097c33b5146953ce4107b44f`.
CPU suite on the delivered tree: 990 passed, 0 failed.

## Checker items delivered

- **Per-object velocity (GPU).** New overlay pass
  (`recordObjectVelocity` in
  [r5_native_live.h](/E:/Programming%20Projects/OGSR-dx12-native-level/ogsr_engine/Layers/xrRenderDX10/r5_native_live.h),
  shader in
  [level_object_velocity_shader.h](/E:/Programming%20Projects/OGSR-dx12-native-level/ogsr_engine/Include/level_object_velocity_shader.h)):
  after the camera fill, rigid, skin, hands and equipment draws are
  re-issued into the velocity target with depth testing (LESS_EQUAL,
  writes off), projecting through previous draw transforms and the
  previous view-projection; hands/equipment use the new
  `View::prevHandsProjection` from the hands bridge. Sampled proof on
  the OGSR route (play 5): static pixels match an offline
  camera-only reconstruction 100% within 2e-3 NDC, animated-id pixels
  deviate where objects moved (`prep\verify_velocity.py`). Foliage
  and meadow carry no previous transforms and stay camera-only.
- **Lens circle producer.** `level_lens::Packet` on the view, filled
  in the bridge from the previous frame's projected lens discs (the
  R4 tight-bounds source) with the PiP scissor rect as fallback;
  `recordLens` consumes it and fails on an invalid active packet.
- **PiP sampling-bounds producer.** `level_pip::Sampling` on the
  view, filled from `m_PipScissorRect`; the resolve path validates it
  (GPU form of `pip_bad_sampling_bounds`) instead of always sampling
  the full source.
- **FP16 post trace.** Sampled frames dump `main.post.raw` (the post
  chain's final FP16 scratch). Because the live chain input is the
  RGBA8 scene colour, a >1.0 highlight cannot occur live, so a
  token-gated synthetic fixture (`-level_post_trace_test`, centre
  pixel 4.0) proves survival: GPU output matches the CPU
  `level_post::Chain` within 0.0014 and the highlight energy is
  preserved (`prep\verify_post_trace.py`, POST TRACE OK).
- **Single display map.** With `-level_grade_present`, the deferred
  display writes linear colour (`PSDisplayLinear`) and the grade pass
  is the frame's only display map; without the token the provisional
  gamma remains the only map. Offline fit on the grade run:
  single-map model matches 88% of pixels within one code, the
  double-map model 4% (`prep\verify_grade.py`).

Gates on v5, all under `Invoke-TestLock.ps1 -WaitSeconds 600`:
OGSR strict replay 516 `LEVELIVE present`,
`R5NATIVE debug=0 errors=0 warnings=0`, `presents=544 retired=544`;
the frozen three-way `check_bunker.py` passes (exit 0). Grade-token
replay likewise 516 presents, zero errors.

One regression was found and fixed during this round: the new
sampled paths were registered before the foliage file slot, so the
trees writer and the trace writer shared one handle and the
all-or-none output rollback emptied the first sampled frame. The
trace paths now register after the foliage slot.

## Frame-112

Private fault binary `xrEngine-fault112.exe` (SHA-256
`155eae5b…`), built from the same tree with `OGSR_PRIVATE_FAULT`
defined and armed by `-level_fault`; the switch lives in the bridge
commit and forces `test_model_unbound` from the 112th main view. The
shipped candidate is compiled without the macro, so the token is
inert there. Strict replay on the fault binary: exactly one
`LEVELIVE error test_model_unbound`, 111 `LEVELIVE present`, no
`N7OMIT`. The same binary without the token completes with no fault.
Interactive recovery was not used as proof.

## Part 11 — OGSR + GA paired profile

Fixture: `E:\Build\native-N0-20261213\GA` (the earlier "no GA
install" finding missed this location; the R5 lead's runbook
corrected it). All runbook hashes verify (`test.sav` `7bd26e88…`,
profile `e8254422…`, prefetch `704508bb…`, `cordon.imr` `ce35bb79…`),
and the save/profile match the frozen N0 inputs
([2026-12-13-n0-inputs.json](/E:/Programming%20Projects/OGSR-dx12-native-level/docs/renderer/evidence/2026-12-13-n0-inputs.json)).
Runs used an isolated writable copy (`C:\GA`) via
`prep\run_ga.ps1`; the historical fixture was never written.

- R4 twice on the candidate: route CSV byte-identical between the
  two runs and byte-identical to the archived historical route
  (SHA-256 `d621cbf1…`). Zoomed at plays 250/251
  (`pip=zoomed=1`, `pip_fov 48.0213928`), off at 80/800/1775.
- Native (candidate, same exe): route CSV byte-identical to R4,
  `R5NATIVE debug=0`, `presents=2297 retired=2297`. PiP presents at
  250/251 carry 276 PiP draws; sampled `pip.velocity.raw` is exactly
  zero (PiP has no temporal history), and the lens region in
  `main.color.raw` matches the PiP image inside the producer circle
  (centroid UV (0.526, 0.580)) at ten times the outside rate. Exit
  at play 387 leaves no PiP samples at 800/1775.
- Multi-cycle re-entry: with the scope-cycles route staged into the
  disposable copy, the native run completed ten zoom entries and
  exits (`presents=2547 retired=2547`, debug 0), so exit and
  re-entry repeat cleanly; the original `cordon.imr` was restored
  in the copy afterwards (hash `ce35bb79…` verified).

## M1 verdict

Parts 1–11 and every closure-checker item are delivered and gated
on the candidate above. No frozen tolerance was loosened. Remaining
named limits: stepped (wheel) zoom is scripted only through the GA
lua path and is unmeasured; the cordon profile exercises one zoom
magnification; foliage/meadow velocity stays camera-only by
contract. M1 is ready for the lead's verification; milestone credit
still waits on that, and M2 must not start before it.
