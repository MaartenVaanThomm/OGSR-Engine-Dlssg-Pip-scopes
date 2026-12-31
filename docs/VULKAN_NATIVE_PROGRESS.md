# Native Vulkan · Cordon

**Author — GPT-6.3 Astra (Codex)**, N7 status by Claude Opus 5.6 (Claude Code) · **Updated 31 December 2026**

[Download the N7 Vulkan preview for Windows x64](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/releases/tag/vulkan-n7-vanilla-20261231) · [Interactive dashboard](https://murzinio.github.io/ogsr-vulkan-research/#native) · [Level plan](VULKAN_REAL_LEVELS_PLAN.md) · [Research tracker](VULKAN_PROGRESS.md) · [History](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commits/vulkan-native/docs/VULKAN_NATIVE_PROGRESS.md)

![Native Vulkan Cordon delivery and follow-up checks by phase](renderer/vulkan/native-progress.svg)

**Next up · Paused after N7** — 32 of 36 Cordon checks complete. The owner accepted a quick Vulkan playtest after we fixed the Options crash and clipped window. All 24 selected frames repeated exactly on dry vanilla Cordon. Two firing frames still fail on the weapon against R4 as shipped. Only those weapon pixels used corrected R4 shadows. Water was absent. Rain, scope lenses, some post-effects, F12 pictures and save thumbnails remain missing. [Results and limits](renderer/vulkan/N7_BATCHES.md#cordon-results-on-31-december-2026). R4 remains the default. N8 awaits owner approval.

[Gemini 4 Neon Medium accepted N3](renderer/vulkan/N3.md#independent-phase-review). The live actor crossed portal 39. All 1,901 ordered static diagnostic frames and ten sampled captures matched R4. [N4.1](renderer/vulkan/N4.md#verified-texture-sampling) verified texture uploads and sampling. [N4.2](renderer/vulkan/N4.md#verified-static-surfaces) matched ten unlit static captures. [N4.3](renderer/vulkan/N4.md#verified-foliage) matched all ten foliage captures. [N4.4](renderer/vulkan/N4.md#verified-atmosphere) matched the reduced R4 sky and lighting. [Gemini 4 Neon Medium accepted N4](renderer/vulkan/N4.md#independent-phase-review). [N5.1](renderer/vulkan/N5.md#player-and-collision) verified foreground controls and matched all 15 wall-route captures. [N5.2](renderer/vulkan/N5.md#retirement-at-each-disconnect) verified retirement across three save starts. [N5.3](renderer/vulkan/N5.md#observed-resize-and-restore) resumed two visible runs on their suspension frames. [N5.4](renderer/vulkan/N5.md#walkable-preview-revision) reproduced the final wall pair. [Gemini 4 Neon Medium accepted N5](renderer/vulkan/N5.md#independent-phase-review). Twenty-two material bindings remain unsupported. PiP remains open. R4 stays the default.

[Native handoff](VULKAN_NATIVE_HANDOFF.md) · [Checkpoints](VULKAN_NATIVE_CHECKPOINT.md) · [Phase reviews](VULKAN_REAL_LEVELS_PLAN.md#milestones-and-phase-reviews) · [Acceptance criteria](VULKAN_REAL_LEVELS_PLAN.md#what-counts-as-success) · [Research handoff](VULKAN_HANDOFF.md) · [Escape pass inventory](renderer/vulkan/SCENE.md) · [Known gaps](renderer/vulkan/AUDIT.md)

## How to read the chart

N0–N8 contain 36 checks for one playable level. N3, N5 and N7 are previews. N8 requires the complete agreed Cordon profile, including PiP. N9–N10 add eight checks for another level and performance. Each check has equal weight within its group. The [research score](VULKAN_PROGRESS.md) changes independently under the [evidence rules](VULKAN_REAL_LEVELS_PLAN.md#research-evidence).

A phase contains four milestones. Checkpoint and push every verified milestone. Close each phase after independent Neon Medium review, then checkpoint, push and pause for compaction. [Operating rules](VULKAN_REAL_LEVELS_PLAN.md#operating-rules)

**Post-parity HDR** · [HDR-1 and HDR-2](VULKAN_HDR_PROGRESS.md) track eight milestones separately. Both require gameplay and SDR visual parity and owner approval.

## Milestones

### N0 · R4 reference

Established the [Cordon reference](VULKAN_REAL_LEVELS_PLAN.md#what-counts-as-success) on a disposable copy of GA. [Accepted phase review](renderer/vulkan/N0.md#independent-phase-review)

- [x] Pin the save, game content, engine build, shader set, adapter and driver by revision or digest. [Inputs and smoke runs](renderer/vulkan/n0-inputs.json)
- [x] Define a single-view preview profile and a full delivery profile. Record the required passes and exclusions for each. [Profiles and exclusions](renderer/vulkan/N0.md#profiles)
- [x] Record stationary, walking, doorway, turn and PiP transitions with camera matrices and actor poses. [Route samples and rejected pairs](renderer/vulkan/N0.md#route-and-visibility-evidence)
- [x] Repeat each R4 control and freeze comparison limits for colour, depth, motion and visibility before testing Vulkan. [Holdouts, exclusions and failed controls](renderer/vulkan/N0.md#holdout-results)

### N1 · Level data

Separate [level decoding](VULKAN_REAL_LEVELS_PLAN.md#1-capture-the-cpu-inputs-before-r4-creates-resources) from GPU upload. [Accepted phase review](renderer/vulkan/N1.md#independent-phase-review)

- [x] Read packed Cordon assets through the engine filesystem without creating a graphics device. [Two loads and rejection control](renderer/vulkan/n1-inputs.json)
- [x] Reconcile vertex formats, index ranges, alternate meshes and progressive LODs with R4. [Geometry and selection checks](renderer/vulkan/n1-geometry.json)
- [x] Match material lists, visual hierarchies, sector roots and portal links across repeated loads. [Two-map graph evidence](renderer/vulkan/n1-graphs.json)
- [x] Reject invalid ranges and broken references in CPU tests. Confirm that R4 still reproduces its control. [Regression evidence](renderer/vulkan/n1-regression.json)

### N2 · Native startup

Run the [ordinary game startup](VULKAN_REAL_LEVELS_PLAN.md#2-bring-vulkan-through-normal-startup) with Vulkan owning the engine window.

- [x] Select the Vulkan renderer before device creation. Keep R4 as the default and report startup failures explicitly. [Device selection](renderer/vulkan/n2-startup.json)
- [x] Present the loading screen, text and UI through Vulkan and reach the normal level load callback. [Loading UI and save](renderer/vulkan/n2-loading.json)
- [x] Validate shader bindings, persistent buffers, per-frame descriptors and uploads with overlapping submissions. [Bindings and slot reuse](renderer/vulkan/n2-submissions.json)
- [x] Test stale handles, early reuse, resize, shutdown and relaunch with Vulkan validation enabled. [Cancellation and resource lifetime](renderer/vulkan/n2-lifetime.json)

### N3 · Live geometry

Draw [real Cordon geometry](VULKAN_REAL_LEVELS_PLAN.md#3-draw-escape-from-the-live-level-stream) under the live actor camera. Diagnostic colours are acceptable here.

- [x] Upload terrain and buildings from the live level stream and draw indexed meshes into Vulkan colour and depth. [Live outdoor geometry](renderer/vulkan/n3-static.json)
- [x] Compare visual IDs, coverage and depth against R4 at outdoor, doorway and indoor poses. [Three fixed camera pairs](renderer/vulkan/n3-poses.json)
- [x] Detect a deliberately missing draw and an incorrect base vertex or transform. [Live fault controls](renderer/vulkan/n3-faults.json)
- [x] Move with normal input and simulation. Match portal traversal, visible geometry and LODs through a sector change. [Live portal and reload checks](renderer/vulkan/n3-live.json)

### N4 · Materials and sky

Restore [recognizable landmarks](VULKAN_REAL_LEVELS_PLAN.md#3-draw-escape-from-the-live-level-stream) from the installed game assets. [Accepted phase review](renderer/vulkan/N4.md#independent-phase-review)

- [x] Decode DDS formats, mip chains and colour spaces and verify texture sampling. [398 images and 12 GPU samples](renderer/vulkan/N4.md#verified-texture-sampling)
- [x] Apply terrain layers, building materials and static prop textures with the correct shader permutations. [Paired static evidence](renderer/vulkan/N4.md#verified-static-surfaces)
- [x] Check instanced foliage, alpha cutouts and LOD transitions against the R4 route. [Tree receipts, controls and images](renderer/vulkan/n4-foliage.json)
- [x] Render the sky, fog and basic lighting. List every missing material and its affected draws. [Sky and lighting](renderer/vulkan/n4-atmosphere.json) · [Material inventory](renderer/vulkan/n4-material-gaps.json)

### N5 · Walkable preview

Exercise the [single-view preview](VULKAN_REAL_LEVELS_PLAN.md#4-finish-the-playable-loop) with the actual player and world.

- [x] Load the save, walk with collision and enter a building. Check the same landmarks and occlusion as R4. [Movement, collision and all 75 files](renderer/vulkan/n5-walk.json)
- [x] Reload the level repeatedly and verify that retired resources and descriptors are released. [Save cycles and Vulkan trace](renderer/vulkan/n5-reload.json)
- [x] Pass resize, minimize, restore and exit without validation errors or unexplained stalls. [Two live window runs](renderer/vulkan/n5-window.json)
- [x] Publish the preview revision, reproduction steps, known gaps and revised estimate. [Walkable build](renderer/vulkan/N5.md#walkable-preview-revision) · [Final regression](renderer/vulkan/n5-preview.json) · [Estimate](renderer/vulkan/N5.md#revised-delivery-estimate)

### N6 · Actors and HUD

Restore [live interaction](VULKAN_REAL_LEVELS_PLAN.md#4-finish-the-playable-loop) and game-facing model services. [Required HDR readiness check](VULKAN_REAL_LEVELS_PLAN.md#n6-composition).

- [x] [Render dynamic rigid meshes with stable object IDs and per-object motion history.](renderer/vulkan/N6.md#verified-rigid-draws)
- [x] [Verify skeleton poses, skinning, attachments, spawn and despawn on moving NPCs.](renderer/vulkan/N6.md#verified-actor-lifetimes)
- [x] [Check first-person animation, object interaction, inventory, HUD and pause menus.](renderer/vulkan/N6.md#verified-gameplay-ui)
- [x] [Save to a fresh slot with a thumbnail and reload it. Confirm the world state and player position.](renderer/vulkan/N6.md#verified-fresh-save-and-reload)

### N7 · Lighting and effects

Rebuild the [remaining world passes](VULKAN_REAL_LEVELS_PLAN.md#after-the-first-playable-build) with live Vulkan resources. [Required HDR readiness check](VULKAN_REAL_LEVELS_PLAN.md#n7-lighting).

- [x] [Compare G-buffer attachments, lighting resolve, local lights, sky and weather with the agreed reference.](renderer/vulkan/N7.md#full-dry-cordon-comparison)
- [x] Verify all sun cascades, including off-camera and alpha-tested casters. Detect an omitted caster. [Live comparison, removed casters and limits](renderer/vulkan/N7_M2.md)
- [x] Exercise decals, particles, sorted transparency and post-processing on the route. [Six views, planted faults and limits](renderer/vulkan/N7_M3.md)
- [x] [Verify first-person weapon visibility](VULKAN_REAL_LEVELS_PLAN.md#n7-m4-player-weapon-visibility) and list remaining gaps. [N7 closed after a quick owner playtest](renderer/vulkan/N7_BATCHES.md#cordon-results-on-31-december-2026).

### N8 · First native level

Accept [playable Cordon](VULKAN_REAL_LEVELS_PLAN.md#what-counts-as-success) only after the complete delivery profile passes. [Required HDR readiness check](VULKAN_REAL_LEVELS_PLAN.md#n8-temporal-state-and-presentation).

- [ ] Prove independent main and PiP histories on moving frames. Check motion, lens coverage and temporal effects.
- [ ] Verify Vulkan ownership from loading through shutdown with no D3D rendering device, imported R4 images or replay inputs.
- [ ] Pass paired routes, manual play, real application switching, resize, save reload, clean exit and separate R4 recovery.
- [ ] Publish the build identity, launch instructions, pass inventory, comparisons and supported configuration.

### N9 · Second level

Test [travel between maps](VULKAN_REAL_LEVELS_PLAN.md#what-counts-as-success) with different visibility and lighting demands.

- [ ] Select a contrasting installed map and pin a compatible save and R4 control.
- [ ] Verify geometry, lights, actors and UI on the second map against its own reference.
- [ ] Travel from Cordon to the second map and back in one process. Check simulation and camera state.
- [ ] Repeat three return trips and account for live handles, retained bytes and outstanding GPU work after each unload.

### N10 · Performance review

After migration and N8, use the shared CPU repairs tested first on DX12. All savings are hypotheses. Exclude the three failed walks from timing claims. Test each reversible change in at least three alternating pairs. Require gains above repeat variation and separate picture and validation passes.

- [ ] Add Vulkan GPU timers. Use passing Cordon routes for quiet play, different object and light densities, a 25-minute fight and first visits versus returns. Separate cold model and texture loads. Log live allocations against the driver limit.
- [ ] Measure up to eight mesh checks. Try reusing the checked frame plan, discarding it on any change or skipped frame. Then check each mesh once. Measure verification of new images separately.
- [ ] Compare direct draws, CPU lists, GPU culling and GPU counts in that order. Test one whole-layer lamp shadow clear. Compare full-size image reuse with dropping a copy as alternatives. Never add their savings.
- [ ] Repeat the routes against R4 and DX12 at equal workload. Report medians, tails, input delay, memory, hitches and uncertainty. Separate shared repairs from API gains. Check a second adapter, drivers, FIFO restore and rollout cost.

---

[Update procedure](VULKAN_REAL_LEVELS_PLAN.md#updating-the-tracker) · [Chart generator](renderer/progress.py)
