# Native Vulkan gameplay on real OGSR levels

**Author — GPT-6.3 Astra (Codex, high reasoning)** · 13 December 2026

[Cordon dashboard](https://murzinio.github.io/ogsr-vulkan-research/#native) · [Native checklist](VULKAN_NATIVE_PROGRESS.md) · [Research dashboard](https://murzinio.github.io/ogsr-vulkan-research/#research)

Proposed follow-up to the [handoff](VULKAN_HANDOFF.md) at `3508937b6`. The [Phase 5 decision](renderer/vulkan/AUDIT.md) stands for Windows production and performance. This plan asks a different question. Can the normal game load a save, simulate the world and render it through Vulkan across level changes?

## What counts as success

**First playable build.** Start the normal engine on the private GA install, load a copy of `test.sav` into `l01_escape`, walk with collision, see animated objects and the HUD, interact with an object, pause, save to a new slot and reload. The camera must follow live player input. Vulkan owns all displayed passes from loading screen to present. No engine D3D graphics device, DXGI swapchain, translated D3D calls, imported frames or capture files are required.

**First native level (N8).** The single-view build is an intermediate preview. For Cordon delivery, restore the full agreed route with PiP, independent history, temporal effects and the passes identified in N0. Verify every required pass on live game data. Agree on the AA mode in advance and keep the original DLAA research run separate if it differs.

**Second level (N9).** Repeat on a second installed map with substantially different visibility and lighting. Prefer an underground interior. Travel out and back in one process, then quit cleanly. The private install currently has one save. Discover the second map through the game filesystem and obtain the second save through normal play or an existing compatible fixture. Do not assume a map name or fabricate game state.

Start with a separately named, single-view profile at native resolution, with temporal AA, PiP, vendor upscaling and frame generation disabled. Record an R4 control under those same settings. Keep the original [scoped Escape workload](renderer/vulkan/SCENE.md) unchanged for later parity checks. R4 stays the default.

## Delivery checkpoints

| Phase | Evidence |
| --- | --- |
| N0 | Repeated R4 runs on a stationary view, a walk, a doorway, turns and PiP transitions. Record the camera, poses and settings. Freeze tolerances before comparing Vulkan. |
| N1–N2 | Game data decodes independently of D3D. Vulkan starts the game and displays loading UI. |
| N3–N5 | Live geometry, textured landmarks and a walkable single-view preview. |
| N6–N7 | Actors, interaction, HUD, save and reload, lighting and effects. |
| N8 | Playable Cordon with all required rendering on Vulkan. |
| N9–N10 | Second map and performance evidence, counted separately. |

## First implementation sequence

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

Use the [handoff's isolation and lock rules](VULKAN_HANDOFF.md#verify-the-handoff) for every game, GPU and focus run. Preserve private inputs and recorded builds. Track these milestones separately from the closed research checklist. Re-estimate after the first two steps using the actual visual census and startup dependencies.

## Updating the tracker

The [native checklist](VULKAN_NATIVE_PROGRESS.md) on the engine's `vulkan-native` branch drives the [Cordon view](https://murzinio.github.io/ogsr-vulkan-research/#native). Update the date, next task and validation summary with each milestone. Link evidence for each completed check and record the tested build. Keep the archived research checklist pinned to `3508937b6`.

1. Run `python -B docs/renderer/progress.py --vulkan` and `python -B docs/renderer/vulkan/publish.py` from the repository root.
2. Commit the checklist, chart and evidence together. Push `vulkan-native` to the same engine remote as `vulkan-research` (here, `origin`).
3. From that clean revision, run `python -B docs/renderer/vulkan/publish.py --publish`. This updates only the existing Vulkan site's main page.
4. After Pages deploys, run `python -B docs/renderer/vulkan/publish.py --verify`. It compares the complete live page and checks the DX12 site read-only.
