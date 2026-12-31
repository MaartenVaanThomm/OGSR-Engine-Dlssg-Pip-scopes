# R5 optimization research

Editorial synthesis by GPT-6.3 Astra · 31 December 2026<br>
Research contributors: GPT-6.3 Astra, Claude Opus 5.6 and Gemini 4 Neon

[DX12 report](DX12.md) · [Vulkan report](Vulkan.md) · [Book requests](#books-worth-obtaining)

**Start with the CPU cost of preparing unchanged meshes.** Both renderers repeatedly scan geometry before submission. The first experiment should measure which scans can be eliminated without losing validation. Then use that cheaper direct path as the baseline for GPU-driven draws. This prevents a porting inefficiency from being mistaken for an API limitation.

| Priority | DX12 · cfda15cf5 | Vulkan · 42ea14b84 |
|---|---|---|
| 1. Isolate CPU work | Time rigid mesh checks in a long fight | Reuse the validated plan on the return road |
| 2. Separate hitches | Trace the roughly 592 ms cadence in R4 and R5 | Time cold model collection and texture verification at two recurring locations |
| 3. Check memory | Track both shadow sizes across a preset round trip | Measure peak live targets and last readers before sharing slots |
| 4. Exploit explicit control | Trial counted indirect draws on opaque shadow runs | Compare independent shadow command buffers, then counted indirect draws |

All three researchers covered architecture, GPU execution and profiling for each API, rotating roles and exchanging objections. The evidence comes from source, archived runs and published work. No new gameplay or GPU benchmark was run. No speedup is a measured result of implementing these proposals.

## What to measure before rewriting the renderer

The [M3 combat comparison](../N8_M3.md#L64) is the strongest reason to start with a fight. The same script averaged 63 ms per frame on native DX12 and 6.2 ms on R4. [M4](../N8_M4.md#L106) also reports a separate staged fight reaching about 175 ms and a periodic hitch on **both** renderers. These observations answer different questions. Do not fit a growth rate through the two fights or assign the shared hitch to DX12.

**Instrument [the CPU commit phase](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L575) first.** In [two 25-minute M4 candidate fights](DX12.md#what-the-long-fights-actually-measure), recorded spans alone covered **55.4% and 51.8% of total play time**. The logger captured 17,027 intervals over 100 ms out of 22,261. Excluding two exit gaps, the median commit share was 62.6% and 62.5% in the remaining slow samples. Different binaries prevent a controlled preset comparison. Changes in object counts explain much less of the frame-to-frame variation than the raw correlation suggests. The scope includes the bridge call, so its duration alone cannot identify a particular mesh operation.

Split validation, history, shadow checks and copying into timed spans. Count rigid bytes and draws alongside each. Align CPU preparation, queue submission and GPU pass timings by frame ID across **all** frames. Compare intervals with similar visible actors, lights and shadow faces. If the scene gets more expensive, normalize costs by work before diagnosing a leak. If work stays flat, inspect retained allocations, cache traversal and synchronization. Use a separate paired R4 trace for the periodic hitch.

### First DX12 experiment

[Five mesh hash passes](DX12.md#what-r_commit-does-with-a-rigid-mesh) are the strongest current lead. Instrument bytes and time per pass. Compare the original with a diagnostic build retaining the first check and bypassing the four repeats on frozen input. If the repeats explain less than half of commit time in the heavy scene, downgrade the hypothesis. Keep validation in production and investigate sharing immutable, generation-checked geometry. Do not extrapolate to steady Cordon or Vulkan.

**Evidence to retain.** Preserve both M4 runs under D:/BzExcluded/R5/m2r (z_long_m1 and z_longx_m1) until their logs and manifests have verified archive copies. The archived analysis scripts alone cannot reproduce the result.

### First Vulkan experiment

The [Vulkan path](Vulkan.md) shares the first four mesh hashes with DX12. Its traced path adds one during marshalling, one during packing and two during scene planning. **Eight is a source count for a selected, armed rigid part that reaches recording.** It says nothing about the time per draw or the number of draws that take this path.

At `42ea14b84`, `tools/renderer_research/nativevk/game/world.cpp:1937` discards the result of `validateDeferredFrame`. Line 2363 rebuilds it. Compare that baseline with a single-use plan held across acquisition for the same immutable packet, world generation, view and extent. Discard it on a skipped acquire or any change. Keep target and slot validation. A successful trial cuts the predicted count to seven and also avoids rebuilding other geometry. Measure hashing separately before attributing the gain to it.

Separate sustained cost from first use. The [return-road model](Vulkan.md#what-the-checks-appear-to-cost) attributes roughly 45 ms of a 66 ms interval to repeated mesh work. That estimate includes correlated work and draws on validation-run counts. None of the three walks qualifies as a clean benchmark. Confirm it on a passing route with direct timers.

For [first-use textures](Vulkan.md#texture-and-geometry-checks-on-first-use), a model image new to both stores undergoes eight full passes with light verification enabled, seven without. The logs do not establish how often this happens. Across 101 upload sets with Vulkan validation disabled, the CPU readback check cost about 0.75 ms per decimal MB. This measures one verification step, not the price of every pass.

Both experiments can inform a shared CPU-side fix. Neither requires an explicit graphics API. Use the improved direct-draw path as the control when measuring the additional benefit of GPU-generated command counts and explicit scheduling.

## Where explicit APIs earn their complexity

| Experiment | DX12 | Vulkan | Proceed when |
|---|---|---|---|
| GPU chooses how many commands to execute | ExecuteIndirect with a count buffer and a fixed PSO per bin | Indexed indirect count with supported draw-count and draw-ID features | Compatible opaque runs are long enough to amortize compaction. Compare identical arguments before enabling culling. |
| Reuse memory across non-overlapping passes | Placed resources, explicit aliasing barriers and fence retirement | Compatible memory bindings, image alias rules and explicit dependencies | Live allocation peaks justify the work. Prove last readers through UI and diagnostics. |
| Overlap transfers or compute with graphics | Separate queues and fence dependencies | Queue topology, timeline semaphores, synchronization2 and ownership transfers where needed | A trace shows independent work. Include the next consumer and slot reuse in timing. |
| Reduce repeated material binding | Indexed descriptor tables, optionally direct heap indexing | Descriptor indexing with feature-specific checks and immutable material tables | Binding overhead survives basic draw batching. Keep an ordinary binding fallback. |

Share immutable scene data, stable asset identities, per-view visibility and pass dependencies. Keep queue selection, barriers, descriptor lifetime and presentation in the backends. D3D11 already supports indirect draws, compute culling and deferred contexts. The additional control above is the reason to test these designs.

For each trial, compare the same save, route, settings and workload on the same machine. Establish image and temporal parity first. Measure clean paired runs separately from validation and capture. Report CPU and GPU critical paths, displayed frame-time median and p95, outliers, memory peaks and first-use stalls. Reject changes that shift work into later frames or increase input latency without an agreed tradeoff.

## Books worth obtaining

These are requests based on public contents. No full text is assumed.

1. Marco Castorina and Gabriel Sassone, [*Mastering Graphics Programming with Vulkan*](https://www.packtpub.com/en-us/product/mastering-graphics-programming-with-vulkan-9781803230207), Packt, first edition, 2023. Prioritize the frame graph, asynchronous compute and clustered lighting chapters for comparing designs across backends.
2. Frank Luna, [*Introduction to 3D Game Programming with DirectX 12.0*, second edition](https://d3dcoder.net/d3d12_v2.htm), if available. The author describes bindless examples throughout. Chapters 13 and 26 cover compute and amplification/mesh shaders respectively. The first edition lacks the latter chapter.
3. Sergey Kosarevsky, Alexey Medvedev and Viktor Latypov, [*Vulkan 3D Graphics Rendering Cookbook*, second edition](https://www.packtpub.com/en-EE/product/vulkan-3d-graphics-rendering-cookbook-second-edition-9781803248110/chapter/preface-pref/section/to-get-the-most-out-of-this-book-preflvl1sec04). Chapters 8 and 11 and the [sample code](https://github.com/PacktPublishing/3D-Graphics-Rendering-Cookbook-Second-Edition) are useful for culling and lazy loading.
4. Tomas Akenine-Möller et al., [*Real-Time Rendering*, fourth edition](https://www.realtimerendering.com/). Chapters 18 and 23 for pipeline bottlenecks and hardware.
5. Clint Huffman, *Windows Performance Analysis Field Guide* (ISBN 9780124167018). Chapters 4, 5, 7 and 8 for investigating the periodic hitch shared by R4 and R5.
6. Graham Sellers, [*Vulkan Programming Guide*](https://www.pearson.com/en-us/subject-catalog/p/vulkan-programming-guide-the-official-guide-to-learning-vulkan/P200000009086/9780134464688). Chapters 4 and 12 on transfers and readback. Use the current specification for synchronization2 and dynamic rendering.
