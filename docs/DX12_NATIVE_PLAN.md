# Native DX12 level plan · Cordon

**Author — GPT-6.3 Astra (Codex) · 13 December 2026**

[Native tracker](DX12_NATIVE_PROGRESS.md) · [Interactive dashboard](https://murzinio.github.io/ogsr-dx12-research/#native) · [Research handoff](renderer/HANDOFF.md) · [Original experiments](DX12_PROGRESS.md)

## Delivery contract

Load the existing OGSR GA save on Cordon (`l01_escape`) through normal engine startup. The player must be able to walk, turn, enter a building, see moving actors, use the HUD and switch into and out of PiP. The engine must simulate the level and render the complete agreed profile on D3D12. **N8 is the delivery milestone.** R4 stays selectable and remains the default.

| Checkpoint | What the player sees | What it proves |
| --- | --- | --- |
| N3 · First live geometry | The real actor camera moves through depth-tested Cordon geometry. Diagnostic colours are allowed. | The loader, live camera, visibility and native submission work together. Partial. |
| N5 · Walkable world | A textured outdoor and indoor route with foliage, sky and simple lighting survives reload and resize. | The static world is usable. Actors, UI and effects may still be missing. Partial. |
| N7 · Gameplay preview | Animated actors, first-person model, HUD, lights, shadows and transparency appear on the route. | Gameplay coverage has expanded. PiP, temporal state and final acceptance remain open. Partial. |
| N8 · First native level | The entire pinned route and a manual play session pass with all required rendering on D3D12. | One existing level is delivered. Record the supported configuration and remaining limits. |
| N9–N10 · Follow-up | Compare increasing scene density and decide whether to expand R5. | Independent research and production decisions. A negative result is valid. |

The [rail yard and translated game](renderer/PHASE_4B.md#device-and-frame-contract) remain smoke tests. A captured frame, procedural substitute, final DX12 blit or hidden R4 world render earns no native level credit. During bring-up, log any legacy startup or loading services and label every hybrid build partial. The proposed N8 acceptance test requires a clean launch without D3D11On12, including load, gameplay, UI, reset and shutdown. Treat a remaining dependency as a blocker and record its owner.

## Integration order

Keep the plan and tracker on `dx12-research`. When implementation is authorized, branch `dx12-native-level` from the reviewed research tip, pin the base and test an isolated build. Keep the existing PiP checkout independent. Share the simulation and CPU traversal with R4. Feed a per-view draw list into the native backend and retain the original R4 submission path for controls. Record implementation revisions in the tracker even when the code lives on another branch.

## N0

**Pin the R4 reference.** Start from the approved R4 revision `d023920df` and the [research handoff](renderer/HANDOFF.md#builds-and-evidence) at `9a6fdee16`. The [archived inputs](renderer/evidence/2026-12-13-game-inputs.json) identify the candidate save (`7bd26e88…`), profile, content and shader sets. The historical compatibility binary came from `35ce756b9`. Reproduce the reference before adopting it. A hash alone cannot recover a private asset.

1. Pin the install, adapter, driver, resolution, simulation step, weather, save, shader cache policy, profile and replay digests. Start with one fixed-resolution TAA profile, FG and external overlays off. Record the shader variant. Any reduced profile gets a separate ID and R4 control.
2. Define stationary, walk, doorway, turn and zoom transitions. Record actual camera matrices, actor poses, timestamps and cuts. Check the existing movement script against this route and add missing coverage. Reject drifting pairs even when inputs match.
3. Repeat R4 against itself. Archive colour, depth, object IDs, pass order, selected LODs, caster lists, material and fallback counts, and both view histories at named frames. Freeze tolerances from repeatability before R5 comparisons. Require exact identity and order for the ordered control. Record numeric image tolerances per target and justify exceptions.
4. Inventory every observed geometry layout, pass and legacy service. Identify required, optional and disabled features up front. Publish a small manifest and keep raw captures, saves and assets private. Stop comparisons if the reference cannot repeat.

## N1

**Separate device ownership from compatibility.** Extend the [direct queue and per-index fences](../ogsr_engine/Layers/xrRenderDX10/r5_device.cpp#L292) and [device creation](../ogsr_engine/Layers/xrRenderDX10/r5_device.cpp#L135). Add an explicit opt-in native path with a distinct runtime marker. Keep compatibility diagnostics separate. Fail visibly on missing resources or device errors.

Use persistent default-heap geometry and textures, bounded staging uploads, frame-local constants and descriptors retired against the submission fence. Track resource states and generations through unload and reset. Cache pipelines by shader bytecode, input layout, render formats and fixed-function state. Validate the existing FXC bytecode and reflected bindings per permutation. Exercise exhaustion, stale handles, resize and shutdown with frames in flight. Reuse [detached replay](../tools/renderer_research/frozen/replay12.cpp#L159) as a correctness reference. Avoid its per-replay allocations and synchronous readbacks in live rendering.

## N2

**Draw real level data.** At [LoadBuffers](../ogsr_engine/Layers/xrRenderPC_R4/r4_loader.cpp#L261), upload the original vertex declarations, vertex data and 16-bit indices before the CPU buffers are freed. Preserve normal and alternate geometry IDs, base vertex, index ranges, slide windows and material IDs from [Fvisual](../ogsr_engine/Layers/xrRender/FVisual.cpp#L39) and [FProgressive](../ogsr_engine/Layers/xrRender/FProgressive.cpp#L65).

Submit one known opaque family using the loaded camera, native colour and depth targets and ordered indexed draws. Compare against a matching R4 diagnostic pass, then expand coverage. Require a deliberate missing draw and a wrong transform to fail comparison. Record all exclusions. A flat-colour pass can pass this check only against its matching diagnostic reference.

## N3

**Connect normal gameplay.** Use [CLevel::OnRender](../ogsr_engine/xrGame/Level.cpp#L447) and the [regular frame loop](../ogsr_engine/xr_3da/device.cpp#L414). Preserve [static traversal](../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L118), sector changes, portal clipping, HOM, LOD and worker joins. Extract draw records before [D3D11 binding](../ogsr_engine/Layers/xrRender/r__dsgraph_render.cpp#L56). Keep a stable mesh and material handle, object generation, selected submesh, pass, view, transforms and ordered range. Synchronize or disable unused R4 tasks before bypassing their consumers.

Use CPU visibility and ordered DrawIndexedInstanced first. Compare submitted IDs, geometry ranges and depth as the actor walks, turns and crosses a portal. Verify the live world still renders when the [11On12 surface import](../ogsr_engine/Layers/xrRenderDX10/r5_device.cpp#L307) is disabled. Publish the first moving geometry evidence as partial.

## N4

**Make Cordon recognizable.** Reuse [DDS decoding](../ogsr_engine/Layers/xrRenderDX10/dx10Texture.cpp#L51) before D3D11 texture creation. Preserve colour space, compressed formats, mip chains and sampler choices. Bind terrain layers, buildings, props and foliage, including instancing, alpha cutouts and LOD transitions. Add sky, sun and fog. Use a diagnostic material for unsupported content and count its screen coverage. Replace every required diagnostic material before acceptance.

## N5

**Exercise the walkable world.** Test the pinned path and free movement with real collision. Repeat load, unload, save reload, resize, minimize and restore. Check allocation and descriptor high-water marks after warm-up, retirement of old level resources, debug-layer errors and clean exit. Compare the route against the reduced R4 control. Publish a reproducible preview with its exclusions and an R4 rollback recipe. Re-estimate remaining work from actual coverage.

## N6

**Restore dynamic gameplay.** Extend [dynamic traversal](../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L164) to native rigid and skinned packets with per-instance transforms, bone palettes and motion history. Cover NPCs, interaction, first-person animation, HUD, text and menus. Check occlusion, spawn and despawn, animation continuity, input and ordering. Exercise at least one moving actor and one interaction on the route.

## N7

**Complete world passes.** Build the required G-buffer, sun cascades, local lights, lighting resolve, sky and weather passes. Traverse each shadow volume independently and include off-screen casters, alternate meshes and alpha-tested foliage. Check depth per cascade with omission and wrong-matrix controls. Cover decals, particles and sorted transparency before final composition. Reconcile all pass inputs and outputs against the N0 inventory. Retire simplified lighting where the agreed profile requires full shading.

## N8

**Accept the first native level.** Give main and PiP independent camera state, targets, history, velocity, jitter and invalidation on cuts, zoom, reload and resize. Verify lens composition, postprocessing, TAA, HUD and UI against the pinned R4 profile. Resolve all required missing or translated work. Trace startup and frame ownership, including background jobs and presentation. Require zero D3D11On12 creation, translated draws, imported R4 images and unclassified submissions. R4 may run separately for validation.

Run the repeatable route and a human-controlled session. Verify actual desktop Alt+Tab, resize, reload, exit, a clean debug run and successful return to R4 on a separate launch. Publish the revision, build digest, launch steps, coverage ledger, paired intermediate and final images or compact metrics, and limitations. Missing required evidence keeps N8 open. A performance loss is reportable and does not invalidate a correct level. Vendor upscalers, frame generation, third-party injectors, arbitrary mods and other levels remain outside this first profile.

## N9

**Reopen the [density comparison](renderer/PHASE_4.md#independent-review) after N8.** Use distinct additional objects and a second representative workload. Hold quality, motion, all views, casters, histories and fallbacks constant. Separate correctness captures from clean runs. Compare ordered R4 and R5 with compute culling and counted indirect draws. Report the first density exceeding the warmed R4 p95 ceiling, the 10% stretch target, A/A spread and any inconclusive ranges. Link accepted evidence back to the original Phase 4 checklist. Never infer capacity from duplicated draw calls.

## N10

**Decide whether to expand.** Apply the [production criteria](renderer/PHASE_5.md#production-decision). Require two equivalent CPU-limited workloads with at least 5% median whole-frame improvement beyond noise and acceptable tails and latency, or a separately budgeted, demonstrated capacity or feature benefit. Report VRAM, cold starts, warm timings, driver coverage and unsupported cases. Revisit discrete Radeon and older hardware. Retain R4 while evidence or maintenance ownership is missing. Document a go, defer or stop decision separately from any release.

## Planning ranges

| Scope | Provisional effort |
| --- | ---: |
| N0 reference, N1 resources, N2 geometry, N3 live scene | 2–3 + 4–7 + 3–5 + 3–6 engineer-days |
| N4 materials and N5 walkable preview | 5–10 + 3–5 days, 20–36 days cumulative |
| N6 dynamics and N7 world passes | 7–14 + 7–14 days for reduced coverage, 34–64 days cumulative |
| Through N8 | [28–53 engineer-weeks](renderer/decisions/0019-scene.md#expansion-estimate) as an initial comparator for a supported level, including earlier work |

These are planning assumptions. The short ranges cover partial previews. The original supported-level estimate used a different feature mix. Revisit it after N0, N2 and N5, especially the cost of removing legacy device dependencies. Estimate N9 and N10 after native coverage is known. The [production estimate](renderer/PRODUCTION_ESTIMATE.md) includes rollout work beyond this plan.

## Updating the tracker

Keep [the checklist](DX12_NATIVE_PROGRESS.md) as the source for the SVG and interactive tracker. For each completed item, link the tested revision, exact inputs, acceptance evidence and remaining gaps. Update the date, next dependency, validation paragraph and evidence links together. Keep four checks per phase in N0–N10 order. No research credit transfers automatically. Use the [handoff test procedure](renderer/HANDOFF.md#verification-and-test-ownership) for private archives and exclusive hardware runs.

Run `python -B docs/renderer/progress.py`, repeat with `--check`, then run `python -B docs/renderer/publish.py` locally. Commit the tracker, generated chart and evidence together. Follow the [publication procedure](DX12_RESEARCH_PLAN.md#branch-and-integration-rules) on dx12-research and verify both dashboard views.
