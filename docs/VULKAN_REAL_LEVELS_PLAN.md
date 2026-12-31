# Native Vulkan gameplay on real OGSR levels

**Author — GPT-6.3 Astra (Codex, high reasoning)** · 13 December 2026

[Cordon dashboard](https://murzinio.github.io/ogsr-vulkan-research/#native) · [Native checklist](VULKAN_NATIVE_PROGRESS.md) · [Research dashboard](https://murzinio.github.io/ogsr-vulkan-research/#research)

[Start here](VULKAN_NATIVE_HANDOFF.md) · [Native checkpoints](VULKAN_NATIVE_CHECKPOINT.md) · [Agent prompt](VULKAN_NATIVE_PROMPT.md)

**Start condition — reviewed DX12 N3.** Resume from the latest native checkpoint. This is the delivery plan for `vulkan-native`. The [previous handoff](VULKAN_HANDOFF.md) at `3508937b6` and [Phase 5 decision](renderer/vulkan/AUDIT.md) remain the research record. Cordon delivery establishes whether the game works on Vulkan. Any performance or release decision requires separate evidence.

## What counts as success

### Test configurations

**Owner policy · 15 December 2026 · GPT-6.3 Astra (Codex).** Use the OGSR PiP Scopes fork alone for all ordinary game tests, including non-scope regression and performance runs. Reserve OGSR + GA for scope and PiP tests. Keep profiles and saves separate. Capture a matching R4 control for each configuration. Preserve earlier GA results under their original labels. See the [setup notes](VULKAN_NATIVE_HANDOFF.md#local-setup-and-limits).

**First playable build.** Start the normal engine on the standalone OGSR PiP Scopes fork, load a copy of its own Cordon save into `l01_escape`, walk with collision, see animated objects and the HUD, interact with an object, pause, save to a new slot and reload. The camera must follow live player input. Vulkan owns all displayed passes from loading screen to present. No engine D3D graphics device, DXGI swapchain, translated D3D calls, imported frames or capture files are required.

**First native level (N8).** The single-view build is an intermediate preview. For Cordon delivery, restore the full agreed route with PiP, independent history, temporal effects and the passes identified in N0. Verify every required pass on live game data. Agree on the AA mode in advance and keep the original DLAA research run separate if it differs.

**Second level (N9).** Repeat on a second installed map with substantially different visibility and lighting. Prefer an underground interior. Travel out and back in one process, then quit cleanly. Check which saves are available in the active configuration. Discover the second map through the game filesystem and obtain the second save through normal play or an existing compatible fixture. Do not assume a map name or fabricate game state.

Start with a separately named, single-view profile at native resolution, with temporal AA, PiP, vendor upscaling and frame generation disabled. Record an R4 control under those same settings. Keep the original [scoped Escape workload](renderer/vulkan/SCENE.md) unchanged for later parity checks. R4 stays the default.

## DX12 reuse and start condition

While DX12 is working through N3, leave Vulkan implementation paused unless the owner explicitly changes the sequence. Check the [DX12 checkpoint](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/dx12-native-level/docs/DX12_NATIVE_CHECKPOINT.md) on the pushed branch. Look for an accepted N3 phase review and a tested revision with live actor movement, ordered geometry and a sector crossing. A tracker count alone cannot show this. If the evidence is missing, report the exact dependency and stop. No background polling is required.

Once ready, pin the reviewed DX12 SHA. Compare it with the original DX12 native base `20bf821d9` and the current Vulkan branch. Follow the [shared engine agreement](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/dx12-native-level/docs/DX12_NATIVE_PLAN.md#shared-engine-work). Inspect the prerequisites and tests of each candidate. Start with N0 fixtures and tools, then take scene code when its Vulkan phase starts. Prefer isolated commits with `git cherry-pick -x` on a clean Vulkan checkout. For mixed commits, port only the portable changes and record the source SHA, adaptations and author credits. Preserve existing commit trailers. Leave the DX12 checkout untouched.

| Vulkan phase | Candidate DX12 work | Evidence required here |
| --- | --- | --- |
| N0 · R4 reference | N0 input hashes, clock, replay, portal fixture, route and attachment validators | Match the private install and reproduce the controls on this branch. Explain any drift before freezing tolerances. |
| N1 · Level data | N2 CPU geometry, visual identities, material records, LODs and loader tests | Decode packed assets without a graphics device. Reconcile ranges and hierarchy and exercise corrupt inputs. |
| N2 · Native startup | N1 service inventory and renderer selection boundaries | Own the HWND, loading UI, uploads, descriptors and retirement through Vulkan. Exercise failure and default R4 startup. |
| N3 · Live geometry | N2–N3 CPU traversal and ordered per-view records | Compare IDs and depth across portal 39 using the live actor. Catch missing and mis-transformed draws. |
| N4 · Materials and sky | N4 decoded DDS data and material metadata as available | Validate Vulkan formats, reflected SPIR-V bindings, terrain layers, foliage, cutouts, sky and fog. |
| N5 · Walkable preview | Route and lifetime checks | Walk outdoors and indoors with collision. Survive reload, resize, minimize and restore. Publish remaining gaps. |
| N6 · Actors and HUD | CPU poses, object generations, animation, interaction and UI data | Draw actors, first-person geometry and menus. Check interaction, spawn, despawn and a new save slot. |
| N7 · Lighting and effects | Pass descriptions, caster lists and comparison tools | Check Vulkan attachments and independent shadow casters, transparency, particles and weather. |
| N8 · First native level | Camera history rules and end-to-end route | Play Cordon with PiP and the full agreed profile. Verify live Vulkan ownership through shutdown and separate R4 recovery. |
| N9 · Second level | Shared test harness only | Complete three return trips on a contrasting map and account for retained resources. |
| N10 · Performance review | Matched timing tools and equivalent controls | Compare real gameplay and record remaining risks, uncertainty and rollout recommendation. |

The two trackers number N1 and N2 differently. Match work by behavior. Keep the CPU record explicit about frame, view, pass, object generation, mesh and material IDs, index range, base vertex, LOD, transforms and order. The backend owns handles, descriptor layouts, shader compilation, barriers, queues and presentation. Exclude D3D11On12, DXGI presentation and D3D12-specific allocator or binding code. No blanket branch merge. A shared test passing on DX12 earns no Vulkan credit.

## N10 · Vulkan performance review

GPT-6.3 Astra (Codex) · 31 December 2026

After migration and N8, use the shared CPU repairs tested first on DX12. All savings are hypotheses. Exclude the three failed walks from timing claims. Test each reversible change in at least three alternating pairs. Require gains above repeat variation and separate picture and validation passes. Keep the two CPU-limited routes and a GPU-heavy control. Pin the save, time of day, build, settings and route. Match visible draws, casters and histories.

1. Add Vulkan GPU timers. Use passing Cordon routes for quiet play, different object and light densities, a 25-minute fight and first visits versus returns. Separate cold model and texture loads. Log live allocations against the driver limit.
2. Measure up to eight mesh checks. Try reusing the checked frame plan, discarding it on any change or skipped frame. Then check each mesh once. Measure verification of new images separately.
3. Compare direct draws, CPU lists, GPU culling and GPU counts in that order. Test one whole-layer lamp shadow clear. Compare full-size image reuse with dropping a copy as alternatives. Never add their savings.
4. Repeat the routes against R4 and DX12 at equal workload. Report medians, tails, input delay, memory, hitches and uncertainty. Separate shared repairs from API gains. Check a second adapter, drivers, FIFO restore and rollout cost.

Start the draw experiments with solid casters in the far sun shadow. Check reuse of stationary lamp shadows only after measuring caster stability. Report unsuccessful experiments and owner feedback as well as improvements.

## Operating rules

### T3 test mutex

The coordinator, workers and reviewers must read `$HOME/.t3/projects/t3-setup/test-lock/README.md` before testing. Use PowerShell 7 and the shared wrapper for **every** game, GPU, WARP, benchmark and window-focus test. Give each separate launch its own acquisition. The following is a template for a synchronous native executable that has no lock of its own. Set `$runner` and `$runnerArgs` for the actual test and extend the process guard for its tools.

```powershell
$mutex = "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1"
& $mutex -Owner 'OGSR Vulkan / N0 Cordon control' -WaitSeconds 600 -Run {
    $names = 'xrEngine*','nativevk_*','visibility_vk','vkwsi_test','frozen11','frozen12','PresentMon','RenderDocCmd'
    if (Get-Process -Name $names -ErrorAction SilentlyContinue) { throw 'Existing game or capture process' }
    # The runner owns staging, waits for children and restores files in finally, including on failure.
    & $runner @runnerArgs
    if ($LASTEXITCODE -ne 0) { throw "Runner failed ($LASTEXITCODE)" }
}
```

Only the `-Run` block grants ownership. Check for active processes inside it. Respect a manual reservation or timeout. Never bypass or nest the lock. The [interactive yard](../tools/vulkan_research/Start-VulkanYard.ps1#L11) and [diagnostic yard](../tools/vulkan_research/run_yard.ps1#L19) already acquire it. Run them directly. Check launcher exit codes, wait for the game, GPU jobs and capture processes, then finish cleanup before returning. Release immediately between runs. Keep builds, CPU tests, input preparation, analysis, readiness waits, retry delays, reviews and reporting outside. Never use an unfiltered GPU test suite as a CPU check.

### Milestones and phase reviews

A **major phase** is one of N0 through N10. A **minor milestone** is one of the four checkboxes in that phase, numbered in checklist order (for example N2.3). N0–N8 deliver Cordon. N9–N10 are separate follow-ups. Apply the same rules to every phase undertaken.

1. **Every milestone, including the fourth.** Verify the result and negative controls. Append a [native checkpoint](VULKAN_NATIVE_CHECKPOINT.md), update the checklist, and [commit, push and verify](#updating-the-tracker) the changes and evidence. Continue without asking for compaction. After the fourth milestone mark the phase as awaiting review and proceed directly to review. A failed check stays open.
2. **Every major phase, starting with N0.** Request a fresh independent T3 review by **Gemini 4 Neon Medium** (`gemini-4-neon`, `thought_level=medium`). Follow the machine routing and availability instructions. Supply the phase criteria, base and tested SHAs, integrated diff, commands, evidence, negative controls, exclusions and known issues. Ask Neon to challenge completeness, regressions, API independence, test validity and any overclaim. Require findings with severity and supporting evidence. Review the phase as a whole. Individual milestones need no separate Neon review. **N7 exception, owner decision of 23 December 2026:** GPT-6.3 Astra Medium reviews N7 instead, under the [N7 batch plan](renderer/vulkan/N7_PLAN.md#team). (Claude Opus 5.6)
3. **Resolve findings.** Reopen unsupported checks, fix blockers, rerun affected tests, commit and push corrections and request a fresh Neon Medium recheck. Record findings, dispositions, residual limits and the final reviewed SHA. If Neon is unavailable or limited, checkpoint the blocker, keep the phase open and ask the owner before changing models. Never substitute a self-review.
4. **After acceptance.** Append a separate phase checkpoint with the review verdict and precise restart instructions. Update the tracker, commit, push and verify again. Summarize completed work, revisions, checks, decisions, risks and next step in the thread. Explicitly ask the owner to compact and **pause**. Resume from the saved checkpoint after compaction. Never begin the next major phase in the same context.

### HDR readiness at phase review

Include the applicable check below in the independent review brief. Record the reviewer's pass or fail verdict, tested revision, reproducer, evidence and negative control in the phase checkpoint. Missing evidence, a failed check or an undetected negative control blocks phase closure until corrected and independently rechecked. Use the existing SDR profile and frozen tolerances. These checks add no scored milestones, HDR display requirement or credit toward HDR-1 or HDR-2.

#### N6 composition

Trace a representative gameplay frame and menu through the draw list and shaders. Identify scene colour before UI, the HUD and text order, alpha convention, masks and reticles. Show that colour decoding leaves non-colour data intact and that overlays can be composed independently of scene exposure. A pass boundary or identifiable shader stage suffices. Verify that the comparison catches a reordered overlay or incorrect alpha handling.

#### N7 lighting

Trace a known highlight above 1.0 in linear Rec.709/D65 scene units through lighting, bloom input and transparent composition up to display mapping. Record target formats, any pre-exposure scale and expected versus observed values at each boundary. Use FP16 where required or demonstrate equivalent range and precision. Show that scene precision is independent of the SDR swap chain. A deliberately clamped intermediate must fail the comparison even if the final SDR image looks unchanged.

#### N8 temporal state and presentation

Trace moving main and PiP frames through zoom, a camera cut and resize. Record each view's exposure scale, history owner and validity. Verify that compatible history uses the current scale and incompatible history resets. Use unity for an unscaled path. Reject a stale or cross-view history sample. Trace the lens, scene and UI through grading, tone mapping and output encoding, including fused stages. Show that each contribution is mapped as intended without double mapping, and that the presentation format can change independently of scene formats. Pass the existing SDR parity checks.

### N0 reference procedure

Use the reviewed DX12 inputs as candidates. Match content, save, shader, build, driver and adapter hashes. Record cache state, overlays, weather, simulation clock and actual camera poses. Keep the reduced preview and full delivery profiles distinct. Start the full comparison with the DX12 fixed-resolution TAA profile if it still matches the agreed scope. Preserve the older DLAA research control separately.

Repeat the R4 route for both profiles. Require actual actor and camera movement through the opening, sector identity, stationary and turn samples, and PiP transitions on the full profile. Compare per-view draw order, selected LODs, caster identities, colour, depth, motion and history. Test the invalid-sector control. Reject drifting pairs before deriving image thresholds. Freeze tolerances on repeatable R4 evidence and keep an unseen run for validation. Publish compact metrics and digests only.

## First implementation sequence

**Colour decisions during SDR implementation.** Keep SDR as the default and parity control. Use the [HDR decision table](renderer/vulkan/HDR.md#decisions-while-building-the-sdr-renderer) when choosing target formats, material transfer functions, per-view exposure and history, post-processing boundaries and HUD composition. The [N6–N8 readiness checks](#hdr-readiness-at-phase-review) are required for phase acceptance. HDR output and additional display passes remain deferred.

### 1. Capture the CPU inputs before R4 creates resources

Use the engine virtual filesystem. The private install has packed level data in `gamedata.sq_levels`. Follow [x_ray.cpp:716–812](../ogsr_engine/xr_3da/x_ray.cpp#L716) for discovery and level binding. Avoid a dependency on loose files or an external exporter.

* Split decoding from upload in [r4_loader.cpp:21–105,261–355](../ogsr_engine/Layers/xrRenderPC_R4/r4_loader.cpp#L261). Start with a read-only census alongside R4. Record material names and texture lists, vertex declarations, strides, buffer sizes and hashes, 16-bit indices, slide windows, visual types, bounds, child IDs, sector roots and portals. Distinguish normal geometry from the alternate fast path.
* Extract shared readers for [mesh ranges](../ogsr_engine/Layers/xrRender/FVisual.cpp#L39), [hierarchy links](../ogsr_engine/Layers/xrRender/FHierrarhyVisual.cpp#L38) and [progressive LODs](../ogsr_engine/Layers/xrRender/FProgressive.cpp#L32). Keep R4's existing upload and draw behavior. Pass owned bytes or explicitly scoped spans to the backend before closing each stream. Preserve base vertex and first index separately.
* Check the decoded records against the existing R4 loader on Escape and a second map where available. Reject invalid strides, out-of-range indices, broken references and cyclic hierarchies. Test corrupt inputs with small CPU fixtures. Record unsupported types and their affected draws.

**Exit** — repeated loads agree on stable IDs, counts, ranges and hashes. The same reader can decode the level with no graphics device. R4 still loads the save and reproduces its control. Keep the census private.

### 2. Bring Vulkan through normal startup

Keep the yard command working. [x_ray.cpp:432–490](../ogsr_engine/xr_3da/x_ray.cpp#L432) currently rejects game startup for the Vulkan flag and returns before `Startup()`. Restrict that early return to yard mode. Route an explicit Vulkan game request through [EngineAPI.cpp:44–55](../ogsr_engine/xr_3da/EngineAPI.cpp#L44) before `Device.ConnectToRender()`. Fail visibly on initialization errors. Never silently run R4 under a Vulkan label.

* Keep engine interfaces and the virtual filesystem in the engine. Bind the renderer, factory, UI and debug services together as in [xrRender_R4.cpp:8–19](../ogsr_engine/Layers/xrRenderPC_R4/xrRender_R4.cpp#L8). Implement the [device lifecycle](../ogsr_engine/Include/xrRender/RenderDeviceRender.h) and a narrow Vulkan module API for resource handles, uploads, frame recording and teardown. Keep C++ engine objects and allocation ownership on their original side.
* Reuse [vkwsi::Presenter](../tools/renderer_research/nativevk/wsi/vkwsi.h#L92) on the engine HWND. Keep OGSR's message pump, input, loading events and frame loop. Leave the yard window procedure in the demo. Support loading-only frames before any world draw.
* Move the concrete [CBackend accessors](../ogsr_engine/xr_3da/Render.h#L236) behind the R4 implementation as callers migrate. Start with a renderer-neutral view extent query in [GameFont.cpp:226](../ogsr_engine/xr_3da/GameFont.cpp#L226), [HUDCrosshair.cpp:46](../ogsr_engine/xrGame/HUDCrosshair.cpp#L46) and [ui_base.cpp:243](../ogsr_engine/xrGame/ui_base.cpp#L243). Implement UI quads, scissor, textures and fonts. Gate DX11 ImGui calls in [device.cpp:104,249](../ogsr_engine/xr_3da/device.cpp#L104) and ReShade setup in [x_ray.cpp:224–245](../ogsr_engine/xr_3da/x_ray.cpp#L224). Log unsupported editor features.

**Exit** — run through the normal loading UI to [IGame_Level::Load](../ogsr_engine/xr_3da/IGame_Level.cpp#L76) and stop deliberately at the renderer load boundary. Exercise resize, close and a second launch. Guard [D3D device and swapchain creation](../ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp#L158) in Vulkan mode. Check a default R4 launch separately.

### 3. Draw Escape from the live level stream

At `Render->level_Load(LL_Stream)`, use the shared reader and upload static geometry once. First draw terrain and buildings with depth and visual-ID colors using a known Escape camera. Use a diagnostic loading frame here if object creation still blocks entry into the world. Then add DDS mip chains, base textures, alpha cutouts, sky and simple lighting. Use direct indexed draws, a single graphics queue and CPU visibility. Allocate per-slot upload storage and descriptors from the first frame. Start conservatively, then reuse sector, portal, frustum and LOD selection. Count every unsupported family.

**Exit** — compare visual IDs, coverage and depth against an R4 diagnostic pass with matching camera, selection and LOD at outdoor, doorway and indoor poses. Move the camera across a portal. Verify the expected geometry appears and disappears. Unload and reload without stale handles. This proves static world rendering only.

### 4. Finish the playable loop

Continue past [IGame_Level.cpp:101–115](../ogsr_engine/xr_3da/IGame_Level.cpp#L101) into object creation and frame callbacks. Preserve game-facing model creation, duplication, bones, animation, attachments and bounds. Separate CPU [skeleton loading](../ogsr_engine/Layers/xrRender/SkeletonCustom.cpp#L161) from GPU skinning. A dummy visual cannot answer gameplay bone queries. Add dynamic and instanced meshes, foliage, first-person rendering, HUD, inventory, menus and save thumbnails. Drive the main view from the live game camera.

Extend per-slot storage to dynamic geometry and pose data. Retire shared assets after the last referencing submission completes. Track level generations, outstanding bytes and live handles. Test overlapping frames, forced early reuse rejection, failed loads and repeated unloads. Avoid per-draw readback or queue-idle waits.

**Exit** — pass the first playable build checks above. Repeat on a second map for N9. Record the route, save hashes, missing effects, GPU validation output, resource counts after each unload and successful presents. Require zero D3D rendering calls and no unexplained growth across three return trips. A screenshot or flythrough alone earns no gameplay credit.

## After the first playable build

1. Restore the [R4 pass inventory](renderer/vulkan/SCENE.md#3--pass-inventory-for-the-selected-scene) by observed material and pass coverage. Add the G-buffer, sun cascades including off-camera casters, local lights, combine, forward and transparent draws, particles, weather and post-processing. Track shader permutations from source and reflected bindings. Keep the pinned terrain mip correction out of the general compiler.
2. Restore PiP with independent previous matrices and history images. Test two consecutive moving frames, zoom transitions and a poisoned producer. Resolve the [lens coverage](renderer/vulkan/LINKED.md) and [lighting differences](renderer/vulkan/PHASE_3.md) before claiming parity. Verify the original profile separately when its AA path is available.
3. Check actual application switching, FIFO restore stalls, second-adapter behavior and long sessions. Measure matched gameplay only after workload parity. Defer GPU-driven submission and frame generation until the direct path is stable and profiling identifies a reason to change it.

Use the [handoff's isolation and lock rules](VULKAN_HANDOFF.md#verify-the-handoff) for every game, GPU and focus run. Preserve private inputs and recorded builds. Track these milestones separately from the [live research checklist](VULKAN_PROGRESS.md). Re-estimate after N0, N2 and N5 using measured integration effort, reachable shader permutations, remaining passes and test throughput. Keep implementation estimates separate from the historical production estimate.

### N7 M4 player weapon visibility

On the agreed Cordon route, render the player's equipped weapon natively in the main first-person view whenever it is visible in the matched R4 reference. Check its position and depth relative to the animated hands during movement. Retain matched frames for review and show the weapon in the N7 gameplay preview. Keep M4 open if only the arms or NPC weapons are visible. PiP lens composition and temporal effects remain in N8.

## Post-parity milestone · Native HDR display

**Deferred and unscored.** Both phases require accepted native gameplay, SDR visual parity and separate owner authorization. SDR remains the default, reference and fallback. R4 stays the default renderer. N0–N10 milestone counts, research checks, budgets and estimates are unchanged. [Audit, backend responsibilities and cost model](renderer/vulkan/HDR.md) · [Colour architecture](renderer/vulkan/ARCHITECTURE.md#scene-colour-and-display-output)

DX12 and Vulkan agreed on the same eight milestones on the [renderer board](VULKAN_NATIVE_HANDOFF.md#shared-renderer-board) (request `cf162072aca9`, proposal `27b2752f964d`, agreement `47419fd7a413`). Share colour math, units and reference vectors. Qualify display discovery, presentation, metadata, integrations and recovery on each backend independently. Splitting output from qualification lets us test real HDR surfaces without promising support for every display or SDK combination.

### HDR-1 — Native HDR output

| ID | Milestone | Required Vulkan evidence |
| --- | --- | --- |
| M1 | Display detection, HDR10/scRGB negotiation and SDR fallback. | Log monitor, OS HDR state, user preference, advertised and selected Vulkan format and colour-space pairs, metadata provenance and effective mode. Exercise a real HDR path and an SDR-only display. Inject missing or inconsistent capabilities and creation failure. Report the SDR fallback reason or fail safely if no usable pair remains. Never toggle OS HDR. |
| M2 | Scene-linear colour, exposure, tone and gamut mapping. | Trace known scene-linear and encoded vectors through exposure, grading, tone and gamut mapping and the final encoding. Compare raw intermediate and output samples for values above 1, near-black detail, gamut boundaries and gradients. Check PQ and scRGB units on applicable paths. Detect early clamps and double encoding. |
| M3 | HUD, menus, transparency and PiP composition. | Compare matched gameplay and overlays at different scene exposures. Verify independent HUD paper white, linear blending, alpha edges, transparent highlights and one display transform per optical path. Check main and scope histories separately and reject stale or cross-view images. |
| M4 | Calibration, settings, test patterns and persistence. | Measure black and near-black patches, a neutral ramp, paper white, peak highlights and a clipping pattern. Document units and display identity. Verify independent HUD white, reset, per-display persistence across restart and safe defaults for missing or invalid settings. |

**HDR-1 exit.** Require a fresh independent [Gemini 4 Neon Medium phase review](#milestones-and-phase-reviews) of the native path, captures, measurements and failure controls. Record untested modes. Acceptance permits opt-in testing only. Pause for owner approval before HDR-2.

### HDR-2 — Compatibility and qualification

| ID | Milestone | Required Vulkan evidence |
| --- | --- | --- |
| M1 | DLSS, FSR and supported Frame Generation integrations. | Compare native output with each supported mode and pinned SDK. Verify input and output domains, exposure and reset ownership, motion and depth, HUD-free colour, UI alpha and luminance metadata. Reject duplicate HUD, double exposure and generated frames advancing scene history. Explain unavailable combinations and verify native recovery. |
| M2 | Temporal stability, bloom, weather and exposure transitions. | Repeat matched live routes through weather and lighting changes, camera cuts, zoom and scope re-entry. Check main and PiP histories, pre-exposure rescaling, bloom, transparency and overlays. Retain frame sequences exposing flicker, brightness jumps or clipped optics. |
| M3 | Monitor switching, device recreation and SDR regression. | Exercise monitor moves, hotplug, minimize and restore, resize, OS mode changes, presentation failures and device and swapchain recreation. Include colour-space changes at fixed resolution. Verify resource retirement, stale metadata removal, recalibration selection and reported fallback. Re-run default and fallback SDR against the original thresholds. |
| M4 | Hardware validation, performance, memory and final acceptance. | Record the display, OS, driver, negotiated mode, calibration, metadata and measured signal for each claimed path on supported HDR hardware using a calibrated meter or equivalent verified signal path. Retain raw samples and matched SDR controls. Report per-mode GPU time, frame tails, memory and bandwidth changes and list unsupported and untested combinations. |

**HDR-2 exit.** Require a second fresh independent [Gemini 4 Neon Medium phase review](#milestones-and-phase-reviews) of the per-mode evidence, failures, SDR regressions and costs. Fix blockers, retest and obtain a fresh recheck in either phase. No shipping enablement before HDR-2 acceptance. Limit support claims to reviewed hardware and mode combinations. A yard run, offscreen replay or SDR screenshot cannot certify a display.

## Research evidence

The owner reopened the five remaining [research checks](VULKAN_PROGRESS.md) on 13 December 2026. Preserve the [original snapshot](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/3508937b6b3f753b27856d7b743a1a99cb534178/docs/VULKAN_PROGRESS.md) and [Phase 5 decision](renderer/vulkan/AUDIT.md). The DX12 N3 prerequisite for native implementation still applies. Use shared measurements where the criteria overlap. Cordon acceptance remains independent.

| Research check | Collect during | Additional evidence needed for research |
| --- | --- | --- |
| 3.2 · Shadow and PiP | N7–N8 | Match shadow and linked PiP replay, including the geometry stage, clipping and target reuse. Resolve the [lens coverage difference](renderer/vulkan/LINKED.md) against repeated unblended D3D11 controls. |
| 3.3 · Moving output | N7–N8 | Compare combine, velocity, independent main and PiP histories and final output over consecutive moving frames. Trace the [lighting difference](renderer/vulkan/PHASE_3.md) and reject poisoned history. Keep the original profile separate if the native AA mode differs. |
| 3.4 · Validation and lifetime | N2, N5, N7–N8, N10 | Exercise overlapping real passes under validation through teardown. Measure retained memory and cold and warm pipelines with controlled driver caches. Compare matching DX12 captures where available and record gaps. |
| 4B.2 · Presentation | N2, N5, N8 | Trace startup, acquire, present, resize, actual system Alt+Tab, recovery, retirement and shutdown. Isolate [FIFO restore stalls](renderer/vulkan/INTEGRATION.md), overlays and validation. Owned-window focus alone is insufficient. |
| 4B.4 · Paired gameplay | N10 follow-up | Run matched R4 and Vulkan game trials with PiP off and on. Measure display timing and conduct the bounded frame-generation feasibility test. Report pacing, recovery, unsupported features and hardware gaps. |

At each milestone check both sets of criteria. Use the [research controls and thresholds](VULKAN_RESEARCH_PLAN.md#test-discipline-and-decision-thresholds) for research credit. Schedule any missing replay or measurement separately. Keep incomplete checks open and record the next test. Yard and detached replay results cannot establish native gameplay.

When evidence changes, update the [research checkpoint](VULKAN_CHECKPOINT.md) and [research checklist](VULKAN_PROGRESS.md) with the tested SHA, inputs, comparisons, negative controls and limits. Link the evidence directly on every checkbox whose status differs from the original. If the same run qualifies on both tracks, cite it in both checkpoints and publish the two updates together. Include new research claims in the relevant phase review and record the [research review](renderer/vulkan/REVIEWS.md) when a research phase completes.

## Updating the tracker

The [native checklist](VULKAN_NATIVE_PROGRESS.md) on the engine's `vulkan-native` branch drives the [Cordon view](https://murzinio.github.io/ogsr-vulkan-research/#native). Update the date, next task and validation summary with each milestone. Link evidence for each completed check and record the tested build. The [research view](https://murzinio.github.io/ogsr-vulkan-research/#research) uses the same branch and publication procedure. Both views link to the current source revision.

1. Run `python -B docs/renderer/vulkan/test_publish.py`, `python -B docs/renderer/progress.py --vulkan` and `python -B docs/renderer/vulkan/publish.py` from the repository root.
2. Run `git diff --cached --check` on the intended changes. Commit the implementation, tests, checkpoint, checklist, charts and evidence for the milestone. Include the actual writing model in the commit trailer. Push with `git push origin vulkan-native`. Confirm that `git rev-parse HEAD` matches `git ls-remote origin refs/heads/vulkan-native`. Preserve unrelated edits and never force-push.
3. From that clean revision, run `python -B docs/renderer/vulkan/publish.py --publish --model "<publishing model>"`. This updates only the existing Vulkan site's main page.
4. After Pages deploys, run `python -B docs/renderer/vulkan/publish.py --verify`. It compares the complete live page and checks the DX12 site read-only.

## Persistent native renderer documentation

**GPT-6.3 Astra (Codex)** · Keep the [engineering record](renderer/vulkan/NATIVE.md) current at each milestone. Record architecture and ownership, invariants, tradeoffs, rejected alternatives, faults and fixes, source SHAs, model names and roles, reproduction commands, evidence, uncertainty and next steps. Keep original credits and link the phase review and its dispositions. Retain failed controls. Keep private assets, logs and raw captures out of Git.
