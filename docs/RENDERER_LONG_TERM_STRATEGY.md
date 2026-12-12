# What would a new renderer let OGSR do?

**Long-term D3D12 and Vulkan investigation · 12 December 2026 · [Issue #7](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/issues/7)**

**Author and lead researcher — GPT-6.3 Astra (Codex, high reasoning).** I reviewed the engine and upstream implementations, wrote and ran both probes, analysed the captures and made the recommendations. No additional models ran for this follow-up. The [D3D12](DX12_RENDERER_ASSESSMENT.md) and [Vulkan](VULKAN_RENDERER_ASSESSMENT.md) reports give the provenance of the earlier work, including the preliminary Savant assessment and the Opus and Neon reviews.

## Decision

**Start a small renderer redesign on D3D11. Keep a native backend conditional.** The most valuable change would be to describe the world once and let several views select work from it. R4 currently mixes that selection with drawing, mutable camera state and resource ownership. Separating them would help scopes, vegetation, shadows, temporal effects and future secondary cameras even if the fork never changes API.

The strongest strategic case for a native backend is **a persistent GPU scene used by several passes**. If dense levels, longer draw distances or multiple views are priorities, the GPU could select geometry and build variable-length draw lists without asking a CPU thread to submit each surviving draw. Both APIs support this design. A second credible case is a specific feature such as ray-traced visibility or a supported native Linux renderer. Each deserves its own acceptance test even if a like-for-like port saves zero milliseconds.

| Project priority | Where I would invest | What would change the decision |
| --- | --- | --- |
| Current Windows fork, PiP quality and smoother delivery | D3D11 pass and view isolation, measure the [AA handoff in #4](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/issues/4) | A recurring stall, a quality target missed on D3D11 or an effect chain that repeatedly crosses APIs |
| Larger scenes with dense foliage, many casters and higher CPU draw cost | One common scene representation, then a **D3D12-first** GPU-driven trial on Windows | The best batched D3D11 control fails at the desired density and the native trial meets the budget |
| Native cross-platform product or shared renderer maintained with another project | **Vulkan-first** trial on the actual target OS, plus a Windows control | A named platform, hardware floor, feature list and people to maintain it |
| Broader lighting and material rewrite | Establish the content contract and compare one slice with OpenXRay | A supported path through real game and mod assets, including fallback materials |

My judgement changes in one important way from the earlier reports. **A cheap #4 round trip would settle only the handoff question.** It would leave the case for higher scene complexity, new effects and portability open. Conversely, an expensive handoff alone cannot justify rewriting materials and visibility.

The engine references below use `pip-dlssg` at [eddd7faef](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/eddd7faef2cf48f5116d0466bb6e885572dcac39). Short source paths start at `ogsr_engine/Layers/`. Measurements from the separate optimization branch are labelled explicitly. No production code changed. All proposed gains, planning allowances and decision thresholds are unverified until tested in the game.

## 1. Where the next optimization might pay off

### New analysis of eight existing captures

I reprocessed the 12 December GA `test` runs from `pip-scope-optimization`, round 10 executable SHA-256 prefix `54e1e2fe339fa88d`. This is a fixed village view, with three counted segments per mode. It is separate from the shipping branch and from the older captures in the first report. I used the raw frame logs and CPU/GPU exports. No new gameplay run was made.

For each PiP GPU interval I matched the three inner GPU zones by timestamp, checked order and containment, and measured the time **from the end of the G-buffer marker to the start of the local-light marker**. This isolates an interval obscured by the earlier aggregate tables. The last column is a CPU measurement on a separate timeline.

| Option disabled, or control | GPU samples | Added frame ms | GPU PiP ms | G-buffer | Between markers | Lights | Combine | CPU sun ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| All enabled | 8,095 | 1.493 | 1.655 | 0.210 | 0.746 | 0.459 | 0.217 | 0.717 |
| Lens bounds and dependent work | 6,865 | 3.100 | 3.689 | 0.717 | 1.157 | 1.212 | 0.559 | 0.260 |
| Direct combine | 8,309 | 1.669 | 1.928 | 0.208 | 0.793 | 0.530 | 0.373 | 0.697 |
| Detail culling | 8,212 | 1.489 | 1.726 | 0.208 | 0.826 | 0.460 | 0.209 | 0.670 |
| Light faces | 8,167 | 1.531 | 1.720 | 0.207 | 0.793 | 0.463 | 0.235 | 0.699 |
| MRT trimming | 8,158 | 1.522 | 1.760 | 0.228 | 0.805 | 0.473 | 0.225 | 0.686 |
| Dead work elimination | 8,395 | 1.602 | 1.860 | 0.208 | 0.854 | 0.530 | 0.245 | 0.676 |
| Sun frustum | 8,682 | 1.465 | 1.586 | 0.220 | 0.768 | 0.392 | 0.182 | 0.608 |

All times are means in ms. Added frame time is counted PiP-on minus counted PiP-off. The GPU and CPU exports include uncounted work, so their means cannot reconstruct that difference. The GPU columns omit the small intervals before, between lights and combine, and after the named zones. In the control the first of those averaged 0.023 ms. Each option has only one run. Thousands of adjacent frames do not make thousands of independent experiments.

**Three consequences for the design**

1. The control averaged 6.820 ms off and 8.313 ms on. The 1.606 ms increase with lens bounds disabled exceeds the bench's 0.461 ms combined segment-range threshold. The other six changes were within their respective thresholds. This heuristic does not establish statistical significance. The large change includes dependent optimizations. It strongly favours reducing work before submission and preserving the tight path during any rewrite.
2. **45.1% of the control PiP GPU interval lies between the markers** (0.7461 / 1.6553, median interval 0.7117 ms). At the local round 10 source revision `6c1fbddec`, `xrRenderPC_R4/r4_R_render.cpp:374–592` includes later scene geometry, details, conditional depth copy, wallmarks, rain, sun and emissive work there. The interval can include idle time. CPU sun time actually rises as the GPU interval falls when tight bounds are enabled. The data cannot tell us how much belongs to sun rendering, a worker join or GPU starvation. Add individual GPU timestamps and correlate queue gaps with cascade worker completion before investing in shadow caching or async compute.
3. At 8.313 ms, a 5% frame-time target is 0.416 ms. Even eliminating the **entire** marked 0.210 ms PiP G-buffer GPU interval in isolation falls short under a serial, otherwise unchanged model. Geometry work may also reduce main-view, shadow and CPU costs. Measure those separately. A benchmark confined to the scope G-buffer would miss most of the strategic case.

The optimized source also conditions the tight path on matching target sizes (`xrRenderPC_R4/r2_R_calculate.cpp:733–741` at `6c1fbddec`). Test native scale and sub-native AA separately. Log the actual fallback rate and sampled rectangle. Comparing a tight native view to a scaled view on the fallback path can easily reverse an API comparison.

## 2. What these two adapters actually expose

I built and ran [caps.cpp](../tools/renderer_research/caps.cpp) in Windows x64. It queries D3D12 devices and Vulkan physical-device features, with no window or command submission. I matched the adapter LUID bytes within the run. DXGI exposed four NVIDIA entries with the same description. Only one matched the Vulkan device. Counting the other entries as separate hardware would inflate the sample.

| Reported capability | GeForce RTX 3090 | Integrated AMD Radeon Graphics |
| --- | --- | --- |
| D3D12 shader model queried up to 6.6 / resource binding tier | 6.6 / 3 | 6.6 / 3 |
| D3D12 view instancing / variable rate shading | Tier 3 / Tier 2, 16 px tile | Tier 1 / Tier 2, 8 px tile |
| D3D12 mesh / DXR / sampler feedback tiers | 1.0 / 1.2 / 0.9 | 1.0 / 1.1 / 1.0 |
| Vulkan API / raw driver version | 1.4.351 / `0x9a4a8000` | 1.4.315 / `0x800161` |
| Vulkan multi-draw, count buffer, first instance, draw parameters | All reported | All reported |
| Vulkan runtime descriptor arrays, non-uniform sampled images, sampled-image update after bind | All reported | All reported |
| Vulkan multiview including GS and tessellation, mesh shader, ray query, attachment shading rate, EXT device-generated commands | All reported | All reported |
| Vulkan `VK_EXT_descriptor_heap` feature | Yes | No |

These are advertised capabilities. A Vulkan feature still needs device enablement and dependencies, valid pipelines and sufficient descriptor limits. The probe checks only selected bits. It does not establish usable throughput, available memory, supported FG, the target mod population or discrete Radeon performance. A missing D3D12 output field indicates a failed query. Vulkan extensions omitted by the driver yield false in the probe.

**Consequence.** Start with indexed draws and a material table. The two devices support a common approach without requiring the new [Vulkan descriptor heap extension](https://docs.vulkan.org/guide/latest/descriptor_heap.html). Keep the underlying descriptor representation private to each backend. Even these two devices disagree on [D3D12 view instancing tiers](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/ne-d3d12-d3d12_view_instancing_tier) and [sampler feedback restrictions](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/ne-d3d12-d3d12_sampler_feedback_tier). One universal high-end preset would hide meaningful differences.

## 3. Treat the world as persistent data

### The first useful rewrite

R4 already groups draws. [Static and dynamic submission](../ogsr_engine/Layers/xrRender/r__dsgraph_render.cpp#L14-L206) applies shaders, state and textures per pass, sorts static work by projected area, and calls the visual to finish each draw. [The build path](../ogsr_engine/Layers/xrRender/r__dsgraph_build.cpp#L322-L417) also handles discard, distortion, wallmarks, emissive geometry and priority. A single material can contribute to several lists. Re-sorting every object by texture could lose early depth rejection or break ordering while duplicating existing grouping.

A practical starting point exists. [Fvisual](../ogsr_engine/Layers/xrRender/FVisual.cpp#L40-L90) already records ranges within shared geometry and may carry separate fast geometry. [FProgressive](../ogsr_engine/Layers/xrRender/FProgressive.cpp#L65-L86) selects a sliding index window from LOD and switches ranges for fast geometry. Capture these facts once. Preserve that LOD rule before considering a new mesh format.

| Lifetime | Suggested record | Consumers |
| --- | --- | --- |
| Level or asset | Stable ID with generation, local bounds, vertex format, pool and index ranges, fast range, LOD windows, material and pass eligibility | Main, scope, shadow casters, later acceleration structures |
| Simulation frame | Current and previous transforms, skeleton palette reference, deformation version, wind, material overrides and dirty ranges | All passes drawing the same simulation instant |
| View | Matrices, jitter, previous matrices, viewport, render and display sizes, lens bounds, sector candidates, LOD policy and history generation | View-specific selection and effects |
| Pass and view | Ordered buckets, visible IDs, selected ranges, counters, input/output versions and fallback list | D3D11 reference or native submission |

Use a CPU snapshot first. Keep legacy visual calls for unknown materials, transparent sorting, HUD, particles and rare vertex formats. Measure how often those fallbacks split a batch. Preserve ordering between fast and legacy paths wherever blending, equal-depth tests, stencil, decals or side effects require it. A fast path covering 90% of triangles could still miss most CPU work.

**Count the real opportunity.** For each view and pass log candidate and visible IDs, draws, instanced draws, triangles, upload bytes and CPU time. Then calculate three counts on the same captured order.

- `D` is the existing draw count after engine grouping.
- `B` is the number of compatible runs with the same pipeline state, target format, topology, geometry pools, resource bindings and ordering constraints. Exclude constants only after moving them into indexed records.
- `M` repeats the count with eligible texture and sampler choices in a material table. Keep incompatible blend, depth, shader, vertex and stencil state separate.

`D − B` estimates submissions that could be combined without bindless textures. `B − M` isolates how much additional grouping texture indirection could buy. These counts predict neither GPU work nor milliseconds. Also calculate the result with allowed opaque reordering and measure overdraw. If `D` is already close to `M`, investigate CPU traversal or GPU shading before replacing the binding system.

### What changes at the API boundary

[D3D11 indirect indexed drawing](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/nf-d3d11-id3d11devicecontext-drawindexedinstancedindirect) permits GPU-generated arguments. Compute can compact visible instance IDs into one list per compatible mesh and material. A CPU loop still issues calls for the bins. A small fixed set of heavily instanced bins can be a good D3D11 solution.

[D3D12 indirect drawing](https://learn.microsoft.com/en-us/windows/win32/direct3d12/indirect-drawing) allows a command signature, GPU count and multiple commands, including optional root values and vertex/index buffer changes. Other state is inherited. [Vulkan indexed indirect count](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdDrawIndexedIndirectCount.html) consumes a GPU count and uniform records. Use shared geometry buffers and an explicit mapping to draw data. Check `multiDrawIndirect`, `drawIndirectCount`, `maxDrawIndirectCount`, shader draw parameters and nonzero first-instance support as used. Treat [EXT device-generated commands](https://docs.vulkan.org/refpages/latest/refpages/source/VK_EXT_device_generated_commands.html) as a later alternative if pipeline switching remains expensive.

For the comparison, use five 32-bit fields per draw (index count, instance count, start index, signed base vertex and start instance), plus a separate visible-ID stream. Do not equate the APIs' instance-ID semantics. Test nonzero base instance, multiple instances and a second indirect call with a nonzero argument offset using a shader that writes the chosen object ID. A per-instance input stream is one way to carry explicit IDs. A native custom signature would need a separate control.

**Check the NVRHI fallback.** I checked the fork pinned by [OpenXRay PR #2187](https://github.com/OpenXRay/xray-16/pull/2187). The [public method](https://github.com/OpenXRay/NVRHI/blob/1f503c0e06465025b73e6357f7b7ea82a710555c/include/nvrhi/nvrhi.h#L3483-L3500) looks portable. [D3D12](https://github.com/OpenXRay/NVRHI/blob/1f503c0e06465025b73e6357f7b7ea82a710555c/src/d3d12/d3d12-graphics.cpp#L596-L614) and [Vulkan](https://github.com/OpenXRay/NVRHI/blob/1f503c0e06465025b73e6357f7b7ea82a710555c/src/vulkan/vulkan-graphics.cpp#L726-L745) consume the count buffer. [D3D11](https://github.com/OpenXRay/NVRHI/blob/1f503c0e06465025b73e6357f7b7ea82a710555c/src/d3d11/d3d11-graphics.cpp#L402-L423) ignores its offset and loops to the maximum. Reusing the previous frame's tail can draw stale objects. In a reference implementation initialize every unused record to a valid zero-instance draw or keep CPU-known bins. Test a full buffer followed by one visible object and then none. Verify the ID buffer and submission count. This is a risk for a future integration. The current R4 build does not use this library.

### Visibility, grass and skinning

1. **Keep cheap CPU rejection.** [Sector and portal traversal](../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L112-L128) can discard whole regions. Start with its conservative candidates. A GPU pass tests bounds against each view, selects LOD, bins by pass and emits IDs. Place a dependency from compute writes to both indirect argument reads and shader reads. Bound every output. Size for worst-case survivors or draw a conservative fallback on overflow. A counter read back two frames later is useful telemetry and cannot repair missing geometry.
2. **Add hierarchical depth only after frustum-only wins.** Use prior depth as a hint. Retest deferred geometry against a fresh conservative depth pyramid or keep it visible when uncertain. Respect the actual depth convention, near-plane clipping, alpha coverage, camera cuts and moving occluders. Use separate validity per view. Compare the ID and depth outputs against a no-occlusion reference. Meanwhile, [the existing wait loop](../ogsr_engine/Layers/xrRender/r__occlusion.cpp#L153-L179) merits a D3D11 test of delayed results with visible-on-unknown behaviour. Check query retirement and correctness for each caller.
3. **Vegetation is already instanced.** [Trees](../ogsr_engine/Layers/xrRender/FTreeVisual.cpp#L113-L142) and [detail batches](../ogsr_engine/Layers/xrRenderDX10/dx10DetailManager_VS.cpp#L94-L145) upload instance data with discard. Keep stable transforms resident, update dirty ranges and build per-view ID lists. Include wind and bending displacement in bounds. Count alpha-tested pixels and shadow cost. A bandwidth or fill-limited grass field can get slower with extra compaction.
4. **Skin once only when reused.** Compare vertex skinning to a compute pass writing current and previous deformed vertices for the subset seen by many views or cascades. Charge the output bandwidth, barriers and retained previous positions. Keep CPU pose consumers working, including [lens calibration](../ogsr_engine/Layers/xrRender/SkeletonX.cpp#L659-L709). Prefer ordinary skinning for a character drawn once.

There is relevant prior work. [Ubisoft's SIGGRAPH presentation](https://advances.realtimerendering.com/s2015/index.html) describes GPU-driven production pipelines. The [Khronos multi-draw sample](https://docs.vulkan.org/samples/latest/samples/performance/multi_draw_indirect/README.html) shows a smaller fixed-record design with compute culling. OpenXRay has [delayed overflow statistics](https://github.com/OpenXRay/xray-16/blob/af3f3bd1fa6135511fec8897bbad48f7608f05d5/src/Layers/xrRender/GPUCullingManager.cpp#L545-L610), [cluster retesting](https://github.com/OpenXRay/xray-16/blob/af3f3bd1fa6135511fec8897bbad48f7608f05d5/src/Layers/xrRender/GPUCullingManager.cpp#L4318-L4341) and [mesh and vertex fallback paths](https://github.com/OpenXRay/xray-16/blob/af3f3bd1fa6135511fec8897bbad48f7608f05d5/src/Layers/xrRender/FrameGraphPasses/VisibilityPassSetup.cpp#L506-L572). I read that revision without running it. Its compact geometry and material requirements explain why copying the visibility pass into R4 would not suffice.

## 4. Two views of one world

[RenderPipScopePass](../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L410-L567) runs first, changes the projection and culling frustum, calls calculation and rendering, resets contexts and restores state. The projection uses the same view matrix. This offers a better experiment than simply running both passes concurrently.

**Build one conservative candidate set and two visibility masks.** Share asset metadata, frame transforms, deformation and broad spatial queries where the candidate set covers both views. Compute projected area, portal clipping, LOD, material choice, visible lights and occlusion per view. A distant object rejected by the broad view's projected-size threshold may fill pixels in the magnified view. The main view's final visible list is unsafe as the scope's input. Record the intersection and union of IDs both before and after LOD and pass choice. Weight the intersection by vertices, CPU preparation time and eligible draws. This measures how much sharing survives.

**Test shadow reuse as a content-equivalence problem.** R4 already has optional sun and rain reuse, both off by default ([defaults](../ogsr_engine/Layers/xrRender/xrRender_console.cpp#L97-L98), [registration](../ogsr_engine/Layers/xrRender/xrRender_console.cpp#L1014-L1015), [application](../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L446-L489)). Sun generation uses [a saved projection for sharing](../ogsr_engine/Layers/xrRenderPC_R4/render_phase_sun.cpp#L52) and [worker joins](../ogsr_engine/Layers/xrRenderPC_R4/render_phase_sun.cpp#L246-L303). Time the joins before assuming a second cascade draw is the problem.

Local shadows are harder. [Grass participation depends on the view](../ogsr_engine/Layers/xrRenderPC_R4/r2_R_lights.cpp#L3-L14), [projected area affects submission](../ogsr_engine/Layers/xrRender/r__dsgraph_build.cpp#L328-L338) and [atlas regions are repacked and cleared](../ogsr_engine/Layers/xrRenderPC_R4/r2_R_lights.cpp#L180-L239). A matching light ID and tile size cannot prove reuse. First log would-be hits using light transform, projection, resolution, bias, caster IDs, LOD, alpha and deformation revisions, atlas generation and last reader. Compare depth tiles offline. A union of casters can add shadows the reference deliberately omits. Start with stationary lights and invariant static casters. Reject uncertain matches and measure memory held alive per hit.

**Use layered rendering selectively.** [D3D12 view instancing](https://microsoft.github.io/DirectX-Specs/d3d/ViewInstancing.html) and [Vulkan multiview](https://docs.vulkan.org/refpages/latest/refpages/source/VK_KHR_multiview.html) can reduce repeated command setup for compatible views. They still need view-dependent transforms, rasterization, attachments and visibility. Compare two compact lists against one layered draw for geometrically similar views such as selected shadow faces with compatible targets. PiP has different coverage, filtering, LOD and ordering, and the current renderer reuses targets sequentially. Holding both full target sets simultaneously could trade a small CPU saving for much higher memory use.

A longer-term quality feature would be **independent scope reconstruction**. Define a lens-local projection, padded sample footprint, velocity, jitter and history reset on scope changes, FOV jumps, camera cuts, resize and invalid bounds. Validate edge stability and disocclusion before lowering the internal resolution. Preserve the existing [PiP separation from main SSR history](../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp#L101-L151). This is feasible on D3D11. It also makes mirrors, security cameras and other secondary views cheaper to implement later.

## 5. Make pass dependencies explicit before changing queues

The second reusable investment is a small **render graph**. For background, [Frostbite's FrameGraph presentation](https://www.gdcvault.com/play/1024612/FrameGraph-Extensible-Rendering-Architecture-in) describes the pass/resource model. The useful first step in R4 is a log of reads, writes, load requirements and external effects in today's execution order. Run it in validation mode. Require a producer for each read, including the first frame after a reset.

| Resource or effect | Current evidence | Proposed lifetime rule |
| --- | --- | --- |
| Scene colour and scratch | [Distortion and tonemap](../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp#L178-L214) draw to scratch and copy back | Give the result a new logical version. Redirect consumers where legal. Preserve untouched pixels on partial writes and handle fixed-name bindings explicitly |
| Scope image | [Copy or resolve and return](../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp#L223-L266), then [scope compositing](../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp#L297-L326) | Export the scope image until the main reticle has sampled it. Prove matching sizes, filtering and sample footprint before writing directly |
| History, depth and motion | [TAA feedback](../ogsr_engine/Layers/xrRender/RenderTargetPhaseAA.cpp#L17-L30), [temporal inputs](../ogsr_engine/Layers/xrRender/RenderTargetPhaseAA.cpp#L406-L414), [FG export](../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp#L421-L509) | Keep previous and current generations distinct. Extend lifetime through the last external reader, even if the engine has finished submitting |
| Presentation, overlays, timestamps, queries and capture | [Bridge queues and deferred wait](ARCHITECTURE.md#L47-L84) | Mark side effects as graph outputs. A pass without an in-graph texture consumer may still be mandatory |

### Copy elimination, memory and overlap are different experiments

[Scene colour and scratch](../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget.cpp#L237-L295) are RGBA16F. At 2560×1440 one full surface is 28.125 MiB. A full copy accounts for **56.25 MiB of logical reads plus writes**, or about 6.59 GiB/s at 120 real frames/s if executed once every frame. This is a scale estimate. Caches, compression, implementation details and which branches execute determine actual traffic. Timestamp the copy and the replacement shader. Swapping names can remove a copy on D3D11, but two surfaces used as simultaneous input and output still need distinct storage.

D3D11 can pool compatible unused targets. D3D12 [placed resources and aliasing barriers](https://learn.microsoft.com/en-us/windows/win32/direct3d12/using-resource-barriers-to-synchronize-resource-states-in-direct3d-12) and Vulkan [memory binding and aliasing rules](https://docs.vulkan.org/spec/latest/chapters/resources.html) allow more control over reuse between different objects. First compute a lower bound from simultaneously live bytes. Compare it to measured peak committed and resident memory, accounting for alignment, heap or memory type, driver requirements, frames in flight and external allocations. Overlap lifetimes across queues until completion is proven. Begin with transient post effects and exclude exported, temporal and imported resources. Validate with aliasing disabled and poison reused outputs in debug captures.

**Async compute is a scheduling hypothesis.** Try frustum-only selection for the next independent shadow batch while graphics consumes current opaque work. Keep the first implementation on one queue. A depth pyramid needs its producer and a consumer that can wait. AA followed immediately by post effects offers little scheduling freedom. The existing [bridge](ARCHITECTURE.md) already uses two D3D12 direct queues with pacing dependencies. Adding renderer queues can contend with frame generation or increase latency. Measure queue idle intervals, GPU throughput, input-to-display latency and increased live bytes. Reject overlap if it only makes individual timestamps look shorter. [Khronos' example](https://docs.vulkan.org/samples/latest/samples/performance/async_compute/README.html) illustrates dependency placement on a different GPU architecture.

## 6. Which future features justify an explicit API?

### Materials and shader development

The existing [Lua compiler interface](../ogsr_engine/Layers/xrRender/ResourceManager_Scripting.cpp#L528-L580), [blenders](../ogsr_engine/Layers/xrRender/uber_deffer.cpp#L31-L38) and [runtime compile/cache path](../ogsr_engine/Layers/xrRenderPC_R4/r4.cpp#L846-L909) are part of what mods target. Compile their outputs to a versioned pass description. Keep named constants, resource aliases, fixed-function state and stage-specific reflection. Use a known, opt-in material family for the first indexed path. Preserve the legacy path for arbitrary shader substitutions and count how often it is used in each mod.

- **D3D12.** Keep eligible FXC shaders for compatibility and introduce DXC only for new shaders. [Shader Model 6.6 direct heap indexing](https://microsoft.github.io/DirectX-Specs/d3d/HLSL_SM_6_6_DynamicResources.html) is one option alongside descriptor tables. The direct path needs appropriate root flags and shader/resource support. [Wave operations](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/hlsl-shader-model-6-0-features-for-direct3d-12) can reduce atomics during compaction. Compare with a portable group implementation.
- **Vulkan.** Start with [descriptor indexing](https://docs.vulkan.org/samples/latest/samples/extensions/descriptor_indexing/README.html) and reflected SPIR-V. Validate non-uniform accesses, per-stage limits, populated slots and update rules. Only opt into partially bound or variable-sized arrays after checking those features. Never assume a fixed subgroup width. The earlier shader sweep found the same named parameter at different offsets. Sharing semantic names is safer than sharing raw constant buffers.
- **Both.** Give materials stable logical handles. Retire and recycle backing descriptors after all in-flight readers finish. Test unload, level transition, overlay replacement and missing textures. Indexing different textures per lane can increase divergence. Track cache misses and GPU time alongside CPU bind counts.

A curated pipeline manifest can move compilation hitches into loading. Record actual shader combinations, vertex declarations, state, sample count and target formats. Prewarm common cases, test cold and warm starts separately and keep the first-use path for mod variants. Invalidate application keys on source, include, define, compiler and layout changes. Treat [D3D12 pipeline libraries](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12device1-createpipelinelibrary) and [Vulkan cache data](https://docs.vulkan.org/refpages/latest/refpages/source/VkPipelineCacheHeaderVersionOne.html) as replaceable device-specific accelerators. A native backend also creates a new source of stalls if this work is neglected.

### Lighting, geometry and image quality

| Opportunity | Cheaper control | Additional native option and reason to pursue it |
| --- | --- | --- |
| Many local lights | [R4 loops over lights](../ogsr_engine/Layers/xrRenderPC_R4/r2_R_lights.cpp#L278-L343). Try [clustered shading](https://highperformancegraphics.org/previous/www_2012/media/Papers/HPG2012_Papers_Olsson.pdf) in D3D11 compute for unshadowed lights. Track list lengths, overflow, volume overdraw and sparse outdoor cases | Indexed shadow resources and shared GPU lists can extend the method to more light types. Shadow-map generation still costs time. Preserve cookies, volumetrics and blending |
| Large static worlds | Existing fast geometry and indexed LOD, then CPU-built clusters and conventional indexed draws | [D3D12 mesh shaders](https://microsoft.github.io/DirectX-Specs/d3d/MeshShader.html) or [Vulkan EXT mesh shaders](https://docs.vulkan.org/refpages/latest/refpages/source/VK_EXT_mesh_shader.html) if rejected triangles or geometry bandwidth dominate. Build optional cached meshlets from eligible assets. Measure preprocessing, disk use, memory, seams and fallback coverage |
| Heavy G-buffer bandwidth | Profile target writes and eliminate unused channels per view. Test a reduced layout with unchanged shading | A visibility buffer storing primitive and instance IDs can defer material evaluation. Requires triangle reconstruction, derivatives for mip choice, velocity, alpha-tested coverage and MSAA handling. Indexed materials help. Arbitrary legacy pixel shaders are a major migration risk |
| Expensive pixel shading | Tight culling, scissor, conservative masks, selective resolution and per-effect budgets | [D3D12 VRS](https://microsoft.github.io/DirectX-Specs/d3d/VariableRateShading.html) and [Vulkan fragment shading rate](https://docs.vulkan.org/refpages/latest/refpages/source/VK_KHR_fragment_shading_rate.html) can reduce fragment invocations in tolerant passes. Keep lens, reticle, thin foliage, motion and depth-sensitive edges full rate. Compare with skipping securely hidden pixels altogether |
| Off-screen reflections or contact shadows | Current SSR and raster shadows. First define the missing visual result in a reproducible wet scene | [DXR](https://microsoft.github.io/DirectX-Specs/d3d/Raytracing.html) inline queries or [Vulkan ray queries](https://docs.vulkan.org/refpages/latest/refpages/source/VK_KHR_ray_query.html) for a bounded hybrid effect. Budget acceleration structure build/update, alpha-tested geometry, dynamic skinning, denoising and per-view history. Preserve raster fallback |

My preferred feature experiment would be **better reflections where SSR loses off-screen information** if visual quality becomes the mandate. Reuse an invariant world acceleration structure across the two views, trace only unresolved pixels initially and keep separate history. Validate against disocclusion, rain, missing dynamic occluders and foliage. A static-only prototype establishes feasibility and exposes its omissions. Full global illumination, virtualized geometry and virtual shadow maps each need a separate content, memory and invalidation design. Counting all three as expected benefits of a backend change would double-count the scene rewrite and ignore most implementation work.

### Streaming and high-resolution texture packs

[The DDS loader](../ogsr_engine/Layers/xrRenderDX10/dx10Texture.cpp#L38-L78) reads images and creates an immutable resource. Its size estimate uses the first image's slice pitch multiplied by array size and depth. That calculation alone misses lower mips. Start by measuring all subresources and actual allocation budgets. Try asynchronous reads, coarse-first whole-texture replacement, a bounded upload queue and hysteresis on D3D11. Include rapid zoom and unzoom. A small lens can need fine mips of distant objects and the request arrives too late if streaming starts only after magnification.

[D3D11 tiled resources](https://learn.microsoft.com/en-us/windows/win32/direct3d11/tiled-resources) already provide a partial-residency route on supporting hardware. D3D12 adds a particularly interesting option through [sampler feedback](https://microsoft.github.io/DirectX-Specs/d3d/SamplerFeedback.html) to record actual texture demand. Vulkan [sparse resources](https://docs.vulkan.org/spec/latest/chapters/sparsemem.html) address mapping. A portable implementation still needs a demand signal such as shader instrumentation or conservative projected bounds. Check queue and format support and preserve a resident mip tail. Compare p99 traversal hitches, texture sharpness after zoom, eviction churn, IO and memory on a low-VRAM card before building a page streamer.

## 7. Choosing a backend over a multi-year horizon

The planned Direct3D 12 backend is **R5** (`renderer_r5`). If we add a [native Vulkan backend](VULKAN_RENDERER_ASSESSMENT.md#5-what-a-native-implementation-would-require) to the same renderer generation, its name will be **R5 Vulkan** (`renderer_r5_vk`).

**D3D12 has the shorter path to shipping a Windows feature.** The current adapter selection, swapchain, pacing and ReShade work provide a starting point. The first assessment tested cached DXBC pipeline creation on WARP, with three linkage failures corrected in temporary sources. Retaining those shaders during migration leaves room to add DXIL material families incrementally. A native chain could place several reconstruction, denoising and post passes between the same scene producer and presenter. It would still need synchronization, history, UI composition, resize and device-loss handling. Measure the complete chain against one grouped bridge crossing before assuming a win per effect.

**Vulkan has the stronger case when portability itself has value.** A shared renderer could amortize work across a maintained non-Windows target or a compatible upstream project. The [Vulkan investigation](VULKAN_RENDERER_ASSESSMENT.md) established substantial shader coverage and an actual depth/stencil draw on two devices. It also found a separate presentation and effects integration burden. Native Linux would still need windowing, input, filesystem case handling, dependencies, overlays, packaging and mod compatibility. See `ogsr_engine/xr_3da/x_ray.cpp:377,451` and [the Win32 ImGui backend](../ogsr_engine/Layers/xrRenderDX10/imgui_impl_win32.cpp#L355-L357). For a Linux proposal compare a packaged build to the existing game under the chosen compatibility stack on the same machine. No Linux build was tested here.

**A shared frontend is worth preserving even with only one native backend.** Own view, material, pass, lifetime, shader and replay data in OGSR. Keep graphics API handles and queues in each implementation. Use NVRHI where its operations fit and narrowly isolate native calls for SDKs, optional features or measured bottlenecks. A second backend needs independent shader validation, driver testing, presentation support and debugging. Avoid two complete production ports unless someone owns both. Retain the current D3D11 renderer as the reference and a startup fallback through migration. Decide its long-term support policy using player hardware and mod coverage, which are unverified.

**Translation layers remain useful controls.** D3D11On12 could help with a handoff, and DXVK could reveal a driver-specific difference. Neither automatically turns R4's per-visual submission into an engine-owned GPU scene. A port that preserves every D3D11 state change behind a new interface can pay most migration costs while leaving that opportunity untouched.

### How to distinguish a better renderer from a better API

Run these variants on identical camera paths, simulation seeds and assets. Keep resolution, target formats, view masks, quality, latency limits and pacing fixed. Disable FG for initial real-frame comparisons. Qualify feature-on delivery and latency separately.

| Variant | Implementation | What a paired comparison answers |
| --- | --- | --- |
| A | Best validated D3D11 build, including accepted scope optimizations | What must a replacement beat today? |
| B | D3D11 with view records, compatible batches, pooled targets and equivalent shaders | A vs B measures improvements available without a backend port |
| C12 / CVK | Same records, order, passes and draw decisions as B on one native queue | B vs C estimates backend and compiler effects. Check image equivalence and account for unavoidable format or shader differences |
| D11 | Best practical D3D11 compute culling and fixed-bin instancing | B vs D11 measures how much GPU-driven rendering can already deliver |
| D12 / DVK | Same candidates and culling rules, GPU-counted lists and indexed materials. Toggle each independently | C vs D measures the redesign on that API. Compare against D11 to value the additional native features |
| E | One optional quality feature at a time | At matched frame budget, can the player see a repeatable improvement? |

For frame time `T`, compare `T(B) − T(D11)` with `T(C12) − T(D12)` and `T(CVK) − T(DVK)`. Their difference estimates the **additional benefit of the new design on each API**, subject to compiler and implementation differences. For a shipping decision compare each D result to the fastest equivalent validated control. Never add a main-thread saving, worker saving and GPU saving as if they were serial.

Include the fixed village, a dense outdoor traversal, a portal-heavy interior, many local shadow casters, moving characters and wet surfaces. Replay camera cuts, rapid aim changes, different optics, native and sub-native AA and a mod shader override. Add a controlled density sweep by replicating captured eligible instances at fixed screen coverage where practical. Report the first density at which the CPU or GPU misses budget, plus time at identical density. This tests future headroom even if the current save is already fast.

Capture full-frame CPU critical paths, driver samples, worker joins, per-pass GPU intervals, queue gaps, overdraw, upload volume, peak VRAM, cold-cache hitches, real frame p50/p95/p99 and latency. Alternate at least five warmed runs per variant, include repeated identical controls, and report per-run spread. Test a discrete Radeon and an older supported adapter in addition to NVIDIA. Compare depth, stencil, velocity, object IDs, history resets, foliage motion and final colour. Review disocclusion and lens edges in motion. A missing caster or silent fallback invalidates a speed comparison.

### Recommended spending sequence

These are proposed timeboxes for one graphics engineer. They are choices about what evidence to buy, with no promise of production completion.

| Stage | Allowance | Deliverable and stop condition |
| --- | --- | --- |
| 1. Measure today's workload | 3–5 days | Split the unlabelled interval, collect `D/B/M`, view overlap, copy counts and driver waits. Run alongside #4. Stop a performance-led port if no critical workload or scaling target emerges |
| 2. Keep the useful D3D11 improvements | 1–2 weeks | Record one opaque family and its shadow pass, replay through existing R4, measure shared candidates, try one safe copy elimination. Keep only independently validated improvements |
| 3. Challenge the native case | 2–4 weeks for one bounded experiment on one API | Replay the same records with counted draws versus D3D11 bins, or prove one named missing feature. Cut scope to one family if setup consumes the budget. Stop on weak coverage, lost correctness or no advantage |
| 4. Authorize a separate production proposal | Re-estimate after the experiment | Require a maintainer, hardware floor, mod policy, migration milestones, fallback ownership and a regression suite |

The prior **27–55 person-weeks for D3D12** and **42–80 for Vulkan** cover alternative backend migrations with differing assumptions. They exclude much of the redesign above. The trials overlap earlier feasibility tasks. Adding all ranges, or using the difference between them as the cost of a second backend, would be misleading.

For a speed-led Windows project I would carry forward the provisional 5% median frame-time target in two representative CPU-limited workloads, clear of repeat-run variation and without material tail or latency regressions. The Vulkan report proposed a higher 10% Windows-only bar given its extra integration work. Neither is an API property. A credible **capacity** result could instead be a pre-agreed increase in visible density at the same p95 frame budget and quality. A **feature** result needs a specified image improvement and a maximum frame, memory and latency cost. A **platform** result needs a supported OS and mod matrix. Decide which test matters before implementation.

**My first choice is stages 1 and 2.** If the scene data shows many compatible but separately submitted ranges across main, scope and shadows, pursue D3D12 first on Windows. If the remaining cost is mostly shading, scheduling or simulation, work there directly. If a funded native platform or genuinely shared renderer becomes the goal, start the Vulkan experiment on that platform. None of these decisions requires waiting for a full rewrite to deliver value.

## 8. Reproduction and limits

From a VS 2022 x64 Native Tools prompt with Vulkan SDK 1.4.363.0, run from the repository root. The C++ probe needs recent Vulkan headers for the optional EXT queries. It asks for Vulkan 1.2 and skips older physical devices. It uses the installed D3D12 runtime. Compare the LUIDs only within that run. Tier values such as `10`, `11`, `12`, `90` and `100` are raw API enum values for the respective fields.

```bat
cl /nologo /W4 /EHsc /std:c++17 /I"%VULKAN_SDK%\Include" tools\renderer_research\caps.cpp /Fo"%TEMP%\ogsr-r7caps.obj" /Fe"%TEMP%\ogsr-r7caps.exe" /link /LIBPATH:"%VULKAN_SDK%\Lib" dxgi.lib d3d12.lib vulkan-1.lib
"%TEMP%\ogsr-r7caps.exe"
```

For the interval analysis use [intervals.py](../tools/renderer_research/intervals.py) with Python 3.10+ and the local bench manifests, with the three associated CSVs per run beside the manifests or in their original paths. The raw traces and game data are external to this repository. In PowerShell, from a checkout with the exports under `logs`, run

```powershell
$runs = (Get-ChildItem -Path '.\logs\pip_run_opt*20261212*.json').FullName
python tools/renderer_research/intervals.py @runs
```

The control is `pip_run_opt_20261212_120358.json`. The other seven are `pip_run_opt_no_*` manifests from that day. In table order the GPU CSV SHA-256 prefixes are `7F47F2426CF5`, `38EAA370E307`, `F5EA11C6CCEC`, `46ECFF8ABE35`, `EF6A9E8D2476`, `7ED7AB40740A`, `2E12F7AA7663` and `9DE6FBF140F3`. The script prints `gap1` for the interval analysed above. For each run take the larger range across the three off or three on segment means, then add control and test ranges for the heuristic threshold.

The capability and timing analyses are independent. The former queried two local devices. The latter used pre-existing D3D11 runs. No new GPU-driven implementation, native whole-game benchmark, frame-generation test, visual acceptance run or multi-platform port was performed for this follow-up.
