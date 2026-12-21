# N8 M1 parts 4–8 GPU checkpoint (1E temporal, 1F PiP, 1G lens, 1H post, 1I presentation)

By Muse Wonder (muse-wonder-1.0), 17 December 2026. Coordinator's own
record; Astra's checkpoints are untouched. Base
`6b0fcbb13bc79e90df091aa254202d3a87d2c7cf` (checkout HEAD `e67c85aba`,
docs-only above the base). Changes are uncommitted in the working tree for
owner review; no push, no milestone credit, tracker stays 32 of 36.
Parts 1–3 are recorded in
[N8_M1_1B1C_GPU_CHECKPOINT_WONDER.md](N8_M1_1B1C_GPU_CHECKPOINT_WONDER.md)
and [N8_M1_1D_GPU_CHECKPOINT_WONDER.md](N8_M1_1D_GPU_CHECKPOINT_WONDER.md).

Worker pool, per owner instruction: Muse is out. Designs for parts 5–8
came from the approved pool only — Qwen3.8 Flash (OpenCode Go) for 1F,
Grok 4.7 (Grok Build) for 1G, Qwen3.7 Plus (OpenCode Go) for 1H, and
Modal Qwen3.8 Flash Next for 1I. The pool was sufficient; nothing else
was needed. Integration stayed sequential because parts 4–6 all share
[r5_native_live.h](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_live.h).

## Part 4 — 1E-GPU main temporal resolve (done, gated)

- New `ogsr_engine/Include/level_temporal_shader.h`:
  fullscreen resolve implementing `level_temporal::resolve` — NDC
  reprojection, 3×3 neighbourhood clamp, `kHistoryWeight` blend,
  fall-back to current outside the image or on invalid history.
- `LevelLive::recordTemporal` runs after every view records, main view
  only: current RGBA8 colour, the previous FP16 history slot (1B SRV
  heap pattern, own 4-descriptor heap) and the 1C velocity target go in;
  the resolved colour lands in the current history slot, then a second
  draw presents it back into the RGBA8 scene target that `copyToOutput`
  copies to the swapchain. Warm-up frames write current into history
  and skip the present copy, so the first frame stays bit-exact.
- Deliberate failures at record time: a jitter phase whose
  `jitterOffset` does not match the record, and a history slot from
  another generation, both return errors instead of blending.
- Velocity is now real camera motion: a follow-up pass
  (`ogsr_engine/Include/level_velocity_shader.h`,
  `recordVelocity`) reconstructs world position from the main depth
  and the inverse current view-projection, projects it through the
  previous view-projection, and writes current-minus-previous NDC —
  the `level_motion::computeVelocityNdc` convention — into the 1C
  target before the resolve reads it. Sky gets zero and frames
  without a previous matrix keep the zero clear. Per-object velocity
  from previous draw transforms (rigid, skin, hands, equipment) is
  still open, and vegetation has no previous data in the contracts,
  so moving objects are compensated as static geometry for now,
  bounded by the neighbourhood clamp. PiP never runs either pass.

## Part 5 — 1F-GPU PiP scope resolve (done, gated)

- New `ogsr_engine/Include/level_pip_shader.h`
  plus `recordPipResolve`: the PiP target gains a scope colour target
  sized to the main view. Equal sizes copy (`CopyResource` equivalent);
  differing sizes run the spatial resolve — one linear-clamp sample per
  destination pixel, no history input, so PiP can never ghost.
- The scope target is fully overwritten every PiP frame, so zoom exit
  and re-entry start clean by construction. Direct mode stays deferred
  with its tight-lens state, and the bridge still carries no scissor
  rect, so the clamped bounds are the full source today; the
  `pip_bad_sampling_bounds` failure remains CPU-pinned until a rect
  producer exists.

## Part 6 — 1G-GPU lens composite (done, gated)

- Colour-space contradiction settled from the Grok audit and the
  contract header: both inputs are display-referred (the scope picture
  is tonemapped once in its own combine; the native main colour is
  already display-encoded), so the lens blends display-referred and
  applies no curve of its own. A second lens-only curve stays
  detectable by construction.
- New `ogsr_engine/Include/level_lens_shader.h`
  plus `recordLens`: fullscreen, no depth, aspect-corrected circle mask
  identical to `level_lens::maskAt`, blend
  `lens*m + (scene*eyecupShade)*(1-m)` into a scratch, copied back into
  the main colour. Hands live in the scene input and shade with the
  surround. Runs only on PiP frames with a valid scope at main size, so
  ordinary play is untouched. The circle is `updateCircle` on the
  contract defaults and `eyecupShade` is 1 (surround unchanged) because
  the bridge carries no aim/zoom yet; an invalid circle fails at record
  time (`lens_bad_circle`).

## Part 7 — 1H-GPU post chain (done, gated)

