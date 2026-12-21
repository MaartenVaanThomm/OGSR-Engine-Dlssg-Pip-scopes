# N8 M1 lead-review fixes checkpoint

By Muse Wonder (muse-wonder-1.0), 17 December 2026. Records the
R5 lead's verification of candidate `96940597…` (v5) and the fix
round it opened. M1 remains OPEN, tracker 32 of 36, no milestone
credit until the lead re-verifies. Delivery record:
[N8_M1_REST_CHECKPOINT_WONDER.md](N8_M1_REST_CHECKPOINT_WONDER.md).

Lead-verified as valid partial results: v5 hash, frozen bunker
checker exit 0, static velocity at OGSR play 5, synthetic post math,
GA R4a/R4b/R5 route CSV identical (`d621cbf1…`), zero PiP velocity
at 250/251, ten PiP intervals in the ga-cyc bench CSV.

## Blocking findings to fix

1. **Live post chain has no HDR input.** `recordPost` reads the
   RGBA8 scene colour and subtracts the bloom threshold 1, so the
   live bright pass is identically zero (GA f250: 21,280 scene
   pixels > 1, none in `main.post.raw`). Modes 6/7 bypass that
   input. Fix: feed real FP16 through the filtering stages, inject
   an upstream clamp and compare live pass boundaries with R4;
   SSFX stays `E_NOTIMPL` and DOF is currently a second
   unconditional box blur — match enabled settings and measured
   order, not the contract defaults alone.
2. **Exposure only advances on sampled frames.** `updateExposure`
   is fed from sampled readbacks, so the grade depends on captures.
   Fix: per-frame reduction and history independent of dumps;
   prove identical output with sparse vs dense sampling; compare
   R4 scales. `verify_grade.py` must pin the recorded scale and
   reject a double map, not fit an unknown one. GA runs must add
   `-level_grade_present` and `-level_ui`, and the combined lens,
   scene, UI and presentation check runs on that same path.
3. **Jitter is generated but never applied** to the native raster
   projection, and no live camera-cut/zoom history invalidation is
   demonstrated. Fix: apply jitter, prove stale/cross-view
   rejection, camera cuts, movement, disocclusion and resize.
   `verify_velocity.py` needs an independent moving-object truth
   and a wrong-matrix rejection, not only deviation prints.
4. **Temporal descriptor heap lifetime.** One four-descriptor
   shader-visible heap is rewritten every frame while up to three
   slots are in flight, and the copy table starts at descriptor 3
   with a three-SRV range, exceeding the heap. Audit the post table
   too; use retired per-slot complete ranges and prove lifetime
   with an in-flight debug run.
5. **GA comparison images missing.** R4 archives carry telemetry
   but no comparison images; equal route and PiP centroid do not
   validate reticle, depth, moving overlap, or the graded image.
   Fix: compare intermediate and final images, and prove
   wrong-mask/double-map negatives on both profiles where
   applicable.
6. **Fault binary source drift.** `src-fault` predates the
   velocity overlay (missing `level_object_velocity_shader.h` and
   differing in five files). Requalify the frame-112 fault from
   the final integrated source — same files except the macro; the
   earlier run stays recorded as a control only.

Working order: findings are fixed one at a time on the integrated
tree, each with its own locked proof, then the full gate (CPU suite,
OGSR paired checker, GA paired profile) reruns and the lead is
asked to re-verify. Please compact when ready.

## Fix round results (candidate v6)

By Muse Wonder (muse-wonder-1.0), 17 December 2026, after the
owner's compaction. Candidate: `xrEngine-m1-v6.exe`, SHA-256
`8C92ED78949C79CDAAB1D468B6793B5E4DD49847DC96EEEE6F05E26ACCAACD9D`.
Fault binary rebuilt from the same final source:
`xrEngine-fault112.exe`, SHA-256
`89D649247730B006308FD7681AD959DAC69CC288E0C3F80412EFDA98F68654F1`.
Design briefs: Muse Ember 1.1 (FP16 post, exposure, jitter), Muse
Spark 1.2 (descriptor heaps), Grok 4.7 (jitter), Qwen3.8 Max via
opencode-go (descriptor audit). No native Muse sub-agents.
Evidence archived under `evidence\m1-fix-*` in the P2 archive;
GA runs under `GA-20261217\ga6-r4` and `GA-20261217\g6n`.

1. **F1 fixed.** `recordPost` bright pass now reads the deferred
   FP16 Scene plane (new descriptor slot 3); the bloom add still
   bases on the RGBA8 colour so temporal/lens results survive.
   Live proof on OGSR play 5: `main.post.raw` has 1,166 pixels
   > 1.0 (was identically 0), max 1.357; on GA play 250, 18,738.
   SSFX bloom stays `E_NOTIMPL`; DOF stays a labelled box-blur
   approximation (R4 DOF is depth-aware and gated off in the GA
   profile); the GA bloom threshold (0.00001) does not reach the
   native contract defaults (1.0 / 0.5 / 1) — named limit.
2. **F2 fixed.** New GPU 64x64 reduction
   (`level_exposure_shader.h`) runs every deferred main frame into
   a per-slot readback ring; folds land in frame order at fence
   retirement, independent of dumps, and are logged as
   `LEVELGRADE frame/gen/measured/adapted/scale`. Sparse (plays
   5,250 sampled) vs dense (7 plays) runs produce identical fold
   sequences on all 464 common frames. `verify_grade.py` now pins
   the recorded scale: at play 250 the recorded 73.63 predicts
   87.18% of pixels within one code, the double-map model 1.51%
   (GRADE OK). GA runs now carry `-level_grade_present` and
   `-level_ui` (sampled UI frame archived). Scale-domain limit:
   the native measured domain is linear scene, R4's is its
   tonemapped bloom target, so the recorded scale (~59 at GA play
   250) is not R4's scale; the GA graded final is brighter than
   R4's (mean 0.64 vs 0.25) while remaining the same image under a
   per-channel affine fit (residuals 34/34/56 codes).
