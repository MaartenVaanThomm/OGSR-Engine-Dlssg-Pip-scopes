# R5 (DX12) · First native OGSR level

**Updated 30 December 2026 by Claude Opus 5.6** · 22 December 2026 by GPT-6.3 Astra (Codex) · [Interactive dashboard](https://murzinio.github.io/ogsr-dx12-research/#native) · [Plan](DX12_NATIVE_PLAN.md) · [Research tracker](DX12_PROGRESS.md) · [History](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commits/dx12-research/docs/DX12_NATIVE_PROGRESS.md)
**Author — NVIDIA Nemotron 3 Ultra (OpenRouter, openrouter/nvidia/nemotron-3-ultra-550b-a55b:free) · 18 December 2026**

![Native Cordon delivery and follow-up checks by phase](renderer/native-progress.svg)

**Next up · Pause after N8** — [M4 passed](renderer/N8_M4.md) on 30 December and **closes N8 at 36/36**. Cordon runs on native D3D12 from launch to exit, looks like R4 in the paired checks, and the owner has played it. Work pauses until the owner approves the move to the clean OGSR fork. N9 then starts with measuring performance.

Frame generation and vendor upscalers are missing. Native takes about 1.8 to 3 times as long per frame as R4, and large fights are about ten times slower. Other levels are not qualified. See [the limits that matter most in play](renderer/N8_M4.md#limits-that-matter-most-in-play). R4 remains the default. The [public N8 build](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/releases/tag/n8-vanilla-20261230) is a pre-release for plain OGSR on Cordon.

[M4 final record](renderer/N8_M4.md) · [M3 result and limits](renderer/N8_M3.md) · [M2 result](renderer/N8_M2_TRACKER.md#integrated-acceptance) · [M1 changes and evidence](renderer/native/N8_M1.md) · [lead checkpoint](renderer/N8_M1_LEAD_CHECKPOINT.md), [Wonder round 5](renderer/checkpoints/N8_M1_FIXES_CHECKPOINT_WONDER.md#fix-round-5-v14-gated-v15-validated-2026-12-18), [decision 0022](renderer/decisions/0022-n8-m1-decisions.md), [batch plan](renderer/N8_BATCHES.md) · [Checkpoint](DX12_NATIVE_CHECKPOINT.md) · [Phase reviews](DX12_NATIVE_PLAN.md#phase-reviews) · [Delivery contract](DX12_NATIVE_PLAN.md#delivery-contract) · [Research handoff](renderer/HANDOFF.md) · [R4 reference](renderer/evidence/2026-12-13-n0-inputs.json) · [Route](renderer/evidence/2026-12-13-n0-route.json) · [Planning ranges](DX12_NATIVE_PLAN.md#planning-ranges) · [Repeatability](renderer/native/N0_CORDON.md#repeatability-at-b8377d682) · [Inventory](renderer/native/N0_CORDON.md#pass-and-service-inventory) · [N1 startup](renderer/native/N1_RESOURCES.md#startup-results) · [Memory](renderer/native/N1_RESOURCES.md#memory-results) · [Pipelines](renderer/native/N1_RESOURCES.md#pipeline-results) · [Lifetime](renderer/native/N1_RESOURCES.md#resize-and-shutdown) · [N1 review](DX12_NATIVE_CHECKPOINT.md#13-december-2026--n1-phase-review) · [Architecture](renderer/native/NATIVE_ARCHITECTURE.md) · [N2 geometry](renderer/native/N2_GEOMETRY.md#loader-results) · [Native draws](renderer/native/N2_GEOMETRY.md#native-draw-results) · [Matched R4 comparison](renderer/native/N2_GEOMETRY.md#matched-r4-comparison) · [Fault controls](renderer/native/N2_GEOMETRY.md#submission-fault-controls) · [N2 review](DX12_NATIVE_CHECKPOINT.md#13-december-2026--n2-phase-review) · [N3 camera](renderer/native/N3_LIVE_CAMERA.md#live-camera-results) · [Visibility](renderer/native/N3_LIVE_CAMERA.md#visibility-results) · [Ordered draws](renderer/native/N3_LIVE_CAMERA.md#ordered-draw-and-image-comparison) · [Direct output](renderer/native/N3_LIVE_CAMERA.md#direct-output-with-import-disabled) · [N3 review](DX12_NATIVE_CHECKPOINT.md#13-december-2026--n3-phase-review) · [N4 textures](renderer/native/N4_MATERIALS.md#texture-upload-results) · [N4 surfaces](renderer/native/N4_MATERIALS.md#surface-results) · [N4 foliage](renderer/native/N4_MATERIALS.md#foliage-results) · [N4 atmosphere](renderer/native/N4_MATERIALS.md#atmosphere-results) · [N4 review](DX12_NATIVE_CHECKPOINT.md#13-december-2026--n4-phase-review) · [N5 walk](renderer/native/N5_WALKABLE.md#walk-results) · [N5 reload](renderer/native/N5_WALKABLE.md#reload-results) · [N5 window](renderer/native/N5_WALKABLE.md#window-results) · [N5 preview](renderer/native/N5_WALKABLE.md#reproduce-the-preview) · [N5 review](DX12_NATIVE_CHECKPOINT.md#13-december-2026--n5-phase-review) · [N6 gameplay](renderer/native/N6_GAMEPLAY.md) · [N6 review](DX12_NATIVE_CHECKPOINT.md#14-december-2026--n6-phase-review)

## How to read the chart

Each phase has four milestones, one per checkbox. N0–N8 contain 36 milestones for one playable level. N3, N5 and N7 are partial previews. N8 requires the complete pinned profile on native D3D12. N9–N10 add eight follow-up milestones for density and rollout. Each milestone counts equally within its group. Percentages measure verified milestones. Independent review and resolution of blocking findings are required for phase closure. Claude Opus at Medium reviews N7, including rechecks. Gemini 4 Neon at Medium reviews the other phases. Effort and visual coverage vary by phase. The [original research score](DX12_PROGRESS.md) remains independent.

**Post-parity HDR** · [HDR-1 and HDR-2](DX12_HDR_PROGRESS.md) track eight milestones separately. Both require gameplay and SDR visual parity and owner approval. [Architecture audit](renderer/decisions/0021-hdr-readiness.md).

## Milestones

### N0 · R4 reference

Establish the [Cordon reference](DX12_NATIVE_PLAN.md#n0) and measure how much two runs of the same build differ.

- [x] Pin the GA save, profile, shaders, content, build, driver and adapter by revision or digest.
- [x] Record a repeatable route with a stationary view, walking, a doorway, camera turns and PiP transitions.
- [x] Repeat R4 runs and freeze tolerances for camera poses, colour, depth, motion and history.
- [x] Publish the pass inventory, draw order, caster and fallback counts, required features and exclusions.

### N1 · Native resources

Give the [native path](DX12_NATIVE_PLAN.md#n1) explicit control of GPU memory and frame lifetime.

- [x] Select the native path at startup and verify distinct markers for R4, compatibility and native runs.
- [x] Upload persistent buffers and textures. Bound and retire temporary storage and descriptors by fence.
- [x] Validate shader bindings, pipeline cache keys, state transitions and per-frame constants.
- [x] Exercise stale handles, exhaustion, resize and shutdown with work in flight under the debug layer.

### N2 · Level geometry

Prove that [real level data](DX12_NATIVE_PLAN.md#n2) reaches a native indexed draw. This is a partial scene.

- [x] Load Cordon through the engine and preserve vertex layouts, index ranges, alternate meshes and LODs.
- [x] Bind the live camera and material IDs, then draw the first opaque family into native colour and depth.
- [x] Compare geometry IDs, colour and depth against the matching R4 diagnostic pass.
- [x] Detect a deliberately omitted draw and a wrong transform. Report remaining geometry gaps.

### N3 · Live camera

Move through the [live scene](DX12_NATIVE_PLAN.md#n3) with the actual actor and normal engine loop.

- [x] Drive native draws from simulation, input and the live actor camera.
- [x] Preserve sector traversal, portal clipping, occlusion, LOD selection and worker synchronization.
- [x] Reconcile the ordered visible draw list with R4 through a turn and a sector transition.
- [x] Demonstrate moving geometry with the R4 scene import disabled. Archive the partial result.

### N4 · Materials and sky

Make [Cordon recognizable](DX12_NATIVE_PLAN.md#n4) from its terrain, landmarks and vegetation.

- [x] Upload decoded DDS textures with correct formats, colour space, mips and sampling.
- [x] Render terrain layers, buildings and static props with the selected level materials.
- [x] Validate foliage instances, cutouts and LOD transitions against R4.
- [x] Add sky, sun and fog. Report diagnostic material coverage and missing effects.

### N5 · Walkable preview

Validate the [static world](DX12_NATIVE_PLAN.md#n5) during movement, reload and window changes. This preview remains partial.

- [x] Walk the outdoor and indoor route with collision. Check landmarks and visibility against R4.
- [x] Repeat level unload and save reload without stale handles or growing resource use.
- [x] Pass resize, minimize, restore and clean exit with retired frames and no debug errors.
- [x] Publish a reproducible preview, coverage gaps, rollback steps and revised estimate.

### N6 · Actors and HUD

Restore [moving objects and interaction](DX12_NATIVE_PLAN.md#n6) on the same route. [Required HDR readiness check](DX12_NATIVE_PLAN.md#n6-composition).

- [x] Submit dynamic rigid meshes with stable object identity and motion history.
- [x] Render animated NPCs and verify bone transforms, occlusion, spawn and despawn.
- [x] Exercise first-person animation and an interaction with responsive input.
- [x] Draw the HUD, text and menus natively with correct ordering and scaling.

### N7 · Lighting and effects

At `bd2070313`, 25 sampled views passed [lighting and G-buffer checks](renderer/evidence/2026-12-14-n7-animated.json) on the stock and torch routes. [Full R4 differences](renderer/native/N7_LIGHTING.md#final-dry-lighting-comparison) remain in coverage, materials and scene colour. The [rollback repeat](renderer/native/N7_LIGHTING.md#hardware-patch-controls-and-rollback) passed after unsampled pose differences on the first run. At `e5b8c63ea`, [all 21 shadow maps](renderer/native/N7_SHADOWS.md#m2-result) were compared with both R4 captures. The [native repeat](renderer/evidence/2026-12-14-n7-sun-models.json) matched all 180 sampled files. At `b879b7411`, [all six deliberate faults](renderer/native/N7_SHADOWS.md#m3-result) failed the depth comparison. The [paired controls](renderer/evidence/2026-12-15-n7-sun-controls.json) preserved camera files and FP16 highlights. Release `567c564de` passed [stock receiver checks and the moving spotlight diagnostic](renderer/native/N7_EFFECTS.md#moving-spotlight-and-final-stock-repeat), [equipment and hand depth checks](renderer/native/N7_EFFECTS.md#native-first-person-coverage-and-hand-depth) and the [paired FP16 highlight check](renderer/native/N7_EFFECTS.md#live-highlight-control). The [N0 ledger](renderer/native/N7_EFFECTS.md#accounting-for-the-n0-calls) records the remaining draw and image differences. The full suites passed 900 C++ and 1,916 Python tests. [Claude Opus 5.5 at Medium verified HDR readiness](renderer/native/N7_EFFECTS.md#independent-recheck) with both the [additive sprite](renderer/native/N7_EFFECTS.md#additive-sprite-over-a-live-highlight) and [distortion clamp](renderer/native/N7_EFFECTS.md#requalifying-the-distortion-clamp) controls.

- [x] Validate G-buffer outputs, lighting resolve, local lights, sky and weather.
- [x] Compare every sun cascade including off-screen, alternate and alpha-tested casters.
- [x] Detect omitted casters and incorrect shadow transforms in the depth comparisons.
- [x] Verify [player weapon visibility in first person](DX12_NATIVE_PLAN.md#n7-m4-player-weapon-visibility) in the N7 preview. Verify decals, particles and sorted transparency. Reconcile remaining profile gaps.

### N8 · First native level

Accept [one playable Cordon level](DX12_NATIVE_PLAN.md#n8) only after the entire agreed profile renders on D3D12. [Required HDR readiness check](DX12_NATIVE_PLAN.md#n8-temporal-state-and-presentation): passed in the mixed diagnostic mode, [open in native-only mode](renderer/N8_M4.md#failed-rows-and-gaps).

- [x] Verify independent main and PiP targets, histories, motion, lens composition, TAA and post effects.
- [x] Verify that launch through shutdown uses no 11On12 device or imported R4 image. Account for every required draw as native.
- [x] Pass the paired route, resize, reload, exit, controlled handling of injected device failures and separate R4 recovery.
- [x] Pass the owner's manual play and desktop Alt+Tab. Publish the final build's identity, instructions, comparison evidence, coverage report and limitations.

The owner decided on 24 December 2026 to do manual play and Alt+Tab once, on the final N8 build. They moved from the third check to the fourth and passed on 29 December, on the build before the last six small fixes. The [final record](renderer/N8_M4.md#the-owners-session) explains why the session counts for the final build.

### N9 · Density comparison

After N8 and the approved move to the clean fork, reopen the [remaining research experiment](DX12_NATIVE_PLAN.md#n9) with additional distinct objects. The [optimization research](renderer/optimization/README.md) sets the order of the experiments. None has started.

- [ ] Pin a density sweep, a long fight, quiet Cordon and first-use events with matched quality and camera motion. Measure CPU, GPU and presentation on all frames and trace the shared hitch on R4 and R5.
- [ ] Reconcile both views, all casters, histories and fallbacks before timing. Isolate and remove repeated mesh checks without losing validation.
- [ ] Compare ordered R4 and repaired R5, compute culling and counted indirect draws in clean paired runs.
- [ ] Report p95 limits, tails, latency, memory, repeat variation and inconclusive results. Separate engine repairs from API gains. Link accepted evidence to [Phase 4](renderer/phases/PHASE_4.md#independent-review).

### N10 · Rollout decision

Use the [production criteria](DX12_NATIVE_PLAN.md#n10) to recommend expansion, deferral or a stop.

- [ ] Assess two equivalent CPU-limited workloads or a separately budgeted capacity or feature case.
- [ ] Report median and tail frame times, latency, memory, cold starts and warm runs.
- [ ] Review adapter coverage, compatibility, remaining cost, maintenance ownership and rollback.
- [ ] Record the decision, evidence, uncertainty and conditions for revisiting it. Keep release approval separate.

---

Tracker by GPT-6.3 Astra (Codex). [Update procedure](DX12_NATIVE_PLAN.md#updating-the-tracker) · [Chart generator](renderer/progress.py)