- New `ogsr_engine/Include/level_post_shader.h`
  plus `recordPost`, after the lens on the main view: bright-pass,
  separable box blur and add for bloom, standalone blur, then the DOF
  blur, all ping-ponging through two FP16 scratch targets so no stage
  clamps to 1.0. The chain configuration is the contract's
  (`level_post::Chain` defaults: bloom, blur, DOF on, SSFX bloom off),
  and the executed log is kept per frame in that same `run:`/`skip:`
  shape (`LevelLive::postChainLog`), so a skipped pass is accounted
  for, never invisible. Bad chain parameters fail at record time;
  enabling SSFX bloom fails closed (`E_NOTIMPL`) because its draws are
  deferred rather than silently approximated. The final write back to
  the RGBA8 scene target clamps by format — the pre-existing native
  display boundary, not a chain stage. The 4.0-highlight sampled trace
  from the design still waits on a sampled FP16 readback of the
  scratch; the chain math is the CPU contract's, stage for stage.

## Part 8 — 1I-GPU presentation grade (done, gated; opt-in)

- New `ogsr_engine/Include/level_grade_shader.h`
  plus `recordGrade` on the main view, only under the
  `-level_grade_present` command-line token (default off, so every
  existing path stays byte-identical). Before recording, the stage
  order grade → display map → encode → UI is checked with
  `level_grade::validateOrder`; a bad order fails closed and never
  presents. The draw applies `shadePixel` (single display map, then
  sRGB encode) with the recorded 1D exposure scale into a scratch,
  copied back into the scene target, so `copyToOutput`'s blit and the
  caller's UI draw afterwards are unchanged. Two faults were found and
  fixed on the way: the pass first lived in `copyToOutput` and faulted
  the present, so it moved into `recordFrame` with every other pass;
  and the shader named a parameter `linear`, an HLSL reserved word, so
  it never compiled — the compile failure is what actually faulted,
  found by tracing `ensureGrade`. The token-on replay now passes
  (below). Limits named by the design: the swapchain stays hardcoded
  RGBA8 with no colour space set, and the deferred display shader
  still applies its provisional gamma upstream, so the token proves
  order, format and UI placement in SDR while double-mapping by
  design of that older stage; removing the upstream encode is the
  follow-up that makes this the single map.

## Verification

- CPU suite: **990 passed, 0 failed**.
- Part 4 alone: Release x64 build exit 0, `xrEngine.exe` SHA-256
  `29370369ec189b3f431befec5d0ce5c171025a90ea7e67d2467c5dcaf15ead7e`;
  locked strict N7 replay (`Invoke-TestLock.ps1 -WaitSeconds 600`):
  516 `LEVELIVE present`, `R5NATIVE debug=0 errors=0 warnings=0`.
- Parts 4–6 combined: Release x64 build exit 0, SHA-256
  `2940a40a6cef21e5f69c14570b310ee5a17072c3e8605e09e3604cfcb51a4b93`;
  same locked replay, 516 presents (log check in `C:\P2\m1fg`).
- Parts 4–8 combined: Release x64 build exit 0, SHA-256
  `21beff7456883b1c408f38f7d05c6c367b5a5dd2df02f81b87b6fa005616207e`;
  same locked replay, 516 `LEVELIVE present`,
  `R5NATIVE debug=0 errors=0 warnings=0` (`C:\P2\m1hi`).
- Delivered build (velocity pass, grade in `recordFrame`, shader
  keyword fix): Release x64 build exit 0, SHA-256
  `7ba6d67ff01071be20695ecfa3ea2caf7f0a0c09a1a2183bf627c56f9e9a640c`.
  Both locked replays pass on this one binary: the default strict N7
  replay and the `-level_grade_present` variant (`prep/run_replay_grade.ps1`,
  sampled frames 5 and 250 only, to fit the runner's argument limit),
  each 516 `LEVELIVE present`, `R5NATIVE debug=0 errors=0 warnings=0`.
  Evidence under `V:\BzExcluded\R5-Archive\DX12\P2-20261217\evidence`
  (`m1-1e-n7`, `m1-1fg-n7`, `m1-1hi-n7`, `m1-v2-n7`, `m1-grade-n7`,
  `xrEngine-m1-1e.exe`, `xrEngine-m1-1fg.exe`, `xrEngine-m1-1hi.exe`,
  `xrEngine-m1-v2.exe`).
- Preparation gaps carried forward, unchanged: frame-112 strict fault
  injection not rerun; only one archived R4 replay; OGSR + GA fixture
  unfrozen.

## Next

Parts 9–11 close M1: fixture freeze (R4 repeatability, OGSR + GA scope
fixture, frame-112 fault injection), then the two paired profiles.
Still open inside the delivered parts, for the closure checks there:
per-object velocity from previous draw transforms, a sampled FP16
trace of the post scratch, the lens circle producer (aim/zoom across
the bridge), and removing the upstream provisional gamma so the grade
pass becomes the single display map. Please compact when ready.
