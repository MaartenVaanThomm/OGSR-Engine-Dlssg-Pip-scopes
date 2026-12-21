# N0 · Cordon R4 reference

**Author — GPT-6.3 Astra (Codex) · 13 December 2026**
**Source audits — Claude Sonnet 5.5 and Claude Haiku 5.5**

[Reference inputs](../evidence/2026-12-13-n0-inputs.json) · [Route](../evidence/2026-12-13-n0-route.json) · [Delivery checklist](../../DX12_NATIVE_PROGRESS.md)

**R4 repeatability verified for one profile.** See the [accepted control and reproduction commands](#repeatability-at-b8377d682) and [holdout evidence](../evidence/2026-12-13-n0-repeat.json). Retain the [failed controls](../evidence/2026-12-13-n0-rejected.json) as negative tests. Frame numbers refer to the replay after the flash unless marked otherwise.

## Coverage and exclusions

The primary control uses the GA Cordon save, 2560×1440 windowed TAA, stock reticle shaders, full-resolution PiP and frame generation off. Preserve simulation, collision, visible opaque and dynamic geometry, LODs, cutouts, details, all required shadows, lighting, forward effects, main temporal resolve, lens composition, HUD, menus and presentation. R4 stays selectable and default. Test the running game separately from capture tools. Other levels, other mods, vendor upscalers, frame generation, third-party injectors and performance claims are outside the first level acceptance.

The pinned profile enables PiP details, separate sun passes, lens bounds, direct scope composition and unused-target trimming. It selects low sun quality and disables PiP SMAA, sun detail shadows, SSAO and volumetric lights. Conditional effects still need accounting whenever they run. See the [renderer settings](../../../ogsr_engine/Layers/xrRender/xrRender_console.cpp#L919) and the [PiP controls](../../../ogsr_engine/Layers/xrRender/xrRender_console.cpp#L1018). Keep changes to any of these settings under a separate profile identity.

## Level data

The Cordon archives and loose content matched the pinned digest. In each of D through G the 32 vertex declarations and vertex counts, plus the 18 index counts, matched the decoded containers exactly. Offline decoding of the two geometry files gave the totals below. The per-buffer counts and model total agree with each of the four R4 route logs. The original loader reads normal and alternate streams independently. Preserve the set and index together with the range. See [LoadBuffers](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_loader.cpp#L261), [LoadVisuals](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_loader.cpp#L333) and [visual types](../../../ogsr_engine/xr_3da/fmesh.h#L6).

| Geometry set | Vertex buffers | Vertices | Index buffers | 16-bit indices | Slide window sets |
| --- | ---: | ---: | ---: | ---: | ---: |
| Normal | 22 | 1,346,895 | 10 | 10,467,039 | 111 |
| Alternate | 10 | 654,912 | 8 | 8,139,015 | 0 |

All 22 normal buffers use 32-byte vertices. They begin with three position floats and packed normal, tangent and binormal at offsets 12, 16 and 20. Twelve have two pairs of signed 16-bit texture coordinates at offsets 24 and 28. Six have packed colour at 24 and a signed 16-bit pair at 28. Four have four signed 16-bit components at 24. The ten alternate buffers use only three position floats. These counts describe the level containers. Dynamic, particle, detail and UI streams need their own descriptions.

Of 16,513 level visuals, 4,400 are normal, 2,826 hierarchy, 728 progressive, 2,271 LOD, 3,953 static tree and 2,335 progressive tree. Their headers reference 548 distinct indices in a 549-entry shader table. A table index does not establish a bound material permutation. The [progressive renderer](../../../ogsr_engine/Layers/xrRender/FProgressive.cpp#L65) selects a slide window for the actual draw.

## R4 services and pass boundaries

The following map comes from source inspection. The measured counts below cover only the specified scopes.

- **Startup.** [EngineAPI](../../../ogsr_engine/xr_3da/EngineAPI.cpp#L44) selects the renderer. [CHW](../../../ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp#L197) owns D3D11 device creation, immediate and deferred contexts, DXGI presentation and ImGui DX11 initialization. R4 resource management, streams and statistics initialize through [device creation](../../../ogsr_engine/Layers/xrRender/dxRenderDeviceRender.cpp#L17). Existing compatibility mode explicitly [creates D3D11On12](../../../ogsr_engine/Layers/xrRenderDX10/r5_device.cpp#L163). Module presence alone cannot prove device creation. The R4 module sample included DXGI, D3D11, D3D12, D3DCompiler, NGX, DirectInput, XInput, OpenAL and the two overlay DLLs. The log identified the active R4 D3D11 path.
- **Visibility and world.** [Static and dynamic traversal](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L62) use the camera sector, portals, frustum and occlusion. Preserve the selected normal or alternate mesh, slide window, material, transform and draw sequence per view. [Opaque graph capture](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L390) brackets the first static and dynamic graphs. LOD impostors, details, HUD depth, wallmarks, rain, sun lists, emissive geometry and local lights have other submission paths. [Forward traversal](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L628) includes secondary geometry, portal fades and sorted transparency.
- **PiP.** The pinned profile [leaves the velocity slot unbound](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_scene.cpp#L38) during the scope pass. The [scope branch](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp#L304) returns before main TAA. Track PiP current and prior transforms, scope colour and independent validity. Do not invent a PiP TAA texture or compare stale main velocity as PiP motion.
- **Main.** [TAA](../../../ogsr_engine/Layers/xrRender/RenderTargetPhaseAA.cpp#L17) copies the resolved frame to its history. Later composition, lens, postprocessing, flares and UI lead to presentation. The [postprocess pass](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_PP.cpp) writes the base target. The corrected adapter samples the base surface after postprocessing and again immediately before present. F and G each produced distinct images at those two boundaries on all five sampled frames.

## Rejected pair at 6018b0b42

The [route manifest](../evidence/2026-12-13-n0-route.json) identifies the diagnostic runs and launch flags. Both used the legacy R4 issue path. The [snapshot analyzer](../../../tools/renderer_research/overlap/snapshot.py) reconciled eligible records and fallbacks with all ten logged lists at play frame 250. The [issue analyzer](../../../tools/renderer_research/overlap/issue.py) found different ordered digests for both views. The labels A and B below refer to `capture-a` and `capture-b`.

| Scope | A submitted | B submitted | A snapshots | B snapshots | A fallbacks | B fallbacks |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| PiP static | 277 | 276 | 214 | 213 | 63 | 63 |
| PiP dynamic | 37 | 37 | 0 | 0 | 37 | 37 |
| Main static | 1,061 | 1,062 | 664 | 665 | 397 | 397 |
| Main dynamic | 132 | 132 | 0 | 0 | 132 | 132 |
| PiP cascade 0 | 274 | 274 | 181 | 181 | 93 | 93 |
| PiP cascade 1 | 727 | 727 | 472 | 472 | 255 | 255 |
| PiP cascade 2 | 1,552 | 1,551 | 875 | 875 | 677 | 676 |
| Main cascade 0 | 348 | 348 | 212 | 212 | 136 | 136 |
| Main cascade 1 | 839 | 839 | 504 | 504 | 335 | 335 |
| Main cascade 2 | 1,834 | 1,836 | 1,020 | 1,020 | 814 | 816 |

Shadow totals count submissions, including accumulation and unsupported draws. They are not counts of unique objects. Fallback means a submission outside the diagnostic snapshot subset. Neither view has any native credit. The captured order uses frame-local IDs and geometry ranges. Matching sums alone would miss the per-view differences.

The main TAA output equalled the saved history at frames 250 and 251. Each run carried frame 250 history into 251 byte for byte. Across launches the camera, weather samples and draw lists differed despite equal jitter phases. The original `post_pp` hook also sampled the input texture. Exclude these runs from tolerance calibration and any cross-backend verdict.

## Ordered controls that failed

The reference switch fixes the clock base and the per-frame step. It also seeds the camera and Lua streams, aligns the initial physics remainder and uses a fixed ALife update budget. These changes apply to the diagnostic profile. Keep the clean launch and timing measurements separate.

| Pair | Revision | Camera separation, max | Crossing play frames | Main depth pixels changed at 250 | Shadow submissions at 250 |
| --- | --- | ---: | --- | ---: | --- |
| D and E | `511e6c202` | 17.644 mm | 1,770 / 1,771 | 351,414 | 5,571 / 5,573 |
| F and G | `33326a7bc` | 0.0058 mm | 1,770 / 1,770 | 474,171 | 5,577 / 5,581 |

Both pairs used the ordered R4 path. All four started recording at simulation tick 359 and engine frame 387. D and E first differed in actor position at play frame 1,119. F and G reached the same crossing frame but failed the dynamic and shadow checks. The main and PiP static graph digests, including supported transforms and histories, matched at frame 250. All 78 image targets differed within each pair. The diagnostic comparison skipped the slow FNV recheck. Keep these failures out of any tolerance calculation.

The independent level-file check matched 1,018 static draws and 3,706 shadow ranges in D against the visual chunk IDs and normal or alternate containers. These include 141 and 442 progressive selections respectively. The selected window offset, vertex count and triangle count agreed with the on-disk slide window. The same check passed in E and G. The remaining records include instancing, dynamic draws and accumulation. A transient upload offset can change between runs. Keep unknown geometry explicit and preserve every fallback in sequence.

## Measured pass boundaries

The initial pass trace in F and G recorded 59 different scope names in five frames. The immediate context entered the same sequence in each pair of corresponding frames. The trace counted each backend render call at the innermost scope. It also counted 44, 44, 44, 43 and 47 calls outside named scopes in frames 80, 250, 251, 800 and 1,775 respectively, all on the immediate context outside the two world views. No scope remained open, overflowed or used an invalid context. The CPU order of deferred recording can change with scheduling. Use the caster execution ledger for the three sun cascades of each view.

At frame 250, F and G made 10,007 and 10,011 backend render calls. PiP details accounted for 14 and 15. The immediate main dynamic graphs differed by two calls. Deferred dynamic graphs differed by six for main and two for PiP. At frame 80 the main light visibility scope issued 2 and 42 calls. Keep the trace separate from clears, copies, dispatches, direct API calls outside the backend and presentation. A scope name alone does not establish that the effect contributed pixels.

## Default path and tools

The same Release executable at `33326a7bc` passed the original stationary replay without the new switches. It logged native D3D11 R4, 400 counted PiP frames and zero non-TAA passes. The legacy checker accepted 256 samples. No reference, inventory or attachment marker appeared. Both overlay modules were still resident with the owner’s overlays disabled. This run checks startup, completion and switch isolation. It establishes no performance bound.

Use the [portable level inventory checker](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/dx12-native-level/tools/renderer_research/level_inventory) for geometry and fallback order. It rejected D versus E on the main far cascade and F versus G on multiple lists. The [attachment expectations](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/dx12-native-level/tools/renderer_research/attachments/cordon.json) require 78 raw targets and two explicit unbound PiP velocity records. Keep the validation tools and [level geometry types](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/dx12-native-level/ogsr_engine/Include/level_geometry.h) independent of backend resource types.

## Debug layer controls

Five separate [D3D11 debug runs](../evidence/2026-12-13-n0-debug.json) loaded the SDK layers and exited successfully. The clean `d023920df` stationary replay and two `33326a7bc` stationary replays used the same saved profile without the reference clock. Two additional `33326a7bc` Cordon runs used the reference clock, one with ordered draw and attachment capture and one without.

All five reported the same eleven distinct D3D11 API message texts. They include vertex-to-hull and vertex-to-geometry shader linkage errors for TEXCOORD, input signature mismatches and unbound render targets. No logged message named a readback copy or map. The engine [filters and logs the queue](../../../ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp#L624) without preserving numeric IDs or severities. Do not treat these as clean debug runs. Inspect each affected permutation before using it on a native pipeline.

The [shutdown report](../../../ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp#L348) runs before the last device release. It listed 44 live objects on the clean replay, 45 on both newer stationary launches, 45 on the reference route and 46 with full capture. The differences were input layouts. These observations establish neither the cause nor the lifetime after device destruction. Require independent native resource and shutdown checks.

## Exact route control

At [33d852160](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/33d852160) the diagnostic clock sets a separate ODE QuickStep shuffle seed. Two [ordinary reference launches and one with readback](../evidence/2026-12-13-n0-reference-clock.json) wrote byte-identical route CSVs. The actor crossed on play frame 1,768 and the camera crossed on 1,769. All three switched to sector 4 on the camera crossing frame. The [route tolerances](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/dx12-native-level/tools/renderer_research/route/profiles/cordon-zero.json) are zero for every field. For this reference also check the entire CSV digest, since the route validator reports absolute device clock offsets separately. Preserve the ODE solver and the order it computes in reference mode. Do not copy poses into the simulation.

Use the same profile and replay for the image and submission checks. The matching routes establish the camera control only. Keep the image gate open until repeat draws and attachment data support numeric limits.

## When matching counts hid a different draw order

The [shadow controls](../evidence/2026-12-13-n0-shadow-controls.json) used the same route and launch arguments as J. K and L at `688ac8436` matched all ten ordered snapshot lists and the level inventory. Each had 1,506 opaque and 5,575 shadow submissions at frame 250. The level checker preserves the fallback reason when it has no geometry identity. The narrower `R4CASTMISS` trace showed the first change at zero-based index 105 within the 163 missing-leaf submissions of the main far cascade. Both contained exactly the same geometry tuples in a different order. Reject the pair even though the level checker passed.

M and N at `d1a12bf7a` diverged at the same index. N had two extra draws with 744 and 156 indices. Both used triangle lists, a 36-byte stride and zero base and start offsets. The trace records topology, stride, base vertex, start index and index count in that order. Neither draw may be filtered out. At frame 250 only 2,370 main depth pixels differed, down from 474,171 in F and G. Yet only five of the 78 raw targets matched between M and N. The full route CSV matched across all four launches. This isolates an independent draw and shading problem.

K and L used the reference branch of the grass scheduler. That revision also added an unintended 15-frame delay to the ordinary branch. Use `cb1cea748` or later for normal play checks. M and N included the correction. None of these pairs establishes a tolerance.

## Dynamic controls

O and P at `b772d03af` used deterministic skeleton bounds updates. The route remained byte-identical. Their shadow totals were 5,581 and 5,579. The two unmatched main far draws still carried the 744 and 156 index counts. After seeding crow flight and animation per gameplay object, the [Q through T controls](../evidence/2026-12-13-n0-dynamic-controls.json) matched all ten issue lists, including supported transforms and both opaque view histories. Each run submitted 1,506 opaque and 5,583 shadow draws at frame 250. All 510 missing-leaf shadow records agreed on ordered topology, stride and draw range within each pair.

S and T at `f016aaf81` added a dynamic trace. Of 169 dynamic opaque draws and 510 dynamic shadow draws, 12 had 744 indices and 12 had 156. The trace identified all 24 as parts of the crow model. The ordered geometry ranges and model digests matched across the pair. However, the trace also detected different world matrix fingerprints on seven opaque and fifteen shadow records. Six continuous LOD values differed even where the selected index ranges matched. The trace in this version identifies models and transforms only. It cannot disambiguate colocated copies of the same model.

Reject S and T. At frame 80 the main sorted pass submitted 18 and 19 draws. A separate diagnostic profile with particle rendering disabled (SHA-256 `e75004c2c54a577a632fca5b6a342e11f4bfd426b65b041d171b1481288d51a7`) still produced 19 and 18. The primary profile keeps particles on. At frame 1,775, S and T had equal main depth and velocity. All 459,272 changed G-buffer position pixels differed by exactly one code in the packed hemisphere-lighting field. The other bits agreed. Check the packed fields independently before interpreting floating-point differences as geometry errors.

## Draw-time vertex layouts

The [five-frame inventory](../evidence/2026-12-13-n0-layouts.json) at `491cb4f1e` measures what the R4 backend used for 34,941 render calls in U. It contains all 16 distinct vertex declarations with byte strides and offsets, component formats, semantics, vertex or instance class and step rate. Per-view layout totals matched the independent pass counters in every frame. There were no unknown layouts, bad elements or invalid contexts. This sample establishes coverage. Pair checks still need the same inventory on the accepted revision.

- The position-only 12-byte stream accounted for 19,290 calls. Two instanced declarations used an 80-byte second stream with a step rate of one. Their first streams used 32 bytes for 7,376 calls and 24 bytes for 108 calls. Distinct layouts can have the same stride.
- Of 34,941 calls, 34,719 were inside named recording scopes. All 222 outside them were immediate-context, outside the two world views, and used a single 28-byte screen-space layout with transformed position, packed colour and two texture coordinates. Their counts were 44, 44, 44, 43 and 47. This establishes their geometry format without attributing individual UI widgets.
- The [adapter](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/dx12-native-level/ogsr_engine/Layers/xrRenderPC_R4/r4_layout_adapter.h) normalizes R4 declarations into [portable layout records](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/dx12-native-level/ogsr_engine/Layers/xrRenderPC_R4/r4_layout_inventory.h). Compare layouts by content. First-seen ordinals across concurrent contexts can differ. The label `c4u8` describes four normalized bytes and cannot distinguish two source declarations lowered to that same format.

## Repeated recording order with different images

The [four order controls](../evidence/2026-12-13-n0-order-controls.json) at `ebb904f81` used the full TAA profile, a pinned visual prefetch file, the same route and a separate T3 lease per replay. The reference mode now seeds particle updates per effect, position and simulation step. This changes their random stream, including possible seed sharing for identical colocated effects. The normal renderer retains its original random source. Use the reference runs only for correctness.

In AA/AB and AC/AD the [pass checker](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/dx12-native-level/tools/renderer_research/pass_inventory) matched per-context recording order, counts and layouts. The five frames had 34,940 backend calls in each run. The [batch checker](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/dx12-native-level/tools/renderer_research/batch_inventory) matched 7,376 ordered tree batches with 19,692 instances and 102 sorted items. One sorted item in each pair had a different sort key and a 1 mm translation change without a change in rank. All 5,824 progressive tree selections per run agreed with the on-disk window tables. The tree digest covers the four float4 instance attributes consumed by the declaration. Sorted items without object or model metadata keep explicit unknowns.

At frame 250 the ordered issue and snapshot files and the level checks matched. The [dynamic checker](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/dx12-native-level/tools/renderer_research/dynamic_inventory) found 14 records with different transforms in AA/AB and zero in AC/AD. Even AC/AD had 21 changed main-depth pixels at both 250 and 251, near the head of an outdoor NPC. In AA/AB at frame 1,775 the packed hemisphere-lighting value changed by one code in 459,272 pixels, with equal depth and velocity. After UI composition 476,700 pixels differed. Keep these pairs out of tolerance calibration. No image acceptance follows from matching recording order.

## What each view carries into the next frame

The [history controls](../evidence/2026-12-13-n0-history-controls.json) at `ebb904f81` used offset 200 for AA and AB, then 201 for AI and AJ. The recorder takes one complete two-view snapshot per launch. Offsets are relative to the stationary replay marker at play 50. The four route CSVs matched byte for byte. Main TAA history out at 250 equalled history in at 251 **within every launch**. The different launches can still disagree on history pixels.

Both frame-251 old view matrices matched the frame-250 view. The current main and scope projections differed. Both old projection slots at 251 contained the **main** projection from 250. This agrees with [the saved camera](../../../ogsr_engine/xr_3da/device.cpp#L116) and the [PiP setup and restore](../../../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L865). PiP writes neither velocity nor TAA history in this profile. Preserve that distinction when comparing the two views. The captured old slot cannot demonstrate an independent scope history. Require separate current and previous scope transforms before enabling any temporal consumer there.

AI and AJ agreed on issue, pass, tree, sorted-item and level identities. The dynamic transform check failed on the PiP opaque list and PiP far cascade. Four separate diagnostic replays at `b914ceeb8` tested waiting for physics and network updates before rendering. The alternating prop transforms and indoor hemisphere-lighting variation persisted. The wait was removed at `30ace961a`.

## Walk phase and indoor lighting

The [gait controls](../evidence/2026-12-13-n0-gait.json) added `-r4_hemi_trace` to the same full-profile replay. At `3c304c7d1` both runs began the first walk in phase zero. At device frame 1,837 (play 1,440) AO chose phase zero and AP chose half a cycle. The [actor animation](../../../ogsr_engine/xrGame/ActorAnimation.cpp) used a shared random draw to choose the starting foot. Camera and actor positions still agreed exactly. At 1,838 the actor's animated bounds and [lighting sample point](../../../ogsr_engine/Layers/xrRender/LightTrack.cpp) diverged. The first sky-ray disagreement appeared at 1,871. There were 36 different sky masks, then 344 differences in the logged smoothed lighting. At 2,172 (play 1,775), 459,272 pixels differed only in the packed hemisphere-lighting code.

The reference-only change at `019d396d1` uses the launch seed, actor ID and frame for the same two choices. AQ and AR at `82b0dc62b` chose phase 0.5 at both movement starts, matched all 2,269 logged lighting samples and produced identical indoor images. AS and AT repeated that indoor result without the trace. All four had sound enabled. All 679 dynamic matrices, identities, ranges and continuous LODs at frame 250 matched. At 251 in AU and AV, six records belonging to one object differed by 0.141 mm in translation, 0.000349 or less per basis element and under 0.000001 in continuous LOD. Selected geometry agreed. Keep these full-precision measurements separate from the three-decimal debug text.

## Same draw counts, different tree order

At `c8db5252f` the reference clock also drove emitter timing and sound event pulses. Hardware audio remained enabled. The [six sound-enabled runs](../evidence/2026-12-13-n0-tree-order.json) matched the route. Across AW, AX, AY and AZ the ten issue lists and snapshot summaries at 250 were byte-identical. All six pairings agreed on pass counts, per-context recording order, vertex layouts and level identities. **Three pairings failed the tree check.** AZ, BA and BB used one tree order and AW, AX and AY used another. This is a reason to compare across pairs.

In the main view at frames 80, 250 and 251, context 9 swapped two entire groups. Shader 505 accounted for 91 batches and shader 510 for 19. The same 110 batches occupied main-view positions 107 through 216, zero-based, with identical records within each group. Sorting a dump would conceal that failure. Keep the original order in the checker. The [R4 graph](../../../ogsr_engine/Layers/xrRender/r__dsgraph_render.cpp) initially enumerates pass keys ordered by resource addresses and sorts by screen-space area. Ties need a stable rule during reference recording.

BA and BB at 251 agreed on tree order. They still had different world matrices for three objects. The largest translation difference was 10.2453 mm on object 8455. The other two changes were at most 0.00151 mm. No geometry window, object ID or order changed. None of these six launches qualifies as the final reference.

The AY/AZ swap coincided with 1,221, 1,204 and 1,253 changed main G-buffer colour pixels at 80, 250 and 251. All three rectangles were in the upper portion of the image. At 800 and 1,775 that target matched. No numerical image allowance can override this ordering failure. The [strict batch check](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/dx12-native-level/tools/renderer_research/batch_inventory) rejected AY/AZ on all three frames even with allowances for continuous sorted-item keys and positions.

Object 8455 has multiple models under the same owner ID. The root transform was identical. The largest displacement was on an attached visual in the PiP opaque list, with a much smaller displacement in the other view. The [per-object checker](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/dx12-native-level/tools/renderer_research/dynamic_inventory) rejected all six affected entries when tested with allowances for the other two IDs only. Every unlisted owner must retain the exact matrix words and continuous LOD bits.

A separate `c8db5252f` control used only `-immersion_sim` with Cordon, without the reference or renderer diagnostics. The clock started at 9,109 ms and advanced 2,211 fixed ticks including settle and flash. All 1,911 route rows passed the single-run validator. The engine reported 2,269 TAA passes, zero other AA passes and exit 0. The private log SHA-256 was `2ba4663ea1e325cc3fa2468c0c588edff7a4ed64c759b5bbe9d8a998e222988b`. This checks the independent clock mode only.

## Repeatability at b8377d682

The [reference change](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/b8377d682) breaks equal static pass screen-area ties by the order in which traversal created the groups within that context. The default path keeps its original sort. The tie explanation comes from source inspection. The earlier capture did not log the two area values. The observed result is that every tested pair now agrees on all 7,376 tree batch identities, instance payload digests and per-context ordinals. The AY/AZ control still fails.

### How the limits were chosen

Four launches at offset 200 and four at 201 gave six pairings at each offset. The [first proposed gate](../evidence/2026-12-13-n0-first-gate.json) failed on fresh runs BK/BL and BM/BN. Both produced a 17-code PiP D24 difference at 251. BK/BL changed 144 main depth pixels at 800. Unprojection put 126 of those near the outdoor NPC around (−166.72, −19.03, −147.65) and 18 near (−189.70, −19.21, −146.20). BM/BN also exposed moving attachments on owners 8430 and 8455. The failed pairs became calibration data. They earn no independent validation credit.

The second proposal passed BO/BP. BQ/BR failed in the PiP view. The transform of the visual at draw ordinal 28 on owner 8455 repeated the two BA/BB states in reverse order. Its displacement reached 10.2453 mm at 251 while the owner root stayed fixed. That pair also produced nine image metric failures, including a change in 25 PiP depth pixels and a larger scope-colour difference. Both pairs were moved into calibration. The [failed-gate record](../evidence/2026-12-13-n0-first-gate.json) retains the prior bound-file hashes and failures.

The [final calibration](../evidence/2026-12-13-n0-calibration.json) includes 16 pairings from 16 launches. All camera and actor comparisons use the [zero-drift route profile](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/dx12-native-level/tools/renderer_research/route/profiles/cordon-zero.json). Require exact route bytes, object and geometry identity, selected windows, fallback counts, per-list order, recorded pass order per context, layouts, TAA phase and reset state. Keep missing material information explicitly unknown. No sample alignment, reordering or pixel mask is allowed.

- **[Images](../evidence/2026-12-13-n0-images.json).** For each view, stage, role and numeric group take the largest measured maximum absolute error, mean absolute error, 99th percentile and changed-pixel ratio across frames and pairs, independently. Leave zero exact. For each positive peak round twice that peak up to a power of two, capped at 1 for UNORM maxima. This gives a reproducible allowance for sparse changes at moving edges. Both main and PiP G-buffer colour allow a maximum error of 1.0, the full UNORM range. Their mean error must stay at or below 2⁻²⁰. At 2560×1440, at most 225 main pixels and 56 PiP pixels may differ. All four limits apply together, with zero change threshold. Large position maxima include the packed hemisphere and material field interpreted as a half float. They cannot be interpreted as metres. Depth is checked independently. Stencil and every 99th percentile remain exact. The intermediate main colour after combine2 allows 3.125% changed pixels, subject to a mean error of at most 2⁻¹⁹ and an exact 99th percentile. The final surface permits at most 3,600 changed pixels out of 3,686,400, mean absolute error at most 0.000001908 and maximum error at most 0.25 in normalized units. Calibration peaked at 1,527 changed pixels and 23 codes on that surface.
- **[Transforms](../evidence/2026-12-13-n0-matrix.json).** Only the four measured owner IDs receive exceptions. For each metric use 1.25 times that owner's measured maximum, rounded to five significant digits. This leaves a small margin around the observed range without applying one object's displacement to the entire scene. Only owner 8455 permits up to 12.807 mm. This exception applies to every visual belonging to that owner, including its root. The other three owners allow at most 0.177 mm. Unlisted matrices and LODs are bit-exact. Check the exact affine column, model digest, selected ranges, identity and order even for those four owners.
- **[Sorted items](../evidence/2026-12-13-n0-sorted.json).** Use the image rounding rule for the continuous sort key and maximum per-axis translation, which is printed to three decimal places. Limit changed items to twice the observed count. Require exact rank, identifiers, item draw counts and complete coverage of the sorted scopes. Independently reconcile the instanced tree count with the two-stream 32/80-byte layouts.
- **Negative controls.** The revised image gate rejected the earlier AO/AP indoor lighting disagreement with 31 failed metric checks across the sample, including pre-present mean and 99th-percentile failures at 1,775. AY/AZ still fails ordering. The controls above also cover invalid sectors, truncated data and unauthorised owner drift.

### Independent holdouts

The [holdout record](../evidence/2026-12-13-n0-repeat.json) covers four fresh launches after the final freeze. All 20 launches matched the entire route file and the recording digests. Both holdout pairs passed the complete numeric gate with zero warnings and two documented PiP velocity absences. Of 78 applicable images per pair, 57 were byte-identical in BS/BT and 42 in BU/BV. The largest numbers of changed pixels before present were 1,159 and 1,018 at frame 800. The maximum main depth counts were zero and 19. The maximum PiP depth counts were 17 and zero. The indoor frame matched in both pairs. History continuity and both previous-matrix slots matched the checks above. The ordinary smoke with the same executable passed the 256-sample legacy check without reference switches. No native renderer has been compared.

These limits apply to the pinned Cordon profile and the five specified frames only. Refuse an out-of-envelope R4 control before assessing another renderer. Any new calibration needs fresh holdouts and a separate record of its failures. The adjusted clocks, seeds, tie-breaks and synchronous readbacks make this build unsuitable for performance measurement.

### Reproduction

Use the native checkout. Stage the [pinned inputs](../evidence/2026-12-13-n0-inputs.json), visual prefetch file and [replay](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/dx12-native-level/tools/renderer_research/route/fixtures/cordon.imr) in a disposable GA installation. Use the [fixed-clock arguments](../evidence/2026-12-13-n0-reference-clock.json) with the full capture options. Use a fresh private output directory on each launch. Each invocation needs its own [T3 lease](../../DX12_NATIVE_PLAN.md#t3-test-mutex), including exit and restoration. Offset 200 captures play frame 250. Repeat with offset 201 for play frame 251. Keep simulation, audio, particles and weather enabled. Expect 1,911 route rows and 2,269 main TAA passes. Reject log errors, query timeouts, an unexpected active renderer, upscaler, clock, profile, route digest or frame count, and any unaccounted diagnostic loss.

The selected frames under `-r4_pass_inventory` also emit `R4LAYOUT`. With the ordered snapshot and `-r4_level_inventory` enabled, check `DYNINV` and `DYNMAT` at the selected offset and `TREEINV` and `R4SORTINV` across the five frames.

Run the following offline from the native root using PowerShell 7.4 or newer. The image comparison uses Python 3.11 with NumPy. In a virtual environment with NumPy installed, replace `py -3.11` with `python`. Set `$left` and `$right` to the two logs, `$routeA` and `$routeB` to their route CSVs, and `$dumpA` and `$dumpB` to their raw directories. Use a single offset per pair. Require exit zero for every check.

```powershell
$base = 'tools/renderer_research'
$ev = 'docs/renderer/evidence/2026-12-13-n0'
$frames = '80,250,251,800,1775'
$PSNativeCommandUseErrorActionPreference = $true
$ErrorActionPreference = 'Stop'
python -B "$base/route/route_validator.py" $routeA $routeB --profile "$base/route/profiles/cordon.json" --portal "$base/route/portals/l01_escape_portal39.json" --tolerances "$base/route/profiles/cordon-zero.json"
foreach ($tool in 'issue','snapshot') {
    $options = @()
    if ($tool -eq 'issue') { $options = @('--mode','ordered') }
    $a = python -B "$base/overlap/$tool.py" $left @options
    $b = python -B "$base/overlap/$tool.py" $right @options
    if (($a -join "`n") -cne ($b -join "`n")) { throw $tool }
}
python -B "$base/level_inventory/level_inventory.py" $left --pair $right
python -B "$base/pass_inventory/pass_inventory.py" $left $right --frames $frames
python -B "$base/batch_inventory/batch_inventory.py" $left $right --frames $frames --sorted-tolerances "$ev-sorted.json"
python -B "$base/dynamic_inventory/dynamic_inventory.py" $left $right --require-matrices --object-tolerances "$ev-matrix.json"
py -3.11 -B "$base/attachments/attachment_compare.py" --a $dumpA --b $dumpB --expect "$base/attachments/cordon.json" --require-full-gate --require-same-phase --tolerances "$ev-images.json"
```

Check within each launch that every TAA output equals its saved history and that the history exported at 250 is exactly the input at 251. Compare the old matrices at 251 against the main matrices at 250 as described above. Keep the two current projections distinct. The image tool checks FNV-1a by default. For the recorded runs a separate compiled reader verified every unpadded length and FNV-1a before accepting results, so the numerical pass could skip the slower Python checksum loop. Raw SHA-256 values remain in the private reports.

## Pass and service inventory

The [machine-readable inventory](../evidence/2026-12-13-n0-inventory.json) lists all 59 observed scope names, all 16 vertex layouts with stream strides and step rates, and the per-frame call counts. Each scope has separate own-draw totals for main, PiP and work outside both views. The last column counts scope entries. A scope can execute without issuing a draw. The frame records digest the ordered names, nesting, own and inclusive counts separately by recording context. Timing and cross-thread interleaving have no role in the digest. This is CPU recording order. An execution trace would be needed to establish GPU scheduling across command lists.

The five frames covered 34,940 backend render calls. Of these, 222 fell outside named scopes. They all used the transformed 28-byte screen layout outside the world views. Attribution stops at that layout and view boundary. The 102 strict-sorted items accounted for all draws in their scopes. The 7,376 tree batches matched the instanced 32/80-byte stream totals and contained 19,692 instances over 37 level shader IDs. All 5,824 progressive tree batches matched a legal window in the referenced level geometry.

| Play frame | Main | PiP | Outside views | Total calls | Tree batches | Sorted draws |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 80 | 5,905 | 0 | 44 | 5,949 | 1,334 | 19 |
| 250 | 5,904 | 4,109 | 44 | 10,057 | 2,018 | 25 |
| 251 | 5,911 | 4,109 | 44 | 10,064 | 2,018 | 25 |
| 800 | 5,605 | 0 | 43 | 5,648 | 1,197 | 24 |
| 1775 | 3,175 | 0 | 47 | 3,222 | 809 | 9 |

The last two columns are subsets of the total calls. The table below describes each ordered sample separately. The counts agreed across both frames.

### Ordered control at 250 and 251

| List | Submitted | Captured directly | Instanced | Other visual type | Dynamic | Accumulation |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| PiP and main opaque | 1,506 | 877 | 319 | 141 | 169 | 0 |
| Three cascades per view | 5,583 | 3,264 | 1,359 | 442 | 510 | 8 |

These are diagnostic fallback categories. The original R4 draw still runs once. The caster recorder labels the 510 dynamic submissions `missing` because they lack a static leaf. The dynamic trace reconciles each with the corresponding cause bit, ordinal and range. The 679 dynamic submissions have model digests, gameplay IDs and full world matrices. Their material slots remain unknown. The eight accumulation records carry no stable resource identity. Keep both gaps explicit in later comparisons.

The level records identified 4,724 submissions with 324 distinct level shader indices. Their visual headers, shader names, buffer bounds and progressive windows matched the decoded level. The other 2,196 level records cover instancing, dynamic casters and accumulation. The 169 dynamic opaque draws have a separate list. The 37 tree shader indices are disjoint from the 324 in the level records, giving 361 distinct indices across the two samples. N2 and N4 still need to resolve the actual material dependencies and bound shader permutations. This inventory establishes the R4 workload and fallback totals only.

### Service ownership

| Observed or source-verified responsibility | Native requirement |
| --- | --- |
| Renderer selection, adapter, device and swap chain, window changes, presentation, debug reporting and teardown | N1 establishes native ownership. N8 must remove every legacy dependency from the native path through shutdown. |
| Resource manager, streams, mesh buffers, shader compilation, textures and state caches | N2–N4 share source descriptions and stable identities. Each backend owns its resources, descriptors and pipeline state. |
| Camera and sector, portals, HOM, graph traversal, occlusion queries, deferred recording and shadow lists | N3 and N7 preserve both views and all ordered lists. Account for each fallback before claiming native coverage. |
| Sky, lighting, foliage, animation, HUD geometry, transparencies, particles and effects | N5–N7 cover the active profile and conditional effects whenever present. A zero-draw scope alone cannot prove coverage. |
| TAA, postprocessing, scope lens, HUD, UI, ImGui, resize, reset and recovery | N8 owns full-profile acceptance. Include all pre-present work, menus, errors and a manual play session. |
| Input, scripts, physics, audio and game simulation | Keep the engine services available. Reference clocks and seeds are diagnostic controls. Run ordinary gameplay separately. |
| Tracy and optional capture tools, vendor upscalers, frame generation, overlays and injectors | Excluded from the acceptance profile. Diagnostics can run separately. Module presence alone cannot identify an active backend. |

The service map combines the startup and frame source audit above with module sampling and observed recording scopes. Unseen weather, menus, cuts and device recovery require additional tests. Keep R4 as the default. Neither this inventory nor the [repeatability test](../evidence/2026-12-13-n0-repeat.json) earns native rendering credit.