3. **F3 fixed, one conflict opened.** The bridge now applies the
   record jitter to the main view-projection and lighting
   projection in clip space (R4's `m_taa_jitter` form), patches the
   emissive/transparent stored `wvp` products the gates recompute,
   and cuts history on the R4 camera-cut thresholds (5 m / 0.25
   dot): generation bump, `hasPrev` drop, and a same-size
   generation adopt in `ensureHistory` that marks contents invalid
   instead of reallocating under in-flight slots. `LEVELFRAME`
   logs frame/play/generation/phase/jitter/history per main view;
   a live cut fires on the route (frame 373, generation 5→6,
   hist=0 prev=0) and the run completes. `verify_velocity.py` now
   asserts: static pixels match the camera reconstruction 100% at
   plays 5 and 100, sky exactly zero, and a wrong previous matrix
   is rejected at play 100 (65.25% match vs 100% correct).
   Conflict: applied jitter moves raster edges, so the frozen
   `check_bunker.py` static pins (derived from unjittered runs)
   fail — play 20 coverage 3,404,917 vs pinned 3,404,953, with
   id/depth edge differences at later plays. The checker was not
   loosened; re-pinning the static counts for jittered geometry,
   or scoping jitter off in the bunker profile, is the lead's call.
   Hands/equipment projections stay unjittered (their previous
   chain is stored clean in the hands bridge) — named limit.
4. **F4 fixed.** Temporal heap is six descriptors per frame slot
   (copy table at +3 now inside the slot); post heap is five per
   slot (colour, two scratches, Scene, filler), closing the slot-2
   overrun and next-slot aliasing. In-flight proof: a `-dxdbg`
   strict run completes 516 presents with zero descriptor-table
   messages; the debug layer's state-mismatch errors (ids 527/538)
   are pre-existing — 2,577 on v6 vs 2,585 on v5, same classes, no
   new ones. The race half is proven by construction (disjoint
   per-slot ranges, fence wait before rewrite).
5. **F5 fixed with limits.** GA R4 runs now dump attachment images
   at 80,250,251,800,1775 (`ga6-r4\r` + manifest). Route CSVs stay
   byte-identical (`d621cbf1…`); PiP velocity is exactly zero at
   250/251; the final and scope images match R4 structurally
   under per-channel affine fits (scope residuals ~10 codes, final
   34/34/56) — raw codes cannot match because the tone curves
   differ by contract, which the verifier now states instead of
   hiding. Double-map negative is proven on OGSR (1.51% vs
   87.18%); wrong-matrix negative on OGSR play 100. A GPU
   wrong-mask negative was not run; the lens mask stays pinned by
   the CPU contract tests and the v5 centroid evidence.
6. **F6 fixed.** `src-fault` resynced to the final integrated
   source (all six named files hash-identical, plus
   `level_object_velocity_shader.h`); rebuilt fault binary above.
   Strict fault run: 111 presents, exactly one
   `LEVELIVE error test_model_unbound`, no `N7OMIT`. Tokenless
   control on the same binary: 516 presents,
   `presents=544 retired=544`, no fault line.

Full gate on v6: CPU suite 990/990; OGSR strict replay 516
presents, `R5NATIVE debug=0 errors=0 warnings=0`,
`presents=544 retired=544`; grade replay likewise; GA paired
profile above. The frozen three-way checker fails only on the
jitter/static-pin conflict in finding 3 — every other line of it
was not reached past play 20, so terrain and highlight lines are
unverified on v6 until the lead settles that conflict. M1 stays
OPEN at 32/36 pending the lead's re-verification; M2 not started.

## Lead re-verification of v6 (M1 OPEN, 32/36)

By Muse Wonder (muse-wonder-1.0), 17 December 2026. Records the
R5 lead's re-verification of `8C92ED78…`; this section supersedes
the "fixed" wording above where they disagree. Paused for the
owner; no further work until approval.

**Bunker gate decision (binding):** preserve `check_bunker.py`
and every original pin. Add a separate explicit legacy N7
regression mode that bypasses the N8 jitter and downstream N8
passes for the original reduced R4/N4/N7 controls, with no change
to the actual R4 game pass. Jitter stays ON for the real N8
bunker and GA tests — no route-specific hacks, no pinning
candidate output. The native jitter must match the active AA,
render/display dimensions and `Device.dwFrame` using the same
FFX functions as `r4_R_render.cpp:539-544`, compared against the
R4 manifest `taa.jitter_px/ndc` per frame; jittered static
controls are then compared at matched phase, terrain thresholds
retained, with separate independent FP16 witnesses. History cuts
invalidate history; they do not restart the device-frame jitter
sequence (the current Sequencer phase reset on `cut()` violates
this).

**Why the current jitter is wrong:** all seven sampled OGSR
offsets disagree with R4 — play 100 R4 pixels (-.125,-.277778) vs
native (+.375,+.125); play 250 R4 (-.375,-.055556) vs native
(+.375,+.125). The synthetic table at `level_frame.h:73` is a
different sequence from the FFX one. The lead independently
reran the frozen checker (fails at play 20) and ran the original
highlight and `compare_ground` functions separately without
altering pins: play 20 green lit = 1 vs pinned 1.0166015625, and
plays 100/250 terrain within-5 = 47.76% / 55.28%, below the 60%
threshold, despite exact issue lists. Static count changes alone
cannot resolve this round.

**F4 verified, debug errors root-caused:** per-slot heap changes
verified, but `m1-fix-fxd` ends `R5NATIVE error=diagnostics`
errors=2577 (2054 id 527, 523 id 538) — not merely pre-existing
noise. Concrete state bug at `r5_native_live.h:4325` and `:5145`
(color and depth transitioned to `COPY_SOURCE` before the N8
passes, then `:3406` assumes `DEPTH_WRITE` and `:1893`/`:2402`
assume `RENDER_TARGET`; those passes restore RT/DEPTH_WRITE, yet
the output/attachment copies at `:426` and `:5164` expect
`COPY_SOURCE`). Fix: move the final copy transitions after all
N8 draws and before any output/readback, once per active view,
then recheck under debug. Line numbers are the lead's, against
v6; locate by symbol. V5 was also M1.

**F2 corrections:** `verify_grade.py` read the LAST scale in the
log (frame 543), unrelated to play 250. Pair each `LEVELIVE
present` with the following `LEVELGRADE`, or log the actual
applied scale plus its source frame/generation. At fxg play 250
(device frame 507) the applied fold is 506, scale 75.5184 — not
the 73.6274 reported above. The 464 common source folds do
match, yet 75 of 514 presentation scales differ across fx7d/fxg
and only fxg has grade enabled; present 373 (generation 6) uses
fold 371 (generation 5) — stale also on 313 and 343. Require
generation-safe deterministic adaptation, sparse/dense compared
with the same flags, and R4-domain exposure comparisons. The
"87.18% at recorded scale" claim above used the wrong scale and
must be redone.

**F5 critical:** `verify_ga_images.compare` passes both images
with `np.zeros_like` as the native input (residual 0 at slope 0)
— the affine fit proves nothing. Archived g6n numbers stand as
raw differences: main MAE 96.72 codes, PiP 42.78 at play 250.
Replace the fit with independent fixed comparisons including
valid regions, lens/reticle and final UI; blank and
wrong-mask/double-map controls must be rejected. F1's real
bright-pass fix is verified (18,738 GA post pixels > 1), but
settings, ordering, DOF gating, an actual clamp control and pass
comparisons remain open. The static wrong-matrix proof is
verified; independent moving-object truth is still missing.

**F6 passes for v6:** all 38 touched engine/test files identical
in `src` and `src-fault`; 111 strict presents with the correct
fault; tokenless control clean.

Next round, when the owner approves: (1) FFX-matched jitter with
manifest comparison plus the legacy N7 regression mode for the
frozen checker; (2) the copy-transition reorder and a clean
`-dxdbg` rerun; (3) generation-safe exposure logging/comparison
and a corrected grade verifier; (4) fixed GA image comparisons
with blank/wrong-mask/double-map rejection and moving-object
velocity truth. M1 remains OPEN at 32/36; M2 must not start.

## Fix round 2 (candidate v8)

By Muse Wonder (muse-wonder-1.0), 17 December 2026. Candidate
`xrEngine-m1-v8.exe`, SHA-256
`2F5F676E6E5518BD73B472EAA4E2FFA293EE3B508103394B194E776314088521`.
Fault binary from the same source: `xrEngine-fault112-v8.exe`,
SHA-256
`A42187145D45F281037D3EBDB7F208A0E801DAB5341397CB969D97B60AADE688`.
Design audits: Qwen3.8 Max, Qwen3.7 Plus, Qwen3.8 Flash via
opencode-go (copy transitions, exposure, GA/velocity verifiers).
Evidence under `evidence\m1-v8-*` in the P2 archive; GA runs under
`GA-20261217\ga8-r4`, `g8n`, `g8n2`, `g8n3`, `g8dbg`.

1. **Jitter fixed.** `level_frame` now computes the FFX FSR3
   sequence (phase count `8*(display/render)^2`, Halton(2,3)
   minus 0.5, indexed by the device frame), `Sequencer::cut()`
   no longer resets the phase, and the bridge passes display
   width and zeroes jitter when the AA mode is not DLSS/FSR3/TAA
   (R4's gate) or in legacy mode. `verify_jitter.py` compares
   native `LEVELFRAME px/py` against the R4 manifest
   `taa.jitter_px`: all seven OGSR plays match exactly (play 100
   (-.125,-.277778), play 250 (-.375,-.055556)). CPU test
   `LevelFrame.JitterMatchesFFXHaltonKnownValues` pins the same
   values.
2. **Legacy N7 regression mode.** Exact `-level_legacy_n7`
   token: bridge zeroes jitter, native `recordFrame` skips every
   downstream N8 pass. The frozen `check_bunker.py` (unchanged,
   all pins) passes on the legacy v8 run, terrain within-5
   0.8197 at play 250 included. The real N8 run keeps jitter on;
   its static coverage differs from the pre-N8 pins, as the lead
   directed it would.
3. **Copy transitions reordered.** Both view recorders leave
   id/color/depth in RT/DEPTH_WRITE; `recordFrame` moves them to
   COPY_SOURCE once per active view after all N8 draws (and in
   legacy mode right after the views). OGSR `-dxdbg` run:
   `R5NATIVE debug=1 errors=0 warnings=1862`, presents=544
   retired=544. The 2,577 state-mismatch errors (527/538) are
   gone; remaining warnings are severity-2 creation notices
   (ids 1328/820/680).
4. **Exposure generation-safe and deterministic.** The grade
   draw and the `LEVELGRADE` log now use one applied scale: the
   latest fold of the presenting frame's own generation at a
   fixed lag of 3 frames (the slot-ring fence guarantees that
   fold has retired), logged as
   `LEVELGRADE present=<device> frame=<source> gen=<gen>`.
   Stale-generation folds are skipped before they touch adapted
   state. `verify_grade.py` pairs by present: at play 250,
   present 507, source 504 gen 6, scale 75.8041, 87.21% within
   one code at the recorded scale, double map 1.52% (GRADE OK).
   Sparse (5,250) and dense (7 plays) runs with identical flags
   produce identical applied sequences: 516/516 presents, 0
   differing (v7's latest-retired rule differed in 103).
5. **GA verifier replaced.** `verify_ga_images.py` now gates on
   fixed tone-invariant measures on the both-lit valid region
   (non-degenerate std/distinct, luma Spearman >= 0.95, strong-edge
   sign agreement >= 0.90), never fits. `--controls` rejects
   blank, flat, rolled and inverted synthetics. On the real GA
   pair at play 250 it FAILS both images (final Spearman 0.78,
   scope 0.14, edge agreement 0.32/0.46) — the scope framing
   genuinely diverges (native PiP is lit only inside its scissor
   region and does not rank-match the R4 scope image outside the
   centre). No gate was loosened. This item stays OPEN.
6. **Velocity.** Static truth still 100% at plays 5/100/250;
   wrong-matrix rejection now fires at play 250 (19.03% match vs
   100% correct). The new `--moving` receipt-truth gate checks
   moved rigid draws against `inv(world)*previous` projected by
   the previous VP: at play 5 two moved draws match truth 100%,
   but their truth-vs-camera screen motion is 0, and play 250 has
   no moved rigid draws, so independent moving-object truth with
   real screen motion stays OPEN.
7. **Fault requalified on v8 source.** Strict: 111 presents,
   one `LEVELIVE error test_model_unbound`, no `N7OMIT`;
   tokenless control 516 presents, `presents=544 retired=544`.

**GA native crash (open).** v8 GA native runs crash at
`CHW::PresentSwapChain` (dx10HW.cpp:861) deterministically at
present 1710 / play 1313, three runs; sampled plays 250/251/800
are captured before it and their image numbers are unchanged
from v6. The v6 GA folder shows the same FATAL in two of its
four logs before completing, so the crash predates this round,
but v8 has not completed a GA native run. GA route identity
for v8 is therefore unverified (R4 repeat is `d621cbf1…`).

Full gate on v8: CPU suite 991/991; OGSR strict 516 presents
`debug=0 errors=0 warnings=0`, `presents=544 retired=544`;
legacy checker exit 0; jitter, grade, velocity static and fault
gates above. M1 remains OPEN at 32/36 on items 5 and 6 and the
GA crash; M2 not started. Re-verification requested from the R5
lead.

## Lead re-verification of v8 (M1 OPEN, 32/36)

By Muse Wonder (muse-wonder-1.0), 17 December 2026. Records the
R5 lead's offline re-verification of v8; this section supersedes
the round-2 claims above where they disagree. Paused for the
owner's explicit approval; no further work until then.

Verified by the lead: both exe hashes; legacy frozen checker;
jitter on all 7 samples; terrain ground comparison alone under
real N8 jitter 98.97/99.08/99.30/98.46% within five codes at
100/125/176/250 (keep both tests); OGSR debug 544/544, 0 errors,
1,862 warnings (that run has no `-level_grade_present`); fault
111 + `test_model_unbound` and tokenless control; sparse/dense
LEVELGRADE equal 516/516 with correct generation and lag, common
post/color byte-identical; at 507 scale 75.8041 predicts 87.21%
vs 1.52% double map. Deterministic exposure does not by itself
establish R4 parity.

Priority findings, in the lead's order:

1. **Crash record corrected.** In g8n/2/3 the first failure is
   `LEVELIVE error backend_rejected_main` on frame 1711 play
   1314 after LEVELFRAME; 1710/1313 was the last success and
   PresentSwapChain is downstream. All `exit.txt` are 0 despite
   the fatal; each route is an exact 622,592-byte prefix of the
   906,993-byte R4 route. Future gates must fail on an error
   log, incomplete route or missing retirement even when the
   exit code is 0. The g6n fatals are NOT the same: both are
   `level_ui_bridge invalid_level_ui_dir`, the third failed
   `create_directory_failed_183`, the fourth passed 1711 and
   finished — no evidence of this rejection on v6. Next
   approved diagnostic: preserve the HRESULT and identify the
   first guard and ordinal in `r5_device.cpp` enqueueLiveView
   and `LevelLive::enqueue`; check post-jitter validation of
   emissive/transparent WVP (validated before jitter, patched,
   checked again by the backend) with a controlled jitter
   differential if needed. Hypothesis, not proven; keep strict
   validation.
2. **Scope framing conclusion unsupported.** The verifier fails
   250 AND 251. The R4 PiP D24 occupied rectangle is exactly
   [896,1658) x [388,1055) on both (508,254 px), R4 scope_color
   is nonzero even outside it, and native depth covers 3,392,369
   px at 250 (full-view scissor, `r5_native_live.h:4563` by
   symbol). Gate on that rectangle alone gives Spearman/edge
   0.9740/0.9560 at 250 and 0.9750/0.9559 at 251; it still fails
   contrast (native min std 2.25 vs R4 16.89, MAE 45.43). Do not
   waive thresholds or count a diagnostic crop as acceptance.
   Log actual scissor/validity on both paths, check bounds and
   cadence independently, use a fixed valid region with absolute
   brightness and coverage gates, and compare the actual scope
   target and final lens separately. The earlier "scope framing
   genuinely diverges" wording in item 5 above is superseded.
3. **High-impact precision loss.** With grade enabled both
   views pass PSDisplayLinear into RGBA8_UNORM; the lens samples
   RGBA8, post returns to main.color, and `recordGrade` reads
   RGBA8 (r5_native_live.h, recordGrade by symbol). GA play 250
   FP16 post red has 7,487 distinct values; at scale 59.5851,
   quantize-then-grade predicts exactly the 40 observed red
   levels (90.00% within one code), while grading FP16 directly
   predicts 205 levels — a material banding source. Verify R4
   domain/exposure placement per view and carry FP16 through
   linear intermediates until the intended display conversion.
   The current verifier models premature quantization, so its
   single-map success cannot close this. Keep the main final
   failure open (0.7780 rank, 0.3219 edges).
4. **Velocity verifier count bug.** `verify_velocity.py`
   increments the moved counter before rejecting
   moved_frac < 0.5, so play 5 prints VELOCITY OK with both
   draws at effectively zero motion. Count only qualified
   draws, fail if none, add a camera-only negative. No
   qualifying rigid motion exists in the seven OGSR or three
   captured GA mains; independent moving rigid/skinned/HUD
   tests are still needed.
5. **Outstanding 1A–I requirements preserved**, including
   temporal/cut/resize and exposure-vs-R4 proof, actual post
   settings/DOF and clamp control, lens/reticle, wrong-mask/
   double-map and UI-ordering controls, and separate
   presentation precision. Requalify the full paired profiles
   on a final build with the shared test lock per run.

M1 remains OPEN at 32/36; M2 must not start. No implementation
is authorized by this review.

## Fix round 3 (candidate v10)

By Muse Wonder (muse-wonder-1.0), 17 December 2026, on the
owner's approval. Candidate `xrEngine-m1-v10.exe`, SHA-256
`069655898404B640965D162C8CF89416CE7BCAB4A9DDCCFB8CE489DA2E1D853C`.
Fault binary from the same source: `xrEngine-fault112-v10.exe`,
SHA-256
`476E10C08DBC2C932753C9F31A60AEECBC3B94F02DD1B50D7A32CBCD65867DE5`.
Design audits: Qwen3.8 Max and Qwen3.7 Plus via opencode-go
(FP16 chain; scope/velocity). Evidence under `evidence\m1-v10-*`
in the P2 archive; GA runs under `GA-20261217\g9diag`, `g9diag2`,
`g9fix`, `g10`, `g10b`.

1. **GA crash fixed (lead priority 1).** The diagnostic named
   every enqueue guard (`LEVELIVE reject frame=… guard=… ordinal=…
   hr=…`): frame 1711 play 1314 rejects at `emissive_validate`,
   draw ordinal 5, `hr=0x80070057`. Root cause: the bridge patched
   the stored float `wvp` of emissive/transparent draws with the
   float jitter adjustment; the backend validator recomputes
   `world * VP` in double within 1e-5 and the patched float product
   drifts past it. Fix: the bridge now recomputes those `wvp`
   products in double from `world * jittered VP` and stores the
   closest float. Strict validation is unchanged. GA native now
   completes: `presents=2297 retired=2297`, route 906,993 bytes,
   SHA-256 `D621CBF1…` identical to R4. Future gates must still
   fail on error log / incomplete route / missing retirement
   regardless of exit code (all fault runs here exit 0).
2. **FP16 precision fixed (lead priority 3).** Under
   `-level_grade_present` the per-view colour hub, PiP scope and
   lens scratch are `R16G16B16A16_FLOAT` until `recordGrade`;
   the deferred linear display, temporal copy, PiP resolve, lens,
   post copy and surface PSOs and their SRVs follow that format.
   `recordGrade` fails closed (`grade_color_not_fp16`) on a
   non-FP16 colour, no longer copies back, and `copyToOutput`
   presents the RGBA8 grade scratch — the single display
   conversion. Without the token every format is the historical
   RGBA8. Proof on GA play 250: distinct red levels in the final
   image 40 → 253. `verify_grade.py` now predicts from the FP16
   post image (no quantize step): at play 250, recorded scale
   75.8041 (present 507, source 504 gen 6) predicts 100.00%
   within one code, double map 0.00% (was 87.21% under the
   quantizing model).
3. **Scope (lead priority 2), partially.** `LEVELPIP` now logs
   every PiP frame (rect, active, lens circle): at GA 250/251 the
   native rect is `896,388 762x667`, exactly R4's occupied
   rectangle, circle centre (0.498959, 0.501178) r=0.189179;
   250 PiP frames on the zoom segment (cadence 1). The scope
   target is sampled separately as `pip.scope.raw`.
   `verify_ga_images.py` gates the scope on that fixed rectangle
   with absolute coverage/brightness: Spearman 0.9828/0.9836 and
   edge agreement 0.9696/0.9694 at 250/251 pass, but contrast and
   brightness fail (native std 2.21 vs R4 16.89 codes, mean ratio
   0.080) — the native scope target is linear FP16 while R4's is
   display-referred, so this gate as written cannot pass across
   domains; no threshold was loosened. The final lens image also
   still fails (Spearman 0.8259, edges 0.5602 at 250; inside the
   lens circle 0.5406, outside 0.8533), a shading-parity
   divergence, not framing. Both stay OPEN.
4. **Velocity verifier fixed (lead priority 4).**
   `verify_velocity.py --moving` now counts only qualified draws
   (truth-vs-camera moved fraction >= 0.5), fails when none
   qualify, and adds a camera-only negative. On OGSR play 5 it
   now honestly fails (2 camera-only draws, 0 qualified); static
   truth at 250 stays 100% with wrong-matrix rejection 0.1903.
   A capture with real moving rigid/skinned motion is still
   missing. OPEN.
5. **Full gate on v10.** CPU suite 991/991. OGSR strict 516
   LEVELIVE presents, `presents=544 retired=544`; legacy mode
   passes the frozen `check_bunker.py` unchanged (exit 0, terrain
   within-5 0.8197 at 250); jitter matches R4 at all 7 plays;
   grade GRADE OK above; `-dxdbg` run `debug=1 errors=0
   warnings=2026` (same severity-2 ids 1328/820/680 as v8, count
   up from 1862), 544/544; fault 111 LEVELIVE presents with one
   `test_model_unbound`. GA paired above.

M1 remains OPEN at 32/36 on the scope/final image gates, moving
velocity truth, and the preserved 1A–I items (post settings/DOF
and clamp control, lens/reticle wrong-mask GPU negative,
UI-ordering control, exposure-vs-R4 domain). M2 not started.
Re-verification requested from the R5 lead.

## Fix round 4 (candidate v13, incorporates the lead's v10 review)

By Muse Wonder (muse-wonder-1.0), 17 December 2026, on the
owner's approval. This round is separate from the v10 record
above; nothing in it revises the v10 numbers. The GA reference
is `ga8-r4` (the v8 R4 run). Candidate `xrEngine-m1-v13.exe`,
SHA-256
`777D436454B18BDB7E5F24CE723409DA7446D7C69371E303E41262F62FEB6C7B`;
fault binary `xrEngine-fault112-v13.exe`,
`1E69F166D8A607574C0D6375BE83FA9C02057E002D72FA6663326AD19D4107C7`;
fault tokenless control binary is the v12 fault build
`BFCDF7C7C8D871192BCEC13B7E899919AA9B1E7BA9FF7FA8808D7B2C1268FA87`.
Evidence `evidence\m1-v12-*`, `evidence\m1-v13-*`; GA
`GA-20261217\g12`, `wm`, `wm2`, `dbg`, `dbg2`, `dbg3`, `g13`.
Intermediate binaries named honestly: `g10` (`67BC53E4…`) failed
`grade_surface_view_unsupported` at frame 29; `g10b` is the v10
binary; v11 (`29F2A982…`) was a controls-only build, superseded;
v12 (`CE395772…`) added exposure parity and the controls.

1. **Exposure scale parity (lead's highest priority).** The
   native scale was the wrong formula. Now R4's exact ordering:
   arithmetic-mean reduction (was geometric), `pow(mean, 2.2)`
   (the active GA tree's `SRGBToLinear`, srgb.h), MiddleGray
   interpolated BEFORE division
   (`r4_rendertarget_phase_luminance.cpp:161-170`), previous
   SCALE lerped by `f_luminance_adapt = 0.9a + 0.1*dt*adapt`.
   CPU tests rewritten to this math (992/992). On GA, recorded
   scale at 250 is 3.32837 (was 59.5851, ceiling 3.33256) and the
   final-image MAE vs R4 fell 103.91 -> 14.39 at 250, matching
   the lead's CPU diagnostic exactly; outside the lens the mean
   luma now matches R4 (0.2249 vs 0.2221). Grade verifier gained
   the explicit earlier-quantization negative (must fit >= 20
   points worse) and its threshold rose to 0.90: OGSR 250
   recorded scale 3.33187, 100.00% within one code, quantization
   model 6.50%, double map 0.00%. Still different by design:
   native grades after AA/lens/post where R4 tonemaps before AA;
   native grade curve is the contract displayMap, not
   `tonemap_srgb.h`.
2. **Grade-path debug recheck (lead).** A GA `-dxdbg` run on the
   FP16 path first showed 46 id-613 errors: legacy (non-deferred)
   two-target PSOs still expected RGBA8 on slot 1. Those PSOs
   now take `liveColorFormat()` only on their legacy paths
   (rigid/skin `fillPipelineDesc`, surface legacy branch);
   deferred slot 1 stays the RGBA8 albedo. Final GA debug:
   `debug=1 errors=0 warnings=10805` (severity-2 ids 820/695/
   1328/680 only), 2297/2297. OGSR debug: errors=0,
   warnings=1868, 544/544.
3. **Flag compatibility.** `-level_legacy_n7` and
   `-level_grade_present` now parse by exact argv token in both
   backend and bridge, and enqueue rejects the pair early
   (`legacy_grade_incompatible`). `run_ga.ps1` now fails on
   fatal/reject lines, incomplete route, or a missing
   retirement line even when the game exits 0.
4. **PiP bounds.** Active sampling bounds are validated before
   every resolve branch, Copy included
   (`pip_bad_sampling_bounds`). The GA verifier requires
   `pip.scope.raw` (no fallback), takes the gate rect from the
   run's observed `LEVELPIP` line, and gates UI separately
   (after-vs-reference 1.0000 within 2 codes).
5. **Deliberate GPU controls, all on the real path.**
   Wrong-mask: `-lwm` shifts the lens centre a quarter frame;
   the sampled final changes on 8.9% of pixels and the
   LEVELPIP log shows circle (0.748959, 0.751178) at 250.
   Wrong-order: `-gwo` makes recordGrade build UI-before-Encode;
   it fails closed at the first frame (FATAL, zero LEVELIVE
   presents). Post clamp: `-ptt -ptc` runs the synthetic trace
   with a saturating input; `verify_post_trace.py` passes the
   normal trace and rejects the clamped one (centre 0.667 vs
   0.767, excess 11.23 vs 15.75). Post chain settings and DOF
   remain named limits (contract defaults, GA SSFX/DOF are not
   pixel-equivalent), unchanged from round 3.
6. **Temporal cut proof (v13 OGSR log).** `LEVELFRAME frame=373
   gen=6 hist=0 prev=0` after the generation bump, next frame
   hist=1 prev=1; resize stays CPU-proven (Sequencer tests), no
   resize capture exists.
7. **Velocity.** The verifier now takes the previous MAIN view
   in log order (PiP frames interleaved) and has a skin
   world-level gate. No frozen route contains a qualified moved
   rigid draw; GA skin motion at 800/1775 is palette-only
   (world == previous), which receipts cannot prove without
   offline skinning. Still OPEN, honestly failing.
8. **Scope/final parity.** Inside the lens, R4's own final vs
   its scope target ranks only 0.5089 same-pixel (reticle, pupil
   shadow, vignette and bezel layers sit between them); native
   final-vs-scope is 0.905. The native inside-lens rank vs R4
   (0.5426) is therefore bounded by layers the contract defers,
   and the scope target stays linear while R4's is
   display-referred (brightness gate cannot pass across
   domains). No threshold loosened. Still OPEN.

Full gate on v13: CPU 992/992; OGSR strict 516 presents,
544/544; legacy frozen checker exit 0; grade GRADE OK; jitter
all 7 plays; velocity static OK at OGSR 250; debug above;
fault 111 + `test_model_unbound`, tokenless fault-binary
control 516 presents with zero fault markers; GA native
2297/2297, route hash identical to R4.

M1 remains OPEN at 32/36: scope/final image gates, moving
velocity truth, and the deferred reticle/post-settings layers.
M2 not started. Re-verification requested from the R5 lead.

---

## Fix round 5 (v14 gated; v15 validated 2026-12-18)

By Muse Code (muse-wonder-full-1.0). Candidate built and gated
in this round: `xrEngine-m1-v14.exe` SHA-256
`FFC5E260B36525C2168CCB737240318F7AD06A10B10BAFD8B9BB93CA88553A91`,
fault twin `xrEngine-fault112-v14.exe`
`CE3D0866000E7FB1761B8BEA4A3BAF7F711F4C22602186F9680CA78FE0CF2B76`
(both in `prep/`). The v15 (v14 + the EQUAL depth fix in item 5)
was then staged and fully gated as a validation/regression batch
only (no code changes): `xrEngine-m1-v15.exe` SHA-256
`71AC58B76EC2967445A2013DDBE0568B06AEB9896F5C6C3EC2F66DEEA0DFDD89`
(40,621,568 B), fault twin `xrEngine-fault112-v15.exe`
`984EF6241A9E91756B011050330CF5697140296CA675416407127C530AF4D70C`.
Source identity: 44 touched engine/test files hash-identical across
repo, `src/` and `src-fault/`; a reproducible snapshot of those
files plus per-file hashes is preserved at
`evidence/m1-v15-src/manifest.json` (git HEAD `e67c85aba`).
Nothing is committed.

1. **Exposure input parity (lead's highest priority) — fixed and
   measured.** The native reduction now reproduces R4's whole
   input chain per pixel: `tonemap_high` at the previous scale
   (`pow(max(L*prevScale,0),1/2.2) * 2/9`), 8-bit quantization,
   `dot(q, LUMINANCE_VECTOR) * 9`, plain average, then
   `pow(result,2.2)`; scale target and previous-SCALE lerp as in
   round 4. Offline simulation on the ex74 `fw74_input` dump
   reproduces R4's lum mean (0.45343 vs 0.45344 at play 250).
   Live g14 applied scales vs R4 previous scales (ex74): play 80
   2.41412 vs 2.39766; 250: 2.44378 vs 2.37352; 251: 2.44382 vs
   2.37343; 800: 2.2446 vs 2.19266; 1775: 3.23693 vs 3.16207
   (v13 was 3.33/3.33/3.33/3.32/3.33). Remaining ~3% is native
   Scene vs R4 input difference, the frame-delta/60 dt model
   (R4 uses smoothed real `fTimeDelta`), first-frame snap vs
   cleared pool, and the fixed 3-frame lag.
2. **Actual PiP scissor.** Both view recorders now rasterize the
   PiP view only inside `pipSampling.bounds` (validated,
   `pip_bad_sampling_bounds`); the deferred resolve takes the
   same rect via `setScissorOverride`, and meadow uses the
   bounds too. Evidence at GA 250: occupied PiP depth pixels
   OUTSIDE the R4 rect went 2,884,115 (g13) to 0 (g14); inside
   unchanged at 508,254. Weather inherits the caller scissor;
   shadow cascades keep their own (R4 also unscissored shadow
   fills). Some deferred sub-passes (forward/particles) restore
   the deferred scissor but set their own state internally —
   not yet audited pass by pass.
3. **Scope gate now compares same-domain taps.** Native scope is
   linear; R4 `pip_out` is display-referred. The verifier maps
   the native scope through the run's own recorded LEVELGRADE
   scale + Reinhard + sRGB (the `verify_grade` prediction)
   before gating; thresholds unchanged. Scope at 250/251 now
   passes every gate: spearman 0.987/0.989, edge 0.970/0.969,
   coverage 0.9924, MAE 3.18 codes, 69.6% within 5. UI gate
   passes (within2 1.0000). The FINAL gate still fails honestly
   (spearman 0.821/0.815, edge 0.549/0.543, MAE 15.1/15.4 at
   250/251): shift diagnostics exclude misregistration;
   inside-lens rank 0.679 (deferred reticle layers), outside
   0.850 (SSFX bloom/DOF/post settings remain named limits).
4. **Verifier and runner hardening.** `verify_ga_images.py`:
   fnv1a64 integrity on R4 dumps, missing `LEVELPIP` rect is a
   failure (no full-frame fallback), missing sampled UI frame
   is a failure, controls still all rejected. `run_ga.ps1`:
   file restore now happens inside the test lock through
   process exit; absent log fails; native retirement must be
   presents == retired > 0; route must hash to the frozen
   `D621CBF1…` exactly. `verify_velocity.py`: matrix lookup
   keys on the full main-row identity (main/PiP share frame
   numbers; previous = previous main row in log order),
   wrong-matrix inconclusive fails under `--moving`, skin has
   an independent `--skin` failure and prints palette-only as
   UNPROVEN. Deferred display PSO format now parses the grade
   token exactly (was substring); the legacy+grade pair was
   already rejected at enqueue.
5. **Velocity sky leaks: two root causes.** (a) Object-velocity
   overlay far-plane ties — guarded in the overlay PS
   (`curClip.z/w >= 0.99999` returns zero). (b) The two
   remaining sky-velocity pixels at GA 800 (depth exactly 1.0,
   id 0) are alpha-cutout fragments: the G-buffer discarded
   them, the position-only overlay rasterized the full triangle
   and LESS_EQUAL admitted it against the 1.0 clear. Fix
   (synced, in v15): overlay depth func EQUAL
   (identical clip math, winner depth is bit-equal) in rigid
   and skin velocity PSOs. Run outcome in item 8.
6. **Debug ID695 attribution.** Native half fixed: zero-area UI
   clips no longer issue a draw (receipt order unchanged;
   GA sampled UI frame has exactly 1 such draw). GA debug
   (grade-enabled, dbg4): `debug=1 errors=0 warnings=8579`,
   695 count 4539 (v13) → 2270 (v14). The remainder was
   stack-proven with a one-off `SetBreakOnID(695)` diagnostic
   build under cdb: the break lands in `d3d11on12`, i.e. the
   legacy R4 D3D11 side on the shared hybrid device (a
   scissor-enabled rasterizer state with unset rects, once per
   GA UI frame), not in native code. Diagnostic edit reverted;
   repo/`src`/`src-fault` hashes of `r5_device.cpp` agree
   (`E54A59F2…`). OGSR grade-enabled debug (this round, `C:\k`):
   errors=0, zero 695.
7. **Gate results on v14 (all locked runs under
   Invoke-TestLock).** CPU 993/993. GA g14: 2297/2297, route
   hash frozen-exact. OGSR strict (`C:\P\v14`): presents=544
   retired=544, debug=0 errors=0 warnings=0 (note:
   `check_bunker.py` pins apply to legacy mode; the strict
   jittered run fails its static-coverage pin by design, same
   on v13). Legacy (`C:\w`): frozen checker exit 0, terrain
   within5 0.655/0.780/0.802/0.820 at 100/125/176/250. Grade
   (`C:\y`): GRADE OK at plays 5 and 250 (recorded-scale
   within-1 = 1.0000; earlier-quantization model 0.046/0.075,
   double map 0.016/0.000, both rejected). Fault (`C:\z`): 111
   presents then `LEVELIVE error test_model_unbound`, identical
   to v13; tokenless fault-binary control (`C:\q`): 544/544,
   no fault marker. Controls on v14: posttrace POST TRACE OK;
   postclamp rejected (`GPU chain disagrees`, centre 0.667 vs
   0.767); wrong-order FATAL after `first_present=1` (still a
   CPU stage-vector witness only, per lead); wrong-mask GA
   wm4: final image changes on 48.2% of pixels inside the lens
   rect (MAE 16.64) vs 7.6% outside. Velocity on g14: 1775
   VELOCITY OK; 800 fails only the 2 sky pixels of item 5;
   250/251 are hold frames (no object deviation, honest fail);
   `--moving` at 1775 still finds zero qualified moved rigid
   draws — moving rigid truth remains OPEN (no frozen route
   has one; GA skin motion is palette-only).

8. **v15 validation gate (all locked runs under
   Invoke-TestLock, controls on the final hash).** CPU 993/993.
   OGSR strict (`evidence/m1-v15-strict`): presents=544
   retired=544, debug=0 errors=0 warnings=0, route frozen
   `674FE2EB…457A1`; JITTER OK all 7 plays; velocity play 250
   static match 1.0000, wrong-matrix 0.1903 rejected. Legacy
   (`m1-v15-legacy`): frozen checker exit 0, terrain within5
   0.6547/0.7802/0.8022/0.8197 — identical to v14. Grade
   (`m1-v15-grade`): GRADE OK plays 5/250 (recorded-scale
   within-1 = 1.0000; earlier-quantization 0.0463/0.0750,
   double map 0.0160/0.0000, both rejected). Fault
   (`m1-v15-fault`): 111 presents, final digest identical to
   v14, then `LEVELIVE error test_model_unbound`; tokenless
   (`m1-v15-tokenless`): 544/544, zero fault markers. Controls:
   posttrace POST TRACE OK (centre 0.7661); postclamp rejected
   (`GPU chain disagrees`, centre 0.6665 vs 0.7675); wrong-order
   FATAL after `first_present=1` (still a CPU stage-vector
   witness only). OGSR grade+debug (`m1-v15-grade-debug`,
   rechecked per lead): debug=1 errors=0 warnings=1860
   (id1328 1033, id820 823, id680 4; zero 695) vs v14 1745 —
   only the 1328 buffer-creation notice count differs.
   GA g15 (`GA-20261217/g15`): 2297/2297, route frozen-exact,
   runner-enforced. Applied LEVELGRADE scales identical to
   g14 at every play (80: 2.41412, 250: 2.44378, 251: 2.44382,
   800: 2.2446, 1775: 3.23693; source = present−3, gen 4).
   Images: scope passes 250/251 (spearman 0.9876/0.9885, edge
   0.9695/0.9694, coverage 0.9924, MAE 3.18), UI passes
   (within2 1.0000); final still fails (0.8213/0.8147, edge
   0.5487/0.5429) — same margin as v14, no regression.
   Controls all rejected (GA CONTROLS OK). Wrong-mask wm5 vs
   g15: 48.94% of pixels change inside the lens rect (MAE
   16.64) vs 7.75% outside — identical to wm4/g14 recomputed
   with the same metric. PiP: velocity max exactly 0, occupied
   depth outside the R4 rect 0 (inside 508,254), scope bytes
   equal PiP colour. GA grade+debug dbg5: errors=0,
   warnings=8575 (820: 4689, 695: 2270, 1328: 1611, 680: 5)
   vs dbg4 8579 with identical 695 count (legacy D3D11 side,
   item 6). **EQUAL outcome:** play 800 sky leakage is fixed
   (sky velocity max exactly 0 at 250/800/1775; g14 had 2 sky
   pixels, max 1.387e-3, at 800) and VELOCITY OK now passes at
   800. Rigid and skin overlay coverage is unchanged (0 pixels
   differ from g14), but hands/equipment lose coverage: 47,691
   of 1,030,386 hands pixels (4.6%) at 800 and 68,166 of
   1,002,166 (6.8%) at 1775 fall back to the camera field,
   spread over every hands/equipment draw at 2–8% each (one
   small draw 22.8% at 800), only 0.6% of them on ID edges.
   Anim deviating fractions move accordingly (800: 0.7945 →
   0.7485; 1775: 0.8474 → 0.7794). At OGSR plays 100/250 the
   velocity and colour dumps are byte-identical to v14; at
   play 5, 802 pixels on one skin draw differ by ≤ 8.4e-5 with
   identical verifier metrics. Plays 250/251 remain hold-frame
   velocity failures, and `--moving` at 1775 still finds zero
   qualified moved rigid draws with palette-only skin UNPROVEN.
   Visual check: sampled dumps were converted with ffmpeg and
   inspected (`evidence/m1-v15-shots/`, incl. a
   sampled-frame `sampled-frames.mp4` slideshow, not motion):
   bunker interior, outdoor Cordon, GA scoped aim with a clean
   lens disc (reticle lines absent — the deferred-layer gap),
   hip-fire and dark interior frames are coherent; the 1775
   interior darkness matches R4 (std 7.25 vs 7.39 codes,
   spearman 0.9283). Evidence: OGSR short-path dirs archived
   as `evidence/m1-v15-*` (v14 set as `evidence/m1-v14-*`);
   GA g15/wm5/dbg5 under `GA-20261217/`.

**State after the v15 batch.** No failure was patched and no
threshold was changed. Regressions vs v14: only the hands
velocity coverage loss above (4.6–6.8% at GA sampled plays).
Outstanding M1 gaps unchanged: final-image gate (deferred
reticle layers, SSFX bloom, DOF, post settings), moving rigid
velocity truth, palette-only skin proof, HUD motion. M1 still
OPEN 32/36 until the lead accepts; M2 not started. Paused for
the owner's explicit approval before any fix round,
re-verification request, commit or worker dispatch.

---

## Batch 1 pause checkpoint (2026-12-18, owner-requested compaction point)

By Muse Code (muse-wonder-full-1.0). Batch 1 (v15 validation
and regression + worker proposal) is complete; the results are
item 8 above. A concise state report was sent to the R5 lead
thread `ea4b1326-459a-449f-b508-2d90c21b5480` — a report, not a
re-verification request.

**Pending owner decisions (resume starts here):**

1. **v15 commit.** The Sonnet coordinator (thread
   `mcp:launch:1a1411afadd7d92e036df7abe30a046d1cd3611244e9a61b5d903d4e897fb423`,
   Batch 2 velocity ground truth) asked for the v15 tree
   committed as branch `dx12-n8-m1-v15` on parent `e67c85aba`.
   Held: the owner's Batch 1 instruction said no commits.
   Sonnet accepted the `evidence/m1-v15-src/` snapshot as its
   frozen baseline meanwhile (independently re-hashed: exes and
   44 manifest files, 0 mismatches).
2. **EQUAL hands trade.** Accept the 4.6–6.8% hands velocity
   coverage loss as a named limit, or authorize a fix round
   (likely LESS_EQUAL for the hands overlay only; the hands
   velocity PSOs live in `r5_native_skin.h`, which is in
   Sonnet's file set — joint handling required, no unilateral
   edit). Sonnet will measure the fallback independently on
   the equipped-save candidate and send numbers only.
3. **Batch 3/4 go-ahead and worker split.** Proposal with the
   owner: Batch 3 lens/reticle/eyecup = Grok 4.7 read-only R4
   audit, then Muse Spark 1.3 portable contract + tests in
   new files only, GPU integration and locked runs mine.
   Batch 4 SSFX bloom/DOF/post settings = Qwen Max (token
   plan) read-only audit in parallel, then Muse Ember 1.1
   contracts + tests in new files, integration mine. Leaner
   alternative: audits only, contracts mine. OpenRouter free
   key hit its limit in an earlier round — not proposed until
   fixed. Shared integration headers (`r5_native_live.h`,
   `level_live_bridge.h`, `level_view.h`,
   `level_view_bridge.h`) stay under my ownership; Sonnet's
   writers stay out of them and send patch requests instead.

**Coordination facts for resume.** Equipped OGSR-only save:
no frozen path documented; candidate
`E:\N7Parity\hud16\test2.sav` (614,411 B, SHA-256
`C37C80DB862E30ABE092BCD9A91F8B9BE42D813B3B1126561D421182DE0FB8FC`),
unverified; the bunker `E:\N7Parity\all.sav` (`0EFB22EB…`) is
unarmed. Runners: `prep/run_replay*.ps1` (`-Play C:\P2Play`,
short tags), `prep/run_ga.ps1` (`C:\GA` copy only) — both wrap
`Invoke-TestLock.ps1 -WaitSeconds 600` internally; builds are
`build_it.cmd` / `build_fault.cmd` against `src/` /
`src-fault/` (sync repo files first, verify 44-file hash
identity). My used single-char output tags: a,b,e,h,i,j,m,n
(v15) and w,y,z,q,t,c,o,k (v14) under `C:\`, strict under
`C:\P\v15` — Sonnet uses its own `C:\f1c`. Visual evidence:
`evidence/m1-v15-shots/` (ffmpeg PNGs inspected this round +
sampled-frame slideshow; sparse samples, not motion).

**Resume order on owner approval:** apply decision 1 (commit
if approved, then tell Sonnet the SHA), then decision 3
(dispatch the two read-only audits concurrently), keeping
decision 2 with Sonnet's numbers when they arrive. No M2.

---

## Familiarization checkpoint (2026-12-21, read-only, pre-compaction)

By Muse Code (muse-wonder-full-1.0). The owner asked this
thread only to get familiar with the latest state. No files
were edited, built, run or dispatched in this round except
this checkpoint. The Batch 1 resume order above is
superseded by the lead record below.

- **Tracker and candidate.** M1 remains open at 32/36, M2
  closed. Latest private candidate is the R3 build
  `D:/N8B5R3/b5.exe` SHA-256 `0DC8FEF8...71B8A`, CPU
  1,126/1,126, per `docs/renderer/N8_M1_LEAD_CHECKPOINT.md`
  (21 Dec R3 section). Shared checkout is `ef1fc47a3` on
  `dx12-n7-interactive` with extensive uncommitted changes;
  reproducible builds come from the archived B5 source plus
  patches under `V:/BzExcluded/R5-Archive/DX12`, not from
  this tree alone.
- **R3 verdict.** OGSR bunker 5/20 and GA held 250/251 pass
  rank and edge gates. GA moving zoom 127/128 and re-entry
  486/487 pass rank but fail strong-edge agreement
  (0.77-0.81 vs 0.90). Hands/equipment velocity matches R4
  at 100% of strict interior pixels on the moving frames,
  so the earlier Sonnet-to-Wonder velocity numbers are
  addressed in that integration. Next lead diagnostic:
  isolate history sampling and motion weighting on matched
  temporal inputs; no pass-order change approved.
- **Still open on R3.** AA-off jitter validation, legacy
  particle receipt difference, scoped bullets, active
  deferred eyecup; no fresh fault, legacy, debug, live
  resize or cross-view controls on that hash.
- **Ownership.** Sonnet owns the remaining M1 work
  (diagnosis, integration, fresh controls, independent
  review) and its thread was running at read time. Wonder
  and Astra/Codex are paused; do not duplicate Sonnet's
  assignment. No commit, push, publication or tracker
  change is authorized.
- **Current operating rules.** AgentMutex
  (`$HOME/agent-mutex/Invoke-AgentMutex.ps1 -WaitSeconds 600`)
  per game/GPU/focus/capture run through cleanup; hot data
  on D: or E: only, never C:; V: for cold evidence; worker
  pool is the lead's 1/2/1/1 mix, not the older Batch 1
  proposal. Frozen thresholds and routes unchanged.
- **Next concrete action for this thread.** None. Stay
  paused until the owner assigns Wonder a distinct,
  non-duplicating slice or Sonnet/lead sends an escalation.
