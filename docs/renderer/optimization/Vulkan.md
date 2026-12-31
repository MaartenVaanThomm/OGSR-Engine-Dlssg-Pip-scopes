# R5 Vulkan optimization research

Editorial synthesis by GPT-6.3 Astra · 31 December 2026<br>
Research contributors: GPT-6.3 Astra, Claude Opus 5.6 and Gemini 4 Neon

[Profiling and evidence](#profiling-vulkan-gameplay-on-windows) · [Architecture](#game-thread-renderer-architecture-and-gpu-driven-rendering) · [GPU and memory](#gpu-execution-memory-and-binding-in-r5-vulkan) · [Book lessons](#lessons-from-mastering-graphics-programming-with-vulkan) · [GPU Zen 2](DX12.md#vulkan-specific-findings) · [Summary](README.md)

## Which build does the evidence describe?

Use `vulkan-n7-v6-c2` at `42ea14b84` as the implementation reference for follow-up experiments. Its engine and native Vulkan source trees match the walk revision `51a6b2fac`. The original research checkout `892192c53` diverged, with seven commits unique to that checkout and 193 unique to the walk revision. In particular, the walk branch adds a level-wide image pool and a verification switch. Identify the pool state and verification mode before comparing upload counts.

The retained RTX 3090 walk (`walk-01/runs/plain-attempt-01`) failed its route check with `NOT DRAWN`. Use it to place timers. In a 369.8 ms interval, light-image set construction took 68.2 ms for 61 misses and 68 shared images. The 67.8 ms summed uploads are included in that span. Fence waits can cover earlier GPU work. Time first-use model collection, image preparation in the other cache, recording and presentation separately on a passing route. Check the identities of the images before counting duplicate transfers.

## Two small experiments before a larger rewrite

1. **Skip fallback preparation when accumulation already exists.** In `deferred_lighting.cpp:743–750`, a supplied accumulation image bypasses the fallback draw. Under that same condition, measure the effect of skipping only its 64 KiB table initialization, upload and unused descriptor writes. Keep the resolve inputs, shared constants and live local-light upload. Test a transition back to fallback to expose stale bindings.
2. **Test each early display draw independently.** Lines 759–765 draw to both the swapchain and a clean capture target. When the full display chain overwrites the swapchain and no capture samples the clean image, try omitting one draw at a time. Preserve Scene, exposure, tracers, UI and legacy routes. Instrument the optimized path itself for output comparison. Turning on normal capture could silently restore both draws and hide an error. At 1440p the two draws cover 7,372,800 pixel positions. That count predicts neither elapsed time nor memory saved.

## Separate a cache miss from the cost of a warm frame

The Vulkan checkout at `892192c53` has two different policies in `tools/renderer_research/nativevk/game/game.cpp`. Both can run during live gameplay. Counting calls to these functions overstates the number of transfers.

| Path | What triggers work | What to log |
|---|---|---|
| `lightImages` (line 190) | A matching key list and sampler return the current slot's set. A rebuild can still reuse images from other slots. | Record cache hits, set rebuilds, shared images, actual uploads, bytes and time spent waiting. A rebuilt set can upload zero images. |
| `cubeViews` (line 282) | A missing set or a changed ordered hash list rebuilds all cubes for that slot. An unchanged list still incurs list construction and comparison. | Record changed indices, order changes, total bytes uploaded, slot, set lifetime and verification time. |

Use the same scene for cold entry, a repeat after every slot is warm, and one controlled texture change. Compare the number of uploads and the long frames that coincide with them. If uploads stop but the slowdown persists, look elsewhere for the steady cost. If a single change repeatedly rebuilds a large set, test immutable per-image reuse with retirement tied to the last GPU reader. Keep a verification path that checks the same pixel data.

Track each attempt through acquire, recording, submission, present result and actual display. In the live deferred path near line 1196, an out-of-date present can follow successful recording. Count it as work performed and a missed presentation. A successful present call alone cannot establish when the frame reached the screen.
## Two checks before interpreting captures

* **Cold asset timing.** At `42ea14b84`, the collector resolves material images in `ogsr_engine/Layers/xrRenderPC_R4/level_collect_model_harvest.h:194` and publishes geometry at line 329. The `LEVELMODELGEOM` line in `level_model_bridge.h:232` comes after both steps. A gap between geometry messages can include file access, DDS processing and image hashing. Instrument each step and compare a cold visit with a repeat using the same assets. The gap alone cannot identify the expensive step.
* **Memory telemetry.** The active branch checks for advertised `VK_EXT_memory_budget` support in `game.cpp:1383` before using `vkGetPhysicalDeviceMemoryProperties2` at line 333. This is a physical-device query. [Khronos specifies](https://docs.vulkan.org/spec/latest/chapters/extensions.html#extendingvulkan-extensions) that advertised support suffices for physical-device functionality. Omitting this extension from device creation is valid here. Distinguish driver-reported heap usage from the fallback sum of module allocations when comparing runs.

## Profiling Vulkan gameplay on Windows

**GPT-6.3 Astra (Codex) · Research and technical review by Claude Opus 5.6 and Gemini 4 Neon · 31 December 2026**

Start with two different problems. **First use** produces a long gap when the player leaves the bunker or turns back toward the village. **Sustained cost** stays high on the road back, even in stretches with almost no new uploads. The turn is the best first experiment because the three logs agree on upload volume. The road is the better test of recurring work.

Source references use the Vulkan checkout at `42ea14b84`. The retained Cordon runs used `51a6b2fac`. The ten changed files between them cover documentation, checkers and limits. Engine and renderer source agree. In the locators below, `G/` and `W/` mean `tools/renderer_research/nativevk/game/` and `tools/renderer_research/nativevk/wsi/`, `I/` means `ogsr_engine/Include/`, `R4/` means `ogsr_engine/Layers/xrRenderPC_R4/` and `V/` means `docs/renderer/vulkan/` in that checkout.

### What the Cordon records establish

The evidence below comes from existing files under `D:/BzExcluded/R5/Vulkan/N7/`. No new game run or capture contributed to it. Each `walk-*/runs/<attempt>/` has `args.txt`, `sha256.txt`, `walk.lua`, `firstuse_frames.csv` and `game.log`. All three walks have matching recorded executable and Vulkan DLL hashes and the same script hash. Plain means validation off. Both validation runs also have the frame log on.

The script samples its timer in a HUD update. Subtract successive values in CSV column 2 and divide by 1,000 for milliseconds. Keep the starting tick, destination, phase, position and camera direction. A gap includes everything between callbacks. The renderer can skip, submit, present or lose a presentation independently. There are **no GPU pass times** in these records.

| 210-second Cordon diagnostic | Intervals | Median | p95 | p99 | Maximum |
|---|---:|---:|---:|---:|---:|
| `walk-01` plain | 8,345 | 18.08 | 61.91 | 71.33 | 369.79 |
| `walk-02` validation 01 | 2,548 | 69.80 | 156.42 | 170.83 | 535.10 |
| `walk-02` validation 02 | 2,639 | 65.24 | 153.29 | 164.34 | 593.42 |

All values other than counts are ms, with linear interpolation between adjacent order statistics. Loading before the first tick is outside the distribution. The first interval is included. It is the second-longest interval in both validation walks.

**Route status matters.** The plain walk checker stopped at `NOT DRAWN faded_portals`. The flag first appears at the exit in all three logs. The fade list can persist outdoors, so those counts cannot measure missing rooms or missed presents (`V/N7_V6_OMISSIONS.md:216`). The validation folder retains a quiet-overrun `FAILED` marker. The final route ruling (`V/N7_V6_OMISSIONS.md:167–178`) applies the 500 ms cap only to plain play, which was inside it. The two validation walks passed their separate validation and exit checks. Preserve both the original records and the final disposition.

The single plain walk also used a background window on the secondary display. `window.modules.txt` lists RTSSHooks64 and RTSSVkLayer64, `window.txt` records foreground changes and `input.txt` records desktop input. The first validation walk had input and the second had none. This is diagnostic evidence. It cannot establish normal FPS, presentation latency or validation overhead. The yard measured host returns in a procedural scene. The standalone RTX 3090 FIFO failure after minimization still warrants its own restore check (`V/INTEGRATION.md:18,39–43`).

#### Match by event, then by work

The two largest plain gaps recur near X/Z (−256, −127) at destination 4 and (−74, −97) during the turn at destination 12. Start times vary from 16.78 to 17.11 s and from 151.90 to 160.79 s respectively. Matching by elapsed time alone can compare different views.

| Event and run | Starting tick | Gap (ms) | Light images uploaded / bytes | Set wall (ms) | New model images / geometries | Nearby serial |
|---|---:|---:|---:|---:|---:|---:|
| Exit, plain | 1,133 | 369.786 | 61 / 25,746,276 | 68.2 | 56 / 21 | 1,158 |
| Exit, validation 01 | 340 | 535.097 | 68 / 30,290,252 | 98.0 | 63 / 23 | 365 |
| Exit, validation 02 | 337 | 593.421 | 68 / 30,290,252 | 101.9 | 63 / 23 | 362 |
| Turn, plain | 7,385 | 226.357 | 24 / 9,525,176 | 32.5 | 24 / 9 | 7,410 |
| Turn, validation 01 | 2,228 | 336.232 | 24 / 9,525,176 | 39.1 | 24 / 9 | 2,253 |
| Turn, validation 02 | 2,299 | 333.630 | 24 / 9,525,176 | 45.0 | 24 / 9 | 2,324 |

Reproduce the association with the route markers and `game.log` lines 2829/4298, 11312/59307 and 11246/61135 respectively. Read the next `deferred model assets prepared` row for the serial and model counts. The validation logs have one `world recorded` row per tick, with the burst in the corresponding ordinal group. The plain log lacks that cross-check. The two clocks and adjacent rows give an event association, with no shared frame ID. Equal counts and bytes still leave asset identity, visibility and prior queue depth open.

The plain exit's `16:20:08.268` row covers 67.8 ms summed host upload time within 68.2 ms of set construction. Of that 67.8, staging copy and flush took 1.0, submission and fence wait 21.4, and host verification 18.8 ms. **26.6 ms remain unsplit inside upload.** Source inspection, layout, allocation and command recording are candidates. Earlier queue work can extend the wait. The following model row at .322 is a different operation. Neither that spacing nor the earlier cluster of `LEVELMODELGEOM` lines measures a single function. There is no defensible GPU copy duration or recoverable fraction of the 369.786 ms gap here.

#### What scales with bytes

For each retained `game.log` with `R5VK light image upload verify=on`, select `R5VK texture timing set=light` with positive uploads. Partition by `-vk_validation` in the launch line. The validation-off sample is exactly `fifo-03/runs/A-plain-attempt-01` (44 sets), `fifo-03/runs/B1-plain-attempt-01` (13) and `walk-01/runs/plain-attempt-01` (44). **101 sets, 568 uploads and 200,495,588 active bytes** span three launches. Content repeats across runs and events within a launch are related.

Fit each logged time by ordinary least squares with no intercept, one row per set, `ms = a × (bytes / 1,000,000) + b × images`. Use centered `R² = 1 − SSE / Σ(y − mean(y))²` even with the intercept suppressed. The logger rounds to 0.1 ms (`G/game.cpp:341–351`).

| Response | a (ms/MB) | b (ms/image) | Centered R² |
|---|---:|---:|---:|
| `verify_ms` | 0.7493 | −0.0037 | 0.9990 |
| `submit_ms` | 0.3730 | 0.3930 | 0.6091 |
| `upload_ms − copy_ms − submit_ms − verify_ms` | 1.0158 | 0.1156 | 0.4761 |

The tiny negative image term has no physical interpretation. A bytes-only fit gives 0.7412 ms/MB for verification. Excluding the 61-image exit changes the two-variable verification slope to 0.7538 and the submit slope to 0.5794. Separately, 841 validation-on sets give 0.7550 ms/MB for verification (centered R² 0.9977). Verification tracks bytes closely. Submission is much more sensitive to which bursts are included.

`G/textures.cpp:562–619,717–769` includes source inspection in `upload_ms` and gives it no separate counter. Verification includes mapped readback invalidation, row comparisons and FNV-1a. Its slope describes this combined operation on these runs. Using it to price a source hash, mesh scan, driver allocation or GPU transfer would require another measurement.

**The timing rows omit nearly all set rebuilds.** Plain `walk-01` has 1,956 `R5VK light images` rows. **1,912 say `uploaded=0`.** The two validation walks have 939 of 979 and 1,000 of 1,038 zero-upload rows respectively. A slot key hit returns before this row. A changed set can share every image and still replace the old set. Only sets with uploads get timing rows (`G/game.cpp:266–319`). Destruction of the old texture state calls `vkQueueWaitIdle` (`G/textures.cpp:361–364`). This establishes an opportunity to wait even with zero misses. How often it blocks and for how long remain unmeasured.

#### Distinguish the two image stores

`light` is a set label. Its users include casters, meadow, emissive and display work (`G/game.cpp:243–265`). The deferred model store creates images and records staging copies in the frame command buffer (`G/deferred_model_assets.cpp:777–819,999–1090`). It has a different lifetime and no corresponding verified light readback. The following counts are conditional source paths.

| Successful path for one payload | Full hash traversals in the named sites |
|---|---:|
| Fresh DDS decode, source inspection, tight copy hash and final image validation (`R4/level_model_images.h:224–253`, `I/level_model_assets.h:274–290`) | 3 |
| Nonresident model entry in preflight, recording validation and the additional validation inside prepare (`G/game.cpp:1195`, `G/world.cpp:1836,1937,2363,2409`, `G/deferred_model_assets.cpp:562–566,891`) | 3 |
| Same content also misses in the verified 2D light path, source inspection and readback hash (`G/textures.cpp:573,725–750`) | 2 |

That makes eight across these sites **only if all three conditions hold**. Sampled frames also recheck resident model bytes. Neither a per-frame count nor a time bound follows from multiplying the light upload bytes by eight. Log logical name, sequence and generation, store, hash, byte count, format, dimensions, mip layout and physical allocation ID. Resolve collisions with byte equality in the audit. Keep distinct view semantics and count every sequence sibling retained by `G/submit_check.h:210–223`. Report logical references, unique content, uploaded bytes per store and padded staging bytes separately.

#### The road back

Use a common spatial window that excludes the reversal itself. Select starting CSV rows with phase `walk`, `−98 ≤ X < −80` and destination 11 outbound or 12 returning. Keep the next tick to calculate the interval. For each validation run, check the row counts against the tick count and associate the ordered `world recorded`, `deferred models prepared` and `LEVELLIGHT … main` records by ordinal. The third light count means shadowed (`I/vk_lighting.h:188–192`). Count set events between successive world records. This is a reconstruction of these logs, unsuitable for a trace with missing or repeated records.

| Run, outbound → return | Intervals | Median gap (ms) | World draws | Rigid / skin parts | Shadowed lights | Groups with light uploads |
|---|---:|---:|---:|---:|---:|---:|
| Plain | 472 → 239 | 31.10 → 62.90 | — | — | — | — |
| Validation 01 | 148 → 151 | 109.04 → 150.95 | 944 → 912 | 39 / 21 → 63 / 95 | 24 → 50 | 0 → 1 |
| Validation 02 | 148 → 151 | 112.35 → 147.88 | 942 → 919 | 39 / 25 → 64 / 105 | 24 → 50 | 0 → 0 |

Scene columns are medians. World draws describe one stream, and parts do not count unique actors. Both validation return slices have **zero new model images or geometries** across all 151 groups each. Even among groups with no light set rebuild row, the return medians are 153.30 and 147.33 ms (37 and 39 intervals). New uploads and set replacement are therefore poor single explanations for the sustained cost in these runs.

The camera reverses, the paths differ slightly, the simulation advances and the validation runs sample at a different cadence. The plain log lacks per-tick scene counts. Elapsed time, direction, skinning, repeated validation, shadow work, scheduling and memory pressure all remain confounded. A high return median cannot establish a leak or identify a GPU bottleneck.

### Experiments that can distinguish the causes

These are proposed measurements. Start on plain OGSR with a matched R4 control, the same save, replay input, camera, simulation time, resolution and effective settings. Record executable, module, shader and asset hashes, GPU, driver, clocks, power state, HAGS, overlays and layers actually loaded, window and monitor, refresh, swapchain, present mode and driver presentation override. Separate startup, first use, warm traversal, fixed combat views, reload, options and minimize/restore. Keep GA scope runs on a separate matched install when that path is available.

1. **Measure observation cost first.** Alternate clean Release, `-r5_frame_log` alone and a buffered counters build on the same route. `I/vk_frame_log.h:15–26` also enables frame rows under `-vk_validation`. The file logger flushes on writes (`ogsr_engine/xrCore/log.cpp:80–86`). Use per-thread preallocated records, count lost events and flush after measurement. Drop text logging from the timing arm if it shifts the result. Keep validation, capture and sampled readbacks in separate launches.
2. **Isolate CPU scans.** Add a diagnostic source pass whose result must match and is consumed. Vary passes over fixed bytes, measure the marginal cost and compare with directly timed source scans. Do the same for mesh bytes separately. Then reuse only redundant checks backed by proven immutable content and generation. Preserve the hash algorithm, shape checks and full audit path. Reintroduce the scans to check reversibility. A marginal warm-cache rate need not match a first read.
3. **Separate decode and residency.** At the turn, cross cold/warm decoded CPU content with cold/warm GPU residency for a manifest of known identities. Hold Windows file-cache state consistent, then repeat file I/O separately. For GPU-warm/CPU-cold, retain independently owned GPU resources, discard only safe CPU cache entries and prove files reopen with zero GPU misses. If ownership prevents that state, report the cell unavailable. Verify actual hits, misses and byte totals in each store. Randomize cells across fresh launches, retain every observation and report the interaction `Tcc − Twc − Tcw + Tww`. Charge prewarming time and peak memory to any end-to-end proposal.
4. **Separate submissions from verification.** Compare current per-image submit/wait with one bounded batch retaining the same byte checks and readbacks. Cross both with readback off in diagnostics only. `OGSR_VK_NO_UPLOAD_VERIFY=1` affects light uploads, leaves their source scan and cube verification in place, and does not disable Vulkan validation (`G/game.cpp:277,355–367,1386–1388`, `G/textures.h:54`). Scoring checks verification (`tools/vulkan_research/check_run.py:218–221`). Only then compare a matched no-readback batch with copies recorded into the frame before first consumption. Preserve first-frame availability, rollback on abort and ownership through completion. Bound staging, record overshoot and include every required mip and sibling.
5. **Time replacement independently.** Split direct hits, all-shared rebuilds, upload rebuilds and teardown. Measure old-set destruction, the queue wait, references retained by the sibling slot, and bytes pending retirement. Compare identical set churn with retirement deferred until every consumer has completed. Check for memory growth and catch-up waits at trim or reload. If waits are negligible, investigate CPU reconstruction before changing synchronization.
6. **Test sustained work at fixed poses.** Replay both headings at the same positions and world state. Cross low/high visible animated work with low/high shadowed lights, randomize order and return to low/low. Track actual mesh bytes scanned, bone work, caster submissions, draws, GPU ranges and live allocations. For each frozen pose pair compare `(return − outbound)full scans − (return − outbound)reuse`. Hashing explains the gap only to the extent that exclusive scan savings recur in the critical path and the whole window, reverse on restoration and leave the same draw inputs. Repeat low loads and reloads through retirement to distinguish bounded capacity from steadily increasing live ownership.

For every first-use change, measure from collection of the event through reuse of **both** slots after the event and its successor (`G/ui.h:20`). Follow actual submission and completion IDs through skips. Record display recovery separately, including undisplayed presents and time to the next matched display. Inspect the preceding queue tail and subsequent fences. A shorter upload with a longer later wait and unchanged total is consistent with shifting work. A separate diagnostic pre-drain can expose prior work, but changes overlap and belongs outside acceptance timing.

#### The minimum useful trace

- Assign an attempt ID **before collection**. Carry it through validation, acquire, slot, swapchain generation, image index, queue, submission serial and present result. Count skipped acquisition, recording abort, successful submit, injected present failure, actual present failure, accepted/suboptimal present and observed display separately. `W/vkwsi.cpp:379–414,435–436,471–510` advances the serial after submit, before even deciding whether to call present. Slot completion permits graphics resource reuse under its ownership contract. It cannot certify scanout.
- Use QPC with frequency, thread ID, begin/end and parent span. Split file open/read, DDS conversion, hashing by call site, geometry, packing, packet validation, compacting and preflight, slot fence, acquire, set lookup, allocation, staging, submit, wait, invalidate/compare/hash, model preparation, descriptor writes, pipeline creation, recording and present. Distinguish the display resize/device idle path (`G/game.cpp:1269–1300`). Subtract children only within a thread. Keep unsplit time, worker dependencies and runnable versus waiting time visible.
- Add debug labels, object names and timestamp ranges per slot and queue. The gameplay and WSI sources have no query pool or GPU pass clock at this pin. Follow the [Khronos timestamp sample](https://docs.vulkan.org/samples/latest/samples/api/timestamp_queries/README.html). Skip families with zero valid bits. Reset retired ranges before use, request [64-bit results and availability](https://docs.vulkan.org/refpages/latest/refpages/source/vkGetQueryPoolResults.html) after completion, and never block the current frame for a reading. Compute modular differences over `timestampValidBits`, multiply by `timestampPeriod` for ns and reject intervals long enough to make wrap count ambiguous.
- Bracket a whole submission and a few large ranges first. Include independent upload submissions. [Timestamp writes can execute at a later stage](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdWriteTimestamp2.html), and concurrent ranges overlap. Do not sum passes to infer frame cost. Align device and QPC domains only where supported, keeping [calibration deviation](https://docs.vulkan.org/refpages/latest/refpages/source/vkGetCalibratedTimestampsKHR.html) and periodic drift checks. Leave ambiguous ordering unresolved.
- `G/game.cpp:312–338,1378–1383` legally queries memory after enumerating support. [Physical-device functionality needs no device extension enable](https://docs.vulkan.org/spec/latest/chapters/extensions.html). The sample sums local heap usage at new post-trim pool highs before model preparation. The fallback sums module payloads. Neither measures peak device residency. Sample [each heap's usage estimate and budget](https://docs.vulkan.org/refpages/latest/refpages/source/VkPhysicalDeviceMemoryBudgetPropertiesEXT.html) periodically and around misses, trim, load, restart and retirement. Track live allocation count against the queried device limit, committed blocks, occupied ranges, staging/readback capacity and pending frees by heap. Correlate pressure with WDDM transfers, demotion and waits before blaming paging.

### Tool recipes by question

Use one external profiler per launch. Match events across launches by the replay, work manifest and camera. Only align clocks **within** a launch. Record the tool version, enabled features and layer list each time. The local inventory is in `docs/renderer/guides/GRAPHICS_TOOLS.md` and `~/.t3/projects/t3-setup/lessons/gpu-capture-tools.md`.

**Did a present reach the display?** With the game PID known, start [PresentMon 2.3.0](https://github.com/GameTechDev/PresentMon/blob/v2.3.0/README-ConsoleApplication.md) before the measured window. For a 210-second route allow margin on both sides. Here `$pm` is the pinned binary and `$run` is the private run directory.

```powershell
& $pm --process_id $gamePid --qpc_time --timed 240 --terminate_after_timed --output_file "$run/present.csv"
```

Keep the header. Segment by PID, swapchain generation, `SwapChainAddress` and observed `PresentMode`. Compare ordered QPC markers with the present stream, count unresolved matches and preserve `DisplayedTime=NA` as undisplayed. `DisplayedTime` is duration on screen. `DisplayLatency` is estimated from CPU start. `FrameTime` is CPU start to next CPU start. `GPUBusy` can include any executing engine for the process. The [version's Vulkan and hardware scheduling caveats](https://github.com/GameTechDev/PresentMon/blob/v2.3.0/README.md#analyzing-opengl-and-vulkan-applications) matter when the runtime reports `Other` or HAGS is on. Do not equate `CPUStartQPC` with an application marker or use the CSV to certify image contents.

**Where did the thread or queue stop?** In [Nsight Systems](https://docs.nvidia.com/nsight-systems/UserGuide/index.html) capture a short window around one event with CPU samples, Vulkan and WDDM tracing. Enable WDDM additional events for queue scheduling or memory tracing for VidMm transfers and budget changes. Find the last submit before the gap, the last executing packet and the thread issuing the next submit. Distinguish an empty application queue from work queued but unscheduled. Compare `vkWaitForFences`, acquire, queue idle and present against the CPU spans. A long API call alone does not identify a slow shader.

For a separate Windows trace, check existing WPR sessions and available profiles first. Use [WPR](https://learn.microsoft.com/en-us/windows-hardware/test/wpt/wpr-command-line-options) CPU sampling, context switches, file I/O, hard faults and GPU events with private output. In [WPA](https://learn.microsoft.com/en-us/windows-hardware/test/wpt/cpu-analysis), inspect sampled stacks for running threads, ready delay for contention and switch-out plus readying stacks for waits. Use [GPUView](https://learn.microsoft.com/en-us/windows-hardware/drivers/display/using-gpuview) on a trace containing the requisite graphics events for competing contexts, DWM and queue scheduling. Check lost events and symbol resolution. A long wall interval around a DDS read needs actual file and wait evidence before attributing it to storage.

**Which GPU work warrants a change?** On NVIDIA take a separate [GPU Trace](https://docs.nvidia.com/nsight-graphics/UserGuide/gpu-trace-overview.html) around the identified pass. Record its clock policy, which defaults to base-clock locking. Compare equal draws, shader variants, render area and attachments. Inspect stage overlap, waits and unit throughput, then [Shader Profiler](https://docs.nvidia.com/nsight-graphics/UserGuide/shader-profiler.html) samples on the expensive shader. A stall near a barrier is a hypothesis. Confirm with one dependency-preserving change and unchanged output. On Radeon, use [RGP](https://gpuopen.com/rgp/) for wave and barrier timing, [RMV](https://gpuopen.com/rmv/) for backing allocations and [RGA](https://gpuopen.com/rga/) for static target ISA and register use. Offline resource estimates need confirmation on the target device.

**Which operation changed the picture?** Capture native D3D11 R4 and Vulkan separately at the same replay index and view. Start at the first differing raw target in [RenderDoc](https://github.com/baldurk/renderdoc/blob/v1.47/docs/how/how_inspect_pixel.rst). Follow pixel history where available, then compare bound image, mip/view, sampler, dynamic offsets, depth, blend, layout and shader inputs at the producer. Keep a reduced [GFXReconstruct trace](https://github.com/LunarG/gfxreconstruct/blob/dev/USAGE_desktop_Vulkan.md) for a reproducible API sequence if needed. Replay can change scheduling and hide races. Check [core validation and GPU-assisted checks](https://docs.vulkan.org/guide/latest/validation_overview.html) separately from [synchronization validation](https://github.com/KhronosGroup/Vulkan-ValidationLayers/blob/main/docs/syncval_usage.md). The latter has gaps in host access, aliasing, indirect buffer reads and precise descriptor access. Audit these hazards explicitly.

#### Capture compatibility

Published support from [RenderDoc 1.47](https://github.com/baldurk/renderdoc/blob/v1.47/renderdoc/driver/vulkan/extension_support.md) and the [Nsight Graphics Vulkan 1.4.323.0 table](https://docs.nvidia.com/nsight-graphics/UserGuide/appendix.html) gives this starting point. Local driver, selected activity, capture and replay compatibility remain unverified.

| Extension | RenderDoc | Nsight Graphics table |
|---|---|---|
| `VK_EXT_host_image_copy` | Supported | Supported |
| `VK_KHR_swapchain_maintenance1` | Supported | Supported |
| `VK_KHR_maintenance9` | Supported | Unsupported |
| `VK_KHR_pipeline_binary` | Unsupported | Unsupported |
| `VK_EXT_descriptor_heap` | Unsupported | Unlisted |

Keep an ordinary descriptor-set and pipeline-cache control that the inspection tool can capture. Check capabilities before and under interception, record the path actually taken and verify replay independently. If a tool suppresses the feature, use native raw dumps on the enabled path for parity. Compare performance in clean launches with the intended feature state. A captured fallback cannot validate an enabled fast path.

### Acceptance and reproducibility

Use alternating paired launches with the starting arm reversed across blocks. Start with at least three pairs for repeatability and five randomized blocks for the cold/warm interaction. Keep every event, including cold outliers. Compare per-run medians, p95, p99, maxima, missed displays and counts over predeclared hitch limits. Publish paired differences and within-arm spread. Treat an effect inside the sum of the two run ranges as unresolved. This is a repeatability check. Estimate uncertainty from independent launches, keeping each pair together. Repeat with more blocks if the sign or workload changes. Check clean runs again after tracing and include launch, reload and shutdown costs.

For changes intended to preserve output, repeat the old Vulkan build first, then compare raw G-buffer, accumulation, scene and final targets byte for byte wherever deterministic. Include the first consuming frame, every affected view, a sequence transition and the frame after slot reuse. Plant a missing mip, one omitted caster or one light missing in a small tile and ensure the check detects it. Predeclare any numerical exception for changed arithmetic. Keep the existing blind R4 comparison, seals and visual review intact. `V/N7_M3.md:30` records exact Vulkan repeats on its scored frames. `V/N7_V6_LIMITS.md:24–28` explains why a small local error can escape aggregate gates.

For future game, GPU, focus, capture and replay work, use the shared PowerShell 7 mutex for each active run. Check for existing processes inside, wait for children and cleanup, then release between runs. A timeout defers the run. Builds and offline analysis stay outside.

```powershell
& "$HOME/agent-mutex/Invoke-AgentMutex.ps1" -Owner "R5 Vulkan / Cordon event" -WaitSeconds 600 -Run {
    # Check for existing game and tool processes. Run one prepared workload.
    # Wait for child exit and finish cleanup before returning.
}
```

Keep installs and builds in `D:/BzExcluded/R5` or `E:/BzExcluded/R5`. Put each run, temporary output and profiler files under `R5-Scratch/Vulkan/<unique-run>` there. Verify actual paths before launch. Avoid C: staging and drive roots. Keep source, saves and records backed up outside exclusions. Archive private evidence at `V:/BzExcluded/R5-Archive/Vulkan`, verify SHA-256 and replay paths before retiring staged copies, and clean only disposable files owned by that run. Preserve controls, shared data and live dependencies.

### What production experience can establish

The useful comparisons identify a specific cost, the workload that exposed it and a counterexample. No external percentage predicts an R5 result.

**Valve, Dota 2.** Dan Ginsburg's [Source 2 presentation, slides 14–18 and 27–35](https://media.steampowered.com/apps/valve/2016/Dan_Ginsburg_Source2_Vulkan_Perf_Lessons.pdf) deliberately tested CPU performance at 640×480 on a TITAN X and i7-3770K. In the typical match Vulkan reached 182.95 FPS, behind D3D9 at 188.5 and ahead of D3D11 at 128.1. In the heavy scene Vulkan reached 85.3 against 75.65 and 67.5 respectively. Their submit cost fell from roughly 4.5 to 0.7 ms per frame with batching. Pipeline creation ranged from 0.2 to 152 ms before warmup. Descriptor updates and binds were leading hotspots. Preparing sets in advance was a proposal in that talk. For R5, measure update counts and CPU time at `G/caster_recorder.cpp:273`, and creations by unique state at `G/gpu_pass.cpp:179`. A null cache argument says nothing about driver-internal caches.

**id Software, DOOM.** [Timothy Lottes's AMD account](https://gpuopen.com/learn/vulkan-and-doom/) reports a typical 7% whole-frame improvement with async compute spanning roughly half the frame, plus a separate observation of 3% from exclusive image sharing with async already active. The allocation advice describes AMD's Windows driver mapping Vulkan allocations to WDDM allocations. Count actual allocations and creation time first. The dispatch at `G/mip_probe.cpp:299` is a probe. There is no comparable gameplay compute workload here from which to infer that gain.

**Ubisoft, Rainbow Six Siege.** [Ubisoft's live PC introduction](https://www.ubisoft.com/en-us/game/rainbow-six/siege/news-updates/6VFn74oMO2nVQGZxvFhBb5/vulkan-api-testing-on-live-pc) explains dynamic texture indexing, async compute and dynamic resolution. It gives a rationale for reducing CPU binding pressure. It supplies no controlled gain to apply here. Hold internal resolution fixed and count how many adjacent draws can actually share state before changing the binding model.

**DXVK and vkd3d-proton.** Translation layers see state as a guest API supplies it. A native renderer may know its pipeline list much earlier.

- [DXVK 2.0](https://github.com/doitsujin/dxvk/releases/tag/v2.0) moved eligible compilation toward shader load, with a CPU load tradeoff. Its tessellation fallback was implementation policy. Vulkan's [pre-rasterization rules](https://docs.vulkan.org/refpages/latest/refpages/source/VkGraphicsPipelineCreateInfo.html) include tessellation stages. [DXVK 2.7](https://github.com/doitsujin/dxvk/releases/tag/v2.7) removed its old state cache. Keep that distinction from a Vulkan driver pipeline cache when comparing cold launch, warm launch, restart and first draw.
- The same 2.7 release enabled descriptor **buffers** selectively, noting regressions on older hardware and possible GPU-bound losses. [DXVK 3.0](https://github.com/doitsujin/dxvk/releases/tag/v3.0) then adopted descriptor **heaps** with driver gates. [3.2](https://github.com/doitsujin/dxvk/releases/tag/v3.2) disabled heaps on AMD Windows and [3.2.1](https://github.com/doitsujin/dxvk/releases/tag/v3.2.1) temporarily disabled them on Blackwell after hangs. [vkd3d-proton 3.2](https://github.com/HansKristian-Work/vkd3d-proton/releases/tag/v3.2) chose heaps by default while retaining a buffer fallback. These are distinct mechanisms and driver histories. Establish the ordinary cached-set baseline first.

**Parallel recording has conflicting evidence.** [vkQuake 1.20](https://github.com/Novum/vkQuake/releases/tag/1.20.0) reports a faster parallel renderer without isolating secondary buffers or giving a controlled delta. [DXVK 3.0.1](https://github.com/doitsujin/dxvk/releases/tag/v3.0.1) disabled secondary buffers on desktop after rendering issues and hangs. In contrast, the author of [Godot PR 124997](https://github.com/godotengine/godot/pull/124997) reports 230 → 290 FPS on NVIDIA Vulkan, 234 → 270 on NVIDIA D3D12 and 78 → 95 on Steam Deck in a private CPU-heavy project with large lists. That is a prototype result across APIs. Compare serial recording with coarse parallel batches only after measuring remaining recording time, list sizes, load balance and driver correctness.

#### Mechanism checks outside shipped games

| Evidence | What to reproduce locally |
|---|---|
| Khronos [descriptor management](https://docs.vulkan.org/samples/latest/samples/performance/descriptor_management/README.html) reduced a CPU-heavy mobile sample from about 44 to 27 ms with caching. Its [pipeline cache sample](https://docs.vulkan.org/samples/latest/samples/performance/pipeline_cache/README.html) recreated two pipelines in 24.4 versus 50.4 ms on Mali G76. | Compare descriptor writes, dynamic offsets and immutable reuse with the same draw list. Separately time pipeline recreation under explicit cache states. Desktop results remain open. |
| [Blade's cross-vendor barrier study](https://arxiv.org/abs/2607.26506) found independent render spans fell 32.4% on RTX 5070 and 7.3% on RX 7900 XT, while a 32-pass Radeon 780M case rose 42.4%. Dependent chains showed no placement effect above the study's stability criterion. | Prove layer and resource independence first. Measure one boundary with actual R5 layouts and consumers on discrete and integrated devices. A barrier count alone cannot predict cost. |
| [StreamBench implementation and results](https://github.com/true-sim/engine/pull/383) report 1.51–1.68 → 0.82–0.98 ms graphics-queue time on RX 9070 XT for frames adding prepared content over three interleaved runs. Content was usable the next frame. The integrated case had device loss even on the earlier path. | Compare the whole dependency chain including transfer, ownership and first consumption. Same-frame misses have a different deadline. Moving work off the measured queue can improve that queue's number alone. |

For attribution, compare matched R4 and Vulkan before and after common repairs, then toggle one Vulkan mechanism with the shared work fixed. Less copying, hashing and overdraw can help either API. Explicit queue, barrier and recording control also exist in D3D12. Only the within-Vulkan comparison isolates the incremental effect of a specific implementation here.

### Books and example code

These pointers use publisher contents and companion source listings. Check current API requirements in the [Vulkan specification](https://docs.vulkan.org/spec/latest/).

- Graham Sellers with John Kessenich, [*Vulkan Programming Guide*](https://www.pearson.com/en-us/subject-catalog/p/vulkan-programming-guide-the-official-guide-to-learning-vulkan/P200000009086/9780134464688). Chapters 2–5 cover resources, queues, transfers and presentation. Chapters 11–12 cover synchronization and retrieving data. The book predates synchronization2 and dynamic rendering.
- Marco Castorina and Gabriel Sassone, [*Mastering Graphics Programming with Vulkan*](https://www.packtpub.com/en-us/product/mastering-graphics-programming-with-vulkan-9781803230207). Chapters 2–3 connect descriptor indexing and pipeline caches to loading and parallel recording. Chapters 4–5 cover frame graphs and async compute. Chapters 6–8 cover GPU culling, clustered lights and mesh-shader shadows. The full text was checked later. See the [findings and corrections](#lessons-from-mastering-graphics-programming-with-vulkan).
- Sergey Kosarevsky, Viktor Latypov and Alexey Medvedev, [*Vulkan 3D Graphics Rendering Cookbook*, second edition](https://github.com/PacktPublishing/3D-Graphics-Rendering-Cookbook-Second-Edition). The [publisher's build list](https://github.com/PacktPublishing/3D-Graphics-Rendering-Cookbook-Second-Edition/blob/main/CMakeLists.txt) puts descriptor indexing in `Chapter08/01_DescriptorIndexing`. Compare `Chapter11/01_CullingCPU` and `02_CullingGPU` alongside `03_DirectionalShadows` and `05_LazyLoading`.

## Game thread, renderer architecture and GPU-driven rendering

**By Claude Opus 5.6 · Research contributions by GPT-6.3 Astra and Gemini 4 Neon · 31 December 2026**

**Stop rechecking unchanged meshes before adding threads or indirect draws.** On the traced successful path, R5 Vulkan reads the vertex and index data of each selected rigid part eight times and each distinct world skin mesh seven times per frame. Each pass computes the same hash again. On the slow half of the test walk this is estimated at about 45 ms of a 66 ms frame. The estimate comes from logs and source. A direct timer or an A/B run still has to confirm it.

The order of work that follows:

1. Confirm the cost with one diagnostic switch.
2. Validate each frame once and use that result, instead of validating it again after the swapchain image is acquired.
3. Make each mesh and texture an immutable object that is checked once.
4. Give the frame packet one owner and a clear submission state.
5. Record independent passes on separate threads.
6. Try indirect draws on opaque static shadow casters, then widen only if it pays.

Steps 1 to 4 address engine and integration costs that can also arise on DX11.

### How to read the evidence

| Label | Meaning |
|---|---|
| **Observed** | Read directly from source or a retained log |
| **Calculated** | Arithmetic or a fit on observed values |
| **Inferred** | The best current explanation, still open to refutation |
| **Proposed** | Not built or tested |

Source locators use commit `42ea14b84`. The logs come from build `51a6b2fac`, which has the same renderer source. **R4/** means `ogsr_engine/Layers/xrRenderPC_R4/`, **I/** means `ogsr_engine/Include/`, **G/** means `tools/renderer_research/nativevk/game/` and **W/** means `tools/renderer_research/nativevk/wsi/`. Nothing was built, run or captured for this chapter.

### One frame, from the engine to the queue

All of this happens on the render thread, in this order (*observed*):

| Step | What happens | Where |
|---|---|---|
| Collect | Particle, bone and sector jobs are joined, then the dynamic walk runs | `R4/level_collect_render.cpp:101–131` |
| Prepare | Bridges convert meshes, check them and resolve history | `R4/level_rigid_bridge.h`, `R4/level_skin_bridge.h` |
| Accept | The view is copied, marshalled, packed and checked | `R4/vk_level_backend.cpp:659–723` |
| Flush | The UI is added and the frame goes to the Vulkan module | `R4/vk_level_backend.cpp:732` |
| First validation | The module builds full plans, then **discards them** | `G/game.cpp:1195`, `G/world.cpp:1935–1938` |
| Acquire | Waits for the slot fence and gets a swapchain image | `G/game.cpp:1226` |
| Uploads | Light, shadow and cube images | `G/game.cpp:1269`, `:1293` |
| Second validation | The same plans are built again | `G/world.cpp:2363` |
| Record and submit | One command buffer, one submission | `W/vkwsi.cpp:465–474` |

The dynamic walk is started and waited for straight away (`R4/level_collect_render.cpp:130–131`), so it adds scheduling without overlap.

### Where the mesh checks are

The hash is byte-by-byte FNV-1a over the whole vertex and index buffer (`I/level_rigid.h:122–132`). The validator also scans every index in the draw range and every vertex value (`:149–185`).

| Pass (*observed*) | Rigid part | World skin mesh |
|---|---:|---:|
| Harvest | 1 | first build only |
| Prepare: current check, history, final check | 3 | 3 |
| Marshal | 1 | 1 |
| `checkSources` during packing | 1 | 1 |
| Module, before acquire | 1 | 1 |
| Module, after acquire | 1 | 1 |
| **Every frame** | **8** | **7** |

<details><summary>Locators for each pass</summary>

- **Rigid:** `R4/level_rigid_bridge.h:462`, `:590`, `:595`, `:600`, where the history step checks through `I/level_rigid.h:258`; `I/vk_rigid.h:457`; `I/vk_frame.h:1876`; `G/world.cpp:1308`, reached twice through `:1827`.
- **World skin:** `R4/level_skin_bridge.h:761` (first build), `:967`, `:972`, `:977`; `I/vk_skin.h:742`; `I/vk_frame.h:1878`; `G/world.cpp:1418`, twice.
- **Hands:** 10 passes, or 12 with HUD equipment active. The extra checks are in `R4/level_live_bridge.h:2633` and `:3260`, `I/vk_frame.h:1866` and `G/world.cpp:1479`.
- **HUD equipment:** 6 passes. `R4/level_equipment_bridge.h:365`, `:372`, `:377`; `I/level_equipment.h:145`, twice; `I/vk_frame.h:2245`.

</details>

Skinned meshes are checked once per unique mesh in each pass (`I/level_skin.h:362–372`). Rigid parts are not shared at all: every `Draw` owns its vertex and index arrays (`I/level_rigid.h:65`). They are also copied in the view copy (`R4/vk_level_backend.cpp:671`), in both module validations (`G/world.cpp:1302–1305`) and in the slot upload (`G/world.cpp:1641–1647`).

### What the checks appear to cost

The retained validation walks log one row just before the engine accepts a view and one just after. That interval contains exactly two whole-mesh passes and no Vulkan call. Two fixed log rows fall inside it whatever the scene contains, so logging cannot create a cost per part.

A second interval, inside the module, contains one pass. It has no fence or acquire wait.

| Fit over two walks (*calculated*) | Skinned mesh | Rigid part | R² |
|---|---:|---:|---:|
| Accept interval, two passes | 0.053 ms | 0.091–0.094 ms | 0.95–0.96 |
| Accept interval, per pass | **0.027 ms** | **0.046 ms** | |
| Module interval, one pass | 0.029 ms | 0.039–0.041 ms | 0.88–0.91 |

The two intervals run different code at different points in the frame, and they agree on the price of a pass.

Multiplying by the number of passes gives about 0.19 ms per skinned mesh and 0.37 ms per rigid part, every frame.

#### Checking against a walk without validation

The prices come only from validation runs. The table applies them to a separate walk with validation off, matched by position on the road. The camera faces the opposite way on the return.

| Road position X | Frame, outbound | Estimated checks | Frame, return | Estimated checks |
|---|---:|---:|---:|---:|
| −110 to −100 | 30.8 ms | 20 ms | 69.9 ms | 50–52 ms |
| −100 to −90 | 32.1 ms | 19–20 ms | 63.9 ms | 42–44 ms |
| −90 to −80 | 30.4 ms | 18–19 ms | 63.0 ms | 40–43 ms |
| −80 to −70 | 33.6 ms | 20 ms | 58.1 ms | 36–38 ms |

The estimate explains about 65 to 80% of the slowdown between the two directions. Across all 21 or 22 matched road sections, it tracks the frame time with R² 0.96 to 0.98 (*calculated*).

#### How strong this is

This is good evidence for the leading cause. It is not proof.

- Log rows have a resolution of 1 ms. The fits rely on about 2,500 frames per run.
- The intervals include copies and other work per part, so the price of a hash alone is somewhat lower.
- The estimate assumes that all passes cost the same.
- Skinned and rigid counts rise together (correlation 0.81 to 0.83). Their individual prices are less certain than their sum.
- Shadowed lights also double on the return. The frame time rises 1.1 to 1.3 times as fast as the estimate, so something else grows with the scene too.
- Object counts come from the validation walks. The walk without validation did not log them.
- No hands or HUD equipment were present in the fitted frames.

### Texture and geometry checks on first use

A model texture that is new to both image stores is read in full **eight times** before its first frame is submitted (*observed*):

| Where | Passes |
|---|---:|
| Decode: inspect, hash, validate (`R4/level_model_images.h:224`, `:250`, `:253`) | 3 |
| Model store: before acquire, after acquire, and inside `prepare` (`G/deferred_model_assets.cpp:564`, `:891`) | 3 |
| Light store: inspect, then check the readback (`G/textures.cpp:573`, `:725–750`) | 2 |

With the light readback check off the total is seven. New model geometry is read five times.

The same texture can enter both stores because `lightImages` uploads the shared image table on the display route (`G/game.cpp:243–321`). The logs count images in each store but do not list matching identities, so **the number of real duplicates is unknown**. Do not multiply the uploaded bytes by eight and call it a measurement. Log the image hash, format, extent and mip count in both stores first.

First-use hitches and the slow return leg are separate problems. The first is a burst on a few frames. The second is a cost on every frame.

### Proposed repairs, smallest first

#### 1. Confirm the cost

Add a diagnostic switch that skips the repeated mesh checks and keeps the first one. Then compare paired runs:

- Use the same route points on the outbound and return legs, with the same actors, poses, lights and geometry.
- Record exclusive CPU timers in memory and write them out after the run.
- Restore the checks at the end to show that the cost comes back.

**The claim holds** if the gap between the legs shrinks by the time the timers saved, the whole frame shrinks by a similar amount, and no wait grows to replace it. **It fails** if the checks take less than about half of the estimate.

Vulkan validation adds a lot of time elsewhere, so use it only for correctness here.

#### 2. Validate once per frame

The module validates before acquire so that a bad frame never takes a swapchain image. Keep that. Return the plans and use them after acquire.

**Expected saving:** one pass per mesh and one set of rigid copies, or about 6 ms on the return leg (*calculated*). New model textures also lose one pass. This is the smallest useful change.

#### 3. Check each mesh once in its life

Make a mesh an immutable object with its vertices, indices, hash and limits. Check it at creation. Draws then hold a reference and carry only the values that change each frame.

The code already has a pattern for this: `level_equipment_bridge::rigidMesh` returns a cached entry for a mesh (`R4/level_equipment_bridge.h:410`, used at `R4/level_collect_dsgraph.cpp:1276`).

| Must stay the same | How |
|---|---|
| Hash values in receipts and logs | Carry the stored hash. Do not change the hash function |
| Per-frame checks | Still check matrices, history, ranges and counts |
| Detection of damaged data | Keep the full check in diagnostic and scored runs |
| Mesh lifetime | The entry holds a reference to its source. Level unload clears the cache |

After that, upload each mesh to the GPU once instead of copying it into every slot on every frame.

#### 4. Three smaller repairs

- Move the view into `pending` instead of copying it, after checking that the caller no longer reads it.
- Hash a texture once at decode. Pass the proven hash on with its size and shape.
- Run the dynamic walk inline, since the thread waits for it anyway. Keep the order of observations: early sun graph, then light export, then the dynamic walk, then the late pose fetch.

### Stale plans and borrowed memory

#### When a validated plan may be reused

Plans currently do not depend on the slot, swapchain size or submission serial. Nothing between the two validations changes the scene, the packed packet or the level (*observed*, `G/game.cpp:1195–1300`). Reuse is therefore safe under these rules (*proposed*):

| Rule | Reason |
|---|---|
| The plan is move-only and is consumed once | It cannot survive into another frame |
| It records the frame number, world generation, scene generation and packet address | A mismatch rejects the frame before recording |
| It is dropped when acquire is skipped or the size changes | `submitFrame` returns early in both cases |
| It never stores "this image is resident" | The model store can change while the frame is prepared |
| `DeferredModelAssets::prepare` still resolves residency itself | It is the last point before recording |

Tree instance data is the exception to watch. The plan stores offsets, but the bytes are still read from the caller's memory after acquire (`G/world.cpp:2397–2399`). The scene must stay alive until recording ends, as it does today.

A planted fault must prove the guard: change one matrix or the generation after validation, and the frame must be rejected.

#### Who owns what

| Data | Owner today | Borrowed by | Ends when |
|---|---|---|---|
| Collected view, bindings, batches | `Pending` (`R4/vk_level_backend.cpp:62–74`) | Scene and packed view | The next submit |
| Packed arrays | `vk_frame::Storage`, non-movable (`I/vk_frame.h:1887–1894`) | `pending.frame`, the module | The next pack, or `releaseView` |
| Scene and packed packet | Stack of the module's `submit` | Recording | Return from the call |
| UI arrays | Local to `flush` | The module | Return from the call |
| Slot buffers | `MappedBuffer` | Descriptors, GPU | The slot fence signals |
| Model images | `DeferredModelAssets` | Descriptors, GPU | The store is destroyed |

This works because everything happens inside one call on one thread. **It stops working as soon as a job outlives the call.** Jobs also need their own command and descriptor pools, because Vulkan [leaves that synchronization to the application](https://docs.vulkan.org/guide/latest/threading.html).

#### An immutable frame packet

Bungie's Destiny moved from copying large parts of game state to [a frame packet of about 1 MB](https://advances.realtimerendering.com/destiny/gdc_2015/Tatarchuk_GDC_2015__Destiny_Renderer_web.pdf), compared with about 10 MB in Halo: Reach. The packet is filled at a fixed point, then read by jobs without locks. That fits R5 (*proposed*):

1. The collector fills one packet object and seals it.
2. Sealing moves it to `shared_ptr<const FramePacket>`. No code can write to it afterwards.
3. Meshes and textures inside it are shared immutable objects, not copies.
4. UI data is part of the packet, or a second sealed object joined before submission.
5. The packet is released when the CPU no longer needs it. GPU resources are released when their submission completes.

In C++ terms, today's design is a `string_view` into the caller's locals. The packet turns it into shared ownership of const data.

### Submission states

Model images are entered in the resident map during preparation, before the queue submission (`G/deferred_model_assets.cpp:1073–1098`, `W/vkwsi.cpp:471`). If recording fails in between, the map lists images whose upload never ran. That is harmless today because any failure after acquire stops the renderer. It becomes a real fault once a failed frame can be retried.

| State | May do | On failure |
|---|---|---|
| Collected | Be edited by the collector | Drop |
| Sealed | Be read by jobs | Drop |
| Validated | Acquire an image | Drop the plan. No GPU state has changed |
| Recording | Create resources and list them as pending | Destroy pending resources and reset the command buffers |
| Submitted, serial N | Publish pending resources as resident | Keep everything alive until N completes |
| Completed | Reuse the slot and free retired resources | None |

Four details matter:

- **Submitted does not mean shown.** The serial advances before the present call, which can still report an outdated swapchain (`W/vkwsi.cpp:474–500`). Uploads are valid in that case. Publish on submission, not on display.
- **A failed recording still holds a swapchain image.** Its acquire semaphore is already signalled or pending. Before a retry, either submit an empty frame that waits on it or recreate the swapchain resources.
- **Size buffers first.** `MappedBuffer::ensure` destroys the old buffer when it grows (`G/buffers.h:72–97`). That is safe now because each slot has its own buffer and its fence has signalled. For shared buffers or cached descriptors, use this order: calculate sizes, grow, freeze, write descriptors, record. A cached descriptor must store the buffer generation it was written for.
- **Retire by serial.** A shared target replaced during a resize goes on a list with the last serial that used it, and is destroyed when that serial completes. The existing slot fences are enough to track this.

### One image store, two kinds of identity

Sharing images between the light and model stores needs a clear split (*proposed*):

| Logical lookup | Physical image |
|---|---|
| Name, role and `.seq` animation frames | Content hash, format, extent, mip levels, cube or 2D |
| sRGB or linear view, swizzle | `VkImage`, memory, usage flags |
| Belongs to a scene | Shared and reference counted |

The model store creates images without `VK_IMAGE_USAGE_TRANSFER_SRC_BIT` (`G/deferred_model_assets.cpp:819`), while the light store reads its uploads back to check them. Record a **verified** flag on each physical image. In scored runs, a lookup that finds an unverified image must verify it or fail. It must never count as a pass because the image happened to be present.

### Threads and jobs

#### What to parallelize, in order

| Step | Why here | Condition |
|---|---|---|
| Remove repeated checks | Hashing on eight threads is still wasted work | None |
| Prepare meshes and lights in jobs | Independent items, no Vulkan calls | Sealed packet. Results are joined in the original order |
| Record sun and local shadows separately | Each has its own recorder and rendering scope | Separate command pools. Per-pass CPU time is known |
| Split the G-buffer | One long scope | Only if it is still a measured cost |
| Move Vulkan work off the engine's thread | Largest change to lifetimes | The packet owns everything it needs |

#### Recording a pass on several threads

See the [Cordon cascade counts](DX12.md#recording-and-submission) before splitting sun work. The measurements are from DX12. Check the Vulkan distribution independently.

Passes with their own rendering scope can go into separate **primary** command buffers. Submit them in order, in one batch. No secondary command buffers are needed. The presenter currently submits exactly one command buffer (`W/vkwsi.cpp:465`), so it must accept a list.

Splitting one pass, such as the G-buffer, has two options:

| Option | Rules | Experience elsewhere |
|---|---|---|
| Suspend and resume a rendering scope across primaries | Rendering info must [match apart from the flags](https://docs.vulkan.org/refpages/latest/refpages/source/VkRenderingFlagBits.html). The resuming part must be [later in the same submission's command buffer list](https://docs.vulkan.org/spec/latest/chapters/cmdbuffers.html), with no draw, dispatch, barrier or other pass between | No comparable production result found |
| Secondary command buffers | Must inherit the attachment formats | [DXVK 3.0.1](https://github.com/doitsujin/dxvk/releases/tag/v3.0.1) disabled them on desktop GPUs after "hard-to-debug rendering issues and GPU hangs" |

Use one command pool per recording thread and frame slot. NVIDIA suggests [L × T + N pools](https://developer.nvidia.com/blog/vulkan-dos-donts/) for L buffered frames, T threads and N extra pools for secondaries. A pool may be reset only when [none of its command buffers is pending](https://docs.vulkan.org/refpages/latest/refpages/source/vkResetCommandPool.html).

#### What other projects report

| Project | Result | What it says for R5 |
|---|---|---|
| [Godot PR 124997](https://github.com/godotengine/godot/pull/124997), open | One CPU-bound project: 230 to 290 fps on NVIDIA Vulkan, 234 to 270 fps on D3D12 | Parallel recording can pay, and not only on Vulkan. The author calls it "definitely a risky change" |
| [X-Ray Monolith PR 976](https://github.com/themrdemonized/xray-monolith/pull/976), merged 30 December 2026 | DX11 deferred contexts for static geometry, grass and sun cascades. No timings given. Light jobs are off by default | A related engine can record in parallel on **DX11**. It is the right baseline for any claim about threading |

### GPU-driven rendering in small steps

The test walk has about 930 G-buffer draws and 1,500 to 1,740 sun shadow casters per frame. That is modest. The aim is less CPU work per draw, not more objects.

#### What each draw costs today

| Pass | Work for each draw (*observed*) |
|---|---|
| G-buffer | Bind buffers and one descriptor set with a dynamic offset. The pipeline is bound only when it changes (`G/deferred_surface.cpp:1183–1214`) |
| Shadow casters | Allocate and write a **new descriptor set**, bind the pipeline, bind buffers, draw (`G/caster_recorder.cpp:232–275`, `:341–365`) |

**Fix the shadow path before going indirect.** All opaque static casters in one shadow view use the same transform and an alpha reference of zero, so they can share one descriptor set. That removes most of the work with ordinary draws. Then measure again.

#### First indirect pass: opaque static shadow casters

This pass is the safest candidate for three reasons:

- **No draw ID is needed.** The shader uses only the transform of the shadow view.
- **Draw order does not affect the result.** The pass keeps the nearest depth, and the same pipeline draws the same triangles.
- **It is easy to compare.** The shadow map must match byte for byte.

First collect a histogram of run lengths. A run is a sequence of draws with the same pipeline, buffer, vertex stride and shadow view. Vertex buffers currently use a separate byte offset for each source buffer (`G/caster_recorder.cpp:347–354`). Draws can merge only if that offset is a multiple of the stride, so that it can move into `vertexOffset`. Index buffer offsets must move into `firstIndex` in the same way. Cutout casters in between also break runs, so count runs both in today's order and with opaque casters grouped first.

**Go ahead only if** most casters fall into runs of 16 or more. That number is a starting guess. Then compare four versions:

| Version | Requires |
|---|---|
| A. Ordinary draws with the shared descriptor set | Nothing new |
| B. [`vkCmdDrawMultiIndexedEXT`](https://docs.vulkan.org/refpages/latest/refpages/source/VK_EXT_multi_draw.html), a CPU array of draws | `VK_EXT_multi_draw` |
| C. `vkCmdDrawIndexedIndirect` with a CPU-written buffer | `multiDrawIndirect` |
| D. As C, with GPU culling and compaction. Follow the [counter and overflow rules](#rules-for-gpu-culling) | `drawIndirectCount` and a compute pass |

Keep the simplest version that wins. Building commands on the CPU can cost more than it saves: [one voxel engine](https://github.com/gkehren/ft_vox/pull/121) measured recording at 0.31 ms before and 0.36 ms after moving to indirect draws, with no change in frame time.

#### Second step: passes that need a draw ID

Cutout casters and the G-buffer need a texture and constants for each draw. At this pin the shaders use neither an instance ID nor a draw index.

| Method | Works in | Watch for |
|---|---|---|
| [`DrawIndex`](https://docs.vulkan.org/refpages/latest/refpages/source/DrawIndex.html) plus a base value for each run | Indirect and multi-draw | Starts at zero for **every call**. Needs `shaderDrawParameters`. Pass it to the fragment shader as a flat value |
| `firstInstance` | Direct and indirect | Must be [zero in indirect commands](https://docs.vulkan.org/refpages/latest/refpages/source/VkDrawIndexedIndirectCommand.html) unless `drawIndirectFirstInstance` is enabled. Conflicts with instanced trees |

**Recommended contract** (*proposed*): keep `firstInstance` at zero and read `drawMap[runBase + DrawIndex]`. The map returns the original draw number. The G-buffer must still write `visual + 1` (`I/level_surface_shader.h:647`), because the parity tools use it.

If the shaders ever use `SV_InstanceID`, check the compiler flags. By default [DXC maps it to `InstanceIndex`](https://github.com/microsoft/DirectXShaderCompiler/blob/main/docs/SPIR-V.rst), which includes `firstInstance`. HLSL on DirectX does not include it. The option `-fvk-support-nonzero-base-instance` restores the DirectX meaning, and the current build does not set it (`G/compile_deferred.py`).

Different textures in one run also need descriptor indexing. Start with a bounded array, mark the index `NonUniformResourceIndex`, and keep the per-draw path as the fallback.

#### What production examples show

**id Software merged whole groups of meshes.** In [DOOM Eternal](https://advances.realtimerendering.com/s2020/RenderingDoomEternal.pdf), a compute pass culls triangles from up to 256 meshes and writes one index buffer for a single indirect draw. The team reports up to 5 ms of GPU savings in dense scenes and similar CPU savings. It required one pipeline for each group, fully bindless resources and one shared vertex pool. R5 has none of these yet.

**Multi-draw can win big or lose big.** [Paradise Engine](https://github.com/ParadiseEngine/ParadiseEngine/pull/645) published both results on an RX 6900 XT:

| Scene | Backend | Frame time, off → on |
|---|---|---:|
| 382 shadow views | Vulkan | 155.0 → 19.9 ms |
| 60 shadowed lights, 4,000 meshes | D3D12 | 188 → **956 ms** |

The author explains the loss: the renderer now drew 268 shadow views instead of 40. **Always compare the work done as well as the time.** These are self-reported results from a small engine, run through Dawn.

**Culling must beat its own cost.** Capcom's [RE Engine figures](https://gpuopen.com/download/gdc-2019-s4-optimization-techniques-re2-dmc5.pdf#page=64) went from 15.84 to 15.61 ms with culling alone, then to 12.34 ms after reducing barriers.

### What Vulkan offers beyond DX11

| Technique | DX11 | DX12 | Vulkan |
|---|---|---|---|
| Hash once, share meshes, reuse the plan | Yes | Yes | Yes |
| Shared constants for shadow casters | Yes | Yes | Yes |
| Recording on several threads | Deferred contexts | Command lists | Command buffers |
| Many indirect draws in one call | Vendor extensions only | Yes | Yes |
| GPU-written draw count | No | Yes | Yes |
| Large texture arrays indexed in shaders | No | Yes | Yes |
| Explicit barriers and memory lifetimes | No | Yes | Yes |
| Mesh shaders | No | Yes | Extension |
| Draws from a CPU array, `VK_EXT_multi_draw` | No | No direct equivalent | Extension |
| Suspend and resume a pass across command buffers | No | Yes, render passes | Yes |
| GPU-chosen shaders, [`VK_EXT_device_generated_commands`](https://docs.vulkan.org/refpages/latest/refpages/source/VK_EXT_device_generated_commands.html) | No | Partly, through `ExecuteIndirect` and work graphs | Extension |

**Vulkan's real advantage over DX11 is fewer, larger calls with explicit lifetimes.** Most of that is shared with DX12. The features specific to Vulkan are worth a test only after the shared repairs.

#### Ambitious options

| Option | Interesting because | Not yet because |
|---|---|---|
| Persistent GPU scene | Static level data is uploaded once and only changes are sent | Needs shared meshes and stable IDs first |
| GPU culling for each shadow view | Many views see the same static casters | Needs winning indirect draws and pass timings |
| Device-generated commands | The GPU can switch pipelines, buffers and constants without the CPU | R5 has few pipelines. Driver and capture tool support are unverified here |
| Mesh shaders | Fine culling in small clusters | Every asset needs conversion and a fallback. The logged model meshes average about 875 vertices, so there may be little to cull |

### Feature gates and fallbacks

The renderer requires Vulkan 1.3 with dynamic rendering and synchronization2 (`W/vkwsi_context.cpp:145–290`). It enables none of the indirect features below.

| Feature | Query and enable | If it is missing |
|---|---|---|
| `multiDrawIndirect` | `VkPhysicalDeviceFeatures`. Also respect `maxDrawIndirectCount` | Loop over ordinary draws |
| `drawIndirectFirstInstance` | `VkPhysicalDeviceFeatures` | Not needed with the recommended contract |
| `drawIndirectCount` | `VkPhysicalDeviceVulkan12Features` | Fixed count, culled draws get zero instances |
| `shaderDrawParameters` | `VkPhysicalDeviceVulkan11Features` | Per-draw path |
| Descriptor indexing | The exact features used, in `VkPhysicalDeviceVulkan12Features` | Per-draw descriptor sets |
| `VK_EXT_multi_draw` | Extension and its feature | Version A or C |
| Device-generated commands, mesh shaders | Extension and its features | Never the only path |

- Choose a path once at startup and log it with the reason.
- Being available is not enough. A feature must be enabled when the device is created.
- The memory budget query is different. It is a physical-device query, so R5 may use it [once the device lists the extension](https://docs.vulkan.org/spec/latest/chapters/initialization.html), as it does now (`G/game.cpp:1378–1383`).
- Test the fallback in every release. An unused fallback breaks unnoticed.

### Parity gates and stopping rules

First show that two runs of the old build give identical raw targets. Then:

| Change | Must be identical | Planted fault that must fail |
|---|---|---|
| Validate once | All raw targets, receipts, reject reasons | A matrix changed after validation. A plan kept after a skipped frame |
| Shared meshes | Hash values, draw order, all raw targets | One vertex changed after creation, in a checked run |
| Hash once at decode | Image hashes, and the **first** frame that uses each image | One wrong mip level. One unverified image found by lookup |
| Publish after submit | Resident set after a normal frame | A recording failure between preparation and submission |
| Threaded recording | All raw targets, over many runs | Two command buffers submitted in the wrong order |
| Indirect casters | Shadow maps, draw and triangle counts | One missing command. One wrong `vertexOffset` |
| Draw ID | The ID target and all raw targets | `runBase` off by one. `DrawIndex` assumed to continue between calls |

After this, compare with R4 using the existing gates. Those gates alone are too loose for an optimization, because a small local error can pass them.

Run a clean validation pass separately. Synchronization validation [does not cover host access or indirect buffer reads](https://github.com/KhronosGroup/Vulkan-ValidationLayers/blob/main/docs/syncval_usage.md), so staging uploads and indirect commands need the planted faults as well.

**Stop and reconsider if:**

- the diagnostic switch does not shrink the gap between the walk directions;
- a CPU saving returns as a longer fence wait;
- the median improves but p99 or the worst frame gets worse;
- threaded recording uses more total CPU time without a shorter frame;
- the indirect version does not beat version A.

### What remains unverified

- The exclusive cost of any CPU stage. No stack profile or in-memory timer exists.
- The cost of recording and descriptor work without validation.
- All GPU pass times, and therefore any benefit from GPU culling.
- How many textures are really new to both stores.
- Run lengths, and whether vertex offsets are multiples of the stride.
- Performance with hands or HUD equipment on screen.
- Suspend and resume, multi-draw and device-generated commands on this project's drivers.
- Results from other projects on this hardware.

### Reproducing the log analysis

Inputs are under `D:/BzExcluded/R5/Vulkan/N7` and were only read. The scripts and input hashes are in `V:/BzExcluded/R5-Archive/Vulkan/N9-research-r3-opus-20261231`.

1. **Accept interval.** For each frame in both `walk-02` logs, take the time from the `LEVELFRAME` row to the first `LEVELSUN` row. Drop the first 60 frames and any frame with new geometry.
2. **Module interval.** Take the time from the `R5VK light images` row to the `light targets prepared` row, using only frames that uploaded nothing.
3. **Fit.** Use least squares against skinned meshes, rigid parts, sun casters and shadowed lights, plus a constant. Repeating the accept fit on differences between frames 60 apart gives 0.055–0.062 ms per skinned mesh and 0.082–0.087 ms per rigid part.
4. **Position match.** Split each walk at its farthest point. Take median frame times from `walk-01` and median counts from `walk-02` in 10 m sections. Leave out the starting section, where the player stands still.
5. **Prices.** Seven passes at 0.027 ms and eight at 0.046 ms, rounded to 0.19 and 0.37 ms.

**Author: Gemini 4 Neon (High) · Credits: GPT-6.3 Astra (Codex), Claude Opus 5.6 (Claude Code) · 31 December 2026**

## GPU execution, memory and binding in R5 Vulkan

**Scope and evidence rules.** This chapter covers GPU execution, safe upload batching and publication, descriptor and pipeline caching, memory allocation and budgeting, target payload math and dead stores, lighting, window-system presentation (WSI), queues, synchronization2, Vulkan-specific capabilities beyond DX11, feature queries, parity gates, and an ordered experimental plan for the native R5 Vulkan renderer. No build, game run, GPU capture, or benchmark was executed for this document. All source locators are verified against `OGSR-vulkan-research` at commit `42ea14b84` (`vulkan-n7-v6-c2`); retained diagnostic walk logs come from commit `51a6b2fac`, which differs from `42ea14b84` by two documentation, checker, and limits commits with identical renderer source. Path shorthand: **G/** = `tools/renderer_research/nativevk/game/`, **W/** = `tools/renderer_research/nativevk/wsi/`, **I/** = `ogsr_engine/Include/`. Evidence labels are separated throughout: *observed* (verified in source or retained logs), *calculated* (exact arithmetic on observed formats or counts), *inferred* (hypothesis needing direct measurement), and *proposed* (untested change or experiment). Because the renderer has zero GPU timestamp queries today, **no GPU saving is assumed anywhere in this chapter**; every GPU pass cost and potential reduction is treated as a hypothesis to be measured. Nothing here prescribes a hardware feature floor or assigns engineering work.

### Executive summary

1. **Measure GPU passes before optimizing them.** There are zero `vkCreateQueryPool` sites across `G/` and `W/` (*observed*). Until per-pass `vkCmdWriteTimestamp2` ranges and nested exclusive CPU spans exist on a clean run (validation off, RivaTuner unloaded, matched plain-OGSR route), no GPU pass duration or saving is established.
2. **Eliminate synchronous per-image upload stalls and redundant hashing safely.** On first-use texture bursts, `lightImages` (`G/game.cpp:243–321`) and `cubeViews` (`:355–387`) allocate, stage, submit, fence-wait, read back, and byte-compare each missing image individually while holding an acquired swapchain image. Recording copies into the open frame command buffer with two-phase **post-submit publication** (never publishing before `vkQueueSubmit2`), sharing one physical image store beneath the light and model lookups, and eliminating repeated FNV-1a scans address the largest measured first-use stall without relaxing parity or scored readback proofs.
3. **Cache unchanging descriptors, shadow meshes, and pipelines.** `DeferredSurface::prepare` (`G/deferred_surface.cpp:890–1066`) and `CasterRecorder` (`G/caster_recorder.cpp:232–275`) allocate and rewrite descriptor sets per draw; `CasterRecorder::prepare` re-copies every shadow model mesh per frame (`:293–321`); 12 `vkCreateGraphicsPipelines` sites operate with `VK_NULL_HANDLE` caches and duplicate pipelines across both slots (68 caster pipelines for 17 states). Fixing these requires core Vulkan 1.3 only, provided growing `MappedBuffer` handles (`G/buffers.h:72–97`) are isolated by generation or fixed sizing.
4. **Target math and dead stores offer clean, localized trials before any render graph.** On uncaptured frames the clean target may have no reader. The earlier swapchain output can be overwritten by `DisplayChain` → `PhasePp` → `DisplayPass` (`LOAD_OP_DONT_CARE`, `G/deferred_lighting.cpp:759–765`, `G/display_pass.cpp:174`). The listed GPU-only targets occupy up to **267.19 MiB per slot** at 2560×1440 (*calculated*), and five full-screen `RGBA16F` copies move 28.125 MiB each way — though sky/weather scratch reuse of `Accum` (`G/deferred_weather.cpp:1433–1492`) blocks naive target collapse.
5. **Preserve original light indices in ordered light culling, and drop unused fallback CPU work first.** `PSAccum` iterates over up to 1,024 lights per pixel (`G/local_lights.cpp:42,188–189`), while `DeferredLighting` also clears, copies, flushes, and binds an unused 64 KiB fallback table on every normal stage-lit frame (`G/deferred_lighting.cpp:680–708,743–750`). Conservative screen+depth bitmasks preserve original index `i`, float accumulation order, and exact FP16 parity without compute shaders or new Vulkan features.
6. **Separate portable repairs from Vulkan-specific advantages.** Upload deduplication, readback gating, dead-store skipping, static shadow caching, and CPU light masks transfer directly to DX11. Explicit-API mechanisms (precise sync2 barriers, saved pipeline caches, dedicated queues, descriptor indexing) are shared with DX12. Vulkan-only extensions (`VK_EXT_host_image_copy`, `VK_KHR_maintenance9`, `VK_EXT_descriptor_heap`, `VK_KHR_swapchain_maintenance1`, `VK_KHR_unified_image_layouts`, `VK_EXT_graphics_pipeline_library`, `VK_KHR_pipeline_binary`, `VK_EXT_present_timing`) belong behind independent feature queries and parity-safe fallbacks after core repairs are measured.

---

### Current GPU execution and memory baseline

The active gameplay route runs `submitFrame` → `Renderer::submit` (`G/game.cpp:1008`) → `World::recordDeferred` (`G/world.cpp:2349`) under ABI 17 (`I/vk_game_api.h:33`). Standalone probes (`yard`, `visibility`, `offscreen`) and legacy exports (`worldFrame`, `litFrame`, `rigidFrame`, `deferredFrame`) exercise isolated mechanisms and do not represent gameplay timing. Picture-in-picture rendering is refused on this route, and exposure is the only cross-frame GPU history target.

| Subsystem | Live state at `42ea14b84` (*observed*) | Verified source |
|---|---|---|
| API & required features | Vulkan 1.3; `VK_KHR_swapchain`, `dynamicRendering`, `synchronization2`, `robustImageAccess`, `independentBlend` required. Deferred mode requires `tessellationShader` (with `maxTessellationPatchSize >= 3`, `maxTessellationGenerationLevel >= 8`), `samplerAnisotropy`, `textureCompressionBC`; optional `maintenance4` (when tessellation is requested) and `VK_EXT`/`VK_KHR_line_rasterization` (`bresenhamLines`). | `W/vkwsi_context.cpp:150–250`, `G/game.cpp:1389–1396` |
| Queues & sync | Single graphics+presentation queue (`queueCount = 1`); compute bit checked only for load-time `mip_probe`. Two frame slots (`frames_ = 2`), one fence and one primary command buffer per slot; binary acquire and per-image `renderDone` semaphores; zero timeline semaphores. | `W/vkwsi_context.cpp:181–199,221–225`, `W/vkwsi.cpp:378–495`, `G/game.cpp:406–407` |
| Presentation | 3 swapchain images at 2560×1440, `MAILBOX` with `FIFO` fallback. Retired swapchains destroyed after `presentsSinceRetire > frames_` behind `vkQueueWaitIdle`. | `W/vkwsi.cpp:308–339` |
| Memory & budget | 15 `vkAllocateMemory` call sites in `G/` (one allocation per image, target, arena, or buffer); zero suballocator or aliasing. `VK_EXT_memory_budget` is enumerated (`G/game.cpp:1378–1383`) and queried via `vkGetPhysicalDeviceMemoryProperties2` (`:330–337`) only on new post-trim `imagePool` highs. | `G/game.cpp:324–338,1378–1383`, `G/buffers.h:91`, `G/textures.cpp:517`, `G/world.cpp:207,1163` |
| Descriptors | Classic `VkDescriptorSet`s; per-draw allocation and `vkUpdateDescriptorSets` in `DeferredSurface`, `CasterRecorder`, and `Display`; zero push descriptors, descriptor indexing arrays, descriptor buffers, or descriptor heaps. | `G/deferred_surface.cpp:906–1066`, `G/caster_recorder.cpp:232–275`, `G/display.cpp:216–246` |
| Pipelines | 12 `vkCreateGraphicsPipelines` call sites in `G/` and 1 `vkCreateComputePipelines` site (`G/mip_probe.cpp:266`), all passing `VK_NULL_HANDLE` cache (`0` `vkCreatePipelineCache` sites). Slot-owned passes duplicate identical pipelines across both slots. | `G/gpu_pass.cpp:179`, `G/caster_recorder.cpp:165–205`, `G/world.cpp:607–1535` |
| Barriers | Synchronization2 (`vkCmdPipelineBarrier2`) throughout, but 13 `VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT` barrier sites remain in `G/` (plus 1 signal mask at `W/vkwsi.cpp:459`) alongside exact-stage transitions in `LightTargets`. | `G/gpu_pass.cpp:82`, `G/local_shadow_array.cpp:84`, `G/world.cpp:2535,2724,2781`, `G/light_targets.cpp:544–569` |
| Compute & timing | Zero in-frame compute dispatches (only load-time `mip_probe`); zero `vkCreateQueryPool` sites; per-frame log rows gated behind `-r5_frame_log` or `-vk_validation`. | `G/mip_probe.cpp:266`, `I/vk_frame_log.h:1–35` |

---

### Safe upload batching and publication

#### Observed upload paths and three layers of reuse

Inside `Renderer::submit`, after `presenter.beginFrame` has already waited the slot fence and acquired a swapchain image (`W/vkwsi.cpp:379–424`), `lightImages` (`G/game.cpp:243–321`) and `cubeViews` (`:355–387`) prepare frame textures for shadows, grass, meadow, emissives, wallmarks, and display sprites:

1. **Same-slot reuse:** `lightImages` constructs a `std::vector<gamevk::ImageKey>` over all `input.imageCount` entries and compares keys plus sampler mode (`G/game.cpp:268–275`). On a hit, no set is rebuilt. On any change—even with `uploaded = 0`—a new `Textures` object replaces `cache.textures`; destroying the old set invokes `Textures::State::~State`, which calls `vkQueueWaitIdle(queue_)` (`G/textures.cpp:361–364`), stalling across the sibling in-flight slot too. `cubeViews` rebuilds its slot set whenever ordered cube hashes change (`G/game.cpp:361–367`), always with readback verification enabled.
2. **Cross-slot and revisit reuse:** `I/vk_image_pool.h:15–63` caches uploaded light-set entries across the level under a 768 MiB `capBytes` active-texel budget (`:16`). Lookup (`find`) and touch (`use`) are linear scans with `std::rotate`; `trim()` skips entries still referenced by a slot (`use_count() != 1`, `:50`), so live slot pins can hold the pool above cap. Weather maintains a separate cache with slot pins, preflight, and staged cube uploads (`G/deferred_weather.cpp:1555–1754`).
3. **Cross-consumer duplication (`lightImages` vs `DeferredModelAssets`):** `I/vk_frame.h:1021` requires a single shared frame image table, while `G/submit_check.h:178–223` compacts model indices and retains `.seq` animated siblings (`I/vk_deferred_packet.h:409–424` expands every animation frame of a `.seq` texture on first sight). `lightImages` populates `imagePool` for the shared table; `DeferredModelAssets::prepare` (`G/deferred_model_assets.cpp:887–1095`) independently allocates and uploads model images into its own resident store, keyed on normalized name and content validation (`:505–572,685–696`). Crucially, model-only images are created without `VK_IMAGE_USAGE_TRANSFER_SRC_BIT` (`:790,819`), which `Textures::State::upload` requires for verified readbacks (`G/textures.cpp:678`).

For every `imagePool` miss, `Textures::State::upload` (`G/textures.cpp:565–755`) inspects and hashes the source bytes, creates a `VkImage`, view, and dedicated `vkAllocateMemory` (`:517`), stages mip bytes, records a copy, transitions to `TRANSFER_SRC_OPTIMAL` and copies back to a host-visible readback buffer (when `verify_` is true), calls `submitAndWait` (per-image `vkQueueSubmit` + fence wait), invalidates readback memory, and runs row-by-row `std::memcmp` plus FNV-1a verification (`:723–750`).

#### Diagnostic walk arithmetic and verification controls

In the retained diagnostic walk `D:/BzExcluded/R5/Vulkan/N7/walk-01/runs/plain-attempt-01` (RTX 3090, validation off; diagnostic only—not a benchmark due to a failed route check, loaded `RTSSHooks64.dll`, windowed focus changes, and single run):

* At `16:20:08.268` (inside a 369.8 ms tick interval), 61 light-image misses (25.7 MB) and 68 pool shares took **68.2 ms set wall time** (*observed*), containing **67.8 ms summed uploads**: **1.0 ms** packing, **21.4 ms** submit-and-wait, **18.8 ms** host readback verification, and **26.6 ms** unsplit inside uploads (*observed* / *calculated* residual). Across 101 validation-off upload sets (568 images, 200 MB), readback verification scales linearly at **0.75 ms/MB** ($R^2 = 0.999$, *calculated*, matching the ~1.33 GB/s FNV-1a + `memcmp` loop; validation-on sets match at 0.755 ms/MB).
* **Do not infer a fixed "40 ms recoverable" bound.** The 21.4 ms submit-and-wait can absorb earlier queued GPU work draining ahead of the fence, and `Textures::State::upload` also runs a full source inspect + FNV-1a scan inside the 26.6 ms residual (*observed* at `G/textures.cpp:573–601`, *inferred* ~19 ms at the same rate). Likewise, `OGSR_VK_NO_UPLOAD_VERIFY=1` (`G/game.cpp:1386`, `G/textures.cpp:721`) turns off readback and host comparison for **light sets only**; it leaves source scanning on, keeps `cubeViews` verification on (`G/game.cpp:366–367`), and does not touch `DeferredModelAssets::validate` (called three times for unresident model bytes: `G/world.cpp:1836`, `:2363`, and `:2409` → `G/deferred_model_assets.cpp:891`). Scored runs enforce `verify=on` (`tools/vulkan_research/check_run.py:216–221`).
* The 1,912 zero-upload rebuilds can reach `vkQueueWaitIdle` through destruction of a previous set (`G/textures.cpp:363`). The 0.06 ms median gap difference against neighbouring frames does not measure that call. Time it directly. Before replacing it with deferred retirement, prove that all slots referencing shared entries have completed and that failed submissions cannot publish incomplete assets.

#### Safe batching, noncoherent memory rules, and two-phase post-submit publication

`DeferredModelAssets::prepare` (`G/deferred_model_assets.cpp:999–1290`) already records batched copies into `frame.cmd` with batched layout transitions, demonstrating the right in-frame pattern—but it contains two hazards that a unified upload store must fix:

1. **Premature publication before `vkQueueSubmit2` (`G/deferred_model_assets.cpp:1066–1091`):** `prepare()` inserts newly created `VkImage`s, geometries, and arenas into shared resident maps **before** `W/vkwsi.cpp:471` submits the command buffer and advances `serial_` (`:474`). Today an abort is masked only because `G/game.cpp:1318` latches `failed = true`. Under any recoverable or multi-threaded path, an abort before submit leaves unsubmitted `VkImage`s in `VK_IMAGE_LAYOUT_UNDEFINED`.
2. **Narrow consumer stage mask:** `DeferredModelAssets` transitions uploaded images to `FRAGMENT_SHADER_BIT` only, whereas light images also feed vertex shaders (wind/branches) and compute probes (`G/textures.cpp:685–691`).

**Safe unified upload contract (*proposed*):**

| Rule | Exact specification and local invariant |
|---|---|
| **Physical sharing below logical checks** | Keep separate logical lookups and validation (normalized names, `.seq` sibling expansion, conflict rejection), but share physical `VkImage` storage keyed by `(hash, byteCount, width, height, format, levels, layers, cubeFlag, viewSwizzle)` with sampler state kept separate. Preserve BGRX alpha-one swizzle, sRGB view format, and cube face order. Include `VK_IMAGE_USAGE_TRANSFER_SRC_BIT` whenever verification or diagnostics are active so a model-store hit never bypasses a required scored readback. |
| **Batched staging & noncoherent flushing** | Preflight all misses, reserve disjoint staging slices (preserving BC block alignment and mip pitches) in a bounded per-slot staging ring (chunking oversized `.seq` bursts by byte budget so staging stays bounded while live sibling references remain valid). Per the Vulkan specification on [host write visibility](https://docs.vulkan.org/spec/latest/chapters/synchronization.html#synchronization-submission-host-writes), host writes completed and flushed before `vkQueueSubmit2` are automatically visible to that submission without a host-to-transfer barrier. On non-coherent memory, call [`vkFlushMappedMemoryRanges`](https://docs.vulkan.org/refpages/latest/refpages/source/vkFlushMappedMemoryRanges.html) before submit and [`vkInvalidateMappedMemoryRanges`](https://docs.vulkan.org/refpages/latest/refpages/source/vkInvalidateMappedMemoryRanges.html) after readback completion, aligning every sub-range offset and size to [`VkPhysicalDeviceLimits::nonCoherentAtomSize`](https://docs.vulkan.org/refpages/latest/refpages/source/VkPhysicalDeviceLimits.html) so neighbouring slices never share a cache-coherency atom. |
| **Verified batching arm (full proof)** | For scored/verified runs, record all misses into one command buffer with disjoint readback slices, preserve `COPY/TRANSFER_WRITE → COPY/TRANSFER_READ`, `COPY/TRANSFER_WRITE → HOST/HOST_READ`, and `COPY → VERTEX|FRAGMENT|COMPUTE / SHADER_SAMPLED_READ` barriers, execute **one** submit+wait for the entire burst, invalidate, and verify all active rows and FNV hashes before use. |
| **Two-phase post-submit publication** | For in-frame recording into `frame.cmd`: keep pending handles visible *only* to the current frame's recording via a `PendingUploads` batch. On **abort before `vkQueueSubmit2`**, discard `PendingUploads` without touching resident maps. On **successful `vkQueueSubmit2`** (even if `vkQueuePresentKHR` subsequently returns `VK_ERROR_OUT_OF_DATE_KHR` or is skipped by an injected fault at `W/vkwsi.cpp:476–500`), publish immediately into the resident store—queue order guarantees visibility to later graphics submissions. Retain staging bytes until `slot.fence` (or timeline value) signals, and retain replaced images/views until every consumer slot has retired. |
| **Pre-acquire boundary** | `lightImages` and `cubeViews` cannot simply move before `Presenter::beginFrame()` as written, because `slot.fence` is only waited inside `beginFrame()` (`W/vkwsi.cpp:379`). Moving uploads ahead of `vkAcquireNextImageKHR` requires splitting `beginFrame()` into `waitSlotAndBegin()` (fence wait + command buffer open, with clean reset/rollback if acquire skips) and late `acquireSwapchainImage()`. |
| **Same-frame availability** | Keep uploads synchronous with the frame that first uses them. Placeholder fallback textures are a separate feature that breaks frame-exact parity. |

#### Host image copy (`VK_EXT_host_image_copy`)

Promoted to core in [Vulkan 1.4](https://docs.vulkan.org/features/latest/features/proposals/VK_VERSION_1_4.html) and available on 1.3 via [`VK_EXT_host_image_copy`](https://docs.vulkan.org/refpages/latest/refpages/source/VK_EXT_host_image_copy.html), host image copy lets the CPU copy directly into optimal `VkImage`s and transition their layouts via `vkCopyMemoryToImage` / `vkTransitionImageLayout` without a staging buffer or command-buffer submission (see [Khronos Host Image Copy sample](https://github.com/KhronosGroup/Vulkan-Samples/blob/main/samples/extensions/host_image_copy/README.adoc)).

* **Contract:** Query `hostImageCopy`, supported `pCopyDstLayouts` in [`VkPhysicalDeviceHostImageCopyProperties`](https://docs.vulkan.org/refpages/latest/refpages/source/VkPhysicalDeviceHostImageCopyProperties.html), `VK_IMAGE_USAGE_HOST_TRANSFER_BIT` format support, and [`VkHostImageCopyDevicePerformanceQuery::optimalDeviceAccess`](https://docs.vulkan.org/refpages/latest/refpages/source/VkHostImageCopyDevicePerformanceQuery.html). The specification requires `optimalDeviceAccess == VK_TRUE` for supported block-compressed (BCn) formats, making cold immutable BC textures the ideal trial target; uncompressed formats may return `VK_FALSE` (disabling framebuffer compression) and should fall back to batched staging. Never host-copy into an image still referenced by an in-flight submission.

---

### Descriptor caching, shadow meshes, and pipeline management

#### Descriptor sets and the `MappedBuffer::ensure` hazard

| Site (*observed*) | Current per-frame work | Core 1.3 repair (*proposed*) |
|---|---|---|
| `DeferredSurface::prepare` (`G/deferred_surface.cpp:890–1066`) | Resets slot pool, allocates 1 set per static draw (`vkAllocateDescriptorSets` in one batch), and writes 15 descriptors per draw (12 images, 2 samplers, 1 dynamic UBO) plus 3 for wind-animated trees. At 320 Cordon static draws, that is 320 `vkUpdateDescriptorSets` calls / 4,800 descriptor writes per frame (*calculated*). | Cache resolved sets by `(12 image IDs, samplers, layout, bufferHandle, bufferGeneration, windState, windOffset, waveView, waveSampler)`. Note that wind binding 1 is a **static** UBO at `stride * max(scene.count, 1)` (`:893`): changing `scene.count` invalidates cached tree sets even without buffer growth. Start with within-slot deduplication, then promote to a persistent non-reset pool across frames—never calling [`vkUpdateDescriptorSets`](https://docs.vulkan.org/refpages/latest/refpages/source/vkUpdateDescriptorSets.html) on a set still referenced by a pending submission. |
| `CasterRecorder` (`G/caster_recorder.cpp:232–275,356–405`) | Allocates and updates 1 descriptor set per shadow draw (~1,100 sets across 3 sun cascades at 190/366/541 casters before local lights). Every opaque static caster draw in `drawLevel` (`:356–365`) copies the identical 68-byte `graph.transform` UBO and allocates a new set despite binding zero textures. | Convert `b0` (and optional `b1`) to `VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC` with `minUniformBufferOffsetAlignment`-aligned strides and layout-order dynamic offsets: opaque static casters share **one** descriptor set per cascade/volume (zero per-draw copies for shared `graph.transform`), and masked/alpha casters need one set per unique alpha texture. Skip redundant `vkCmdBindPipeline` / `vkCmdBindDescriptorSets` when unchanged. |
| `DisplayPass::record` (`G/display_pass.cpp:154–170`) | Wraps [`vkCmdUpdateBuffer`](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdUpdateBuffer.html) (transfer stage, 64 KiB cap) inside two pipeline barriers (`FRAGMENT → ALL_TRANSFER → FRAGMENT`) to update a shared constants buffer. | Trial `PhasePp`'s 84-byte constants (`G/phase_pp.cpp:44–51`) as [`vkCmdPushConstants`](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdPushConstants.html) (checking `maxPushConstantsSize >= 128`, pipeline layout ranges, shader offsets, and manifest) against slot-owned mapped UBO slices. |
| `Display::draw` (`G/display.cpp:207–245`) | Calls `slot->constants.flush()` (`G/buffers.h:99–106`, flushing `VK_WHOLE_SIZE` on non-coherent memory) and allocates a fresh descriptor set on every single display draw. | Count actual non-coherent flushes on target GPUs; coalesce to one flush after filling the slot's display draws and cache/reuse sets with dynamic UBO offsets. |

**The `MappedBuffer::ensure` trap (`G/buffers.h:59–97`):** Whenever `bytes > capacity`, `MappedBuffer::ensure` calls `clear()` (`vkUnmapMemory`, `vkDestroyBuffer`, `vkFreeMemory`) and creates a new `VkBuffer`. Any cached descriptor set holding the old handle becomes immediately invalid. Before caching sets across draws or frames, either (a) increment a `uint64_t generation` on every reallocation and include `(buffer, generation)` in the cache key (retiring old buffers only after all referencing slots finish), or (b) allocate fixed-capacity / chunked non-relocating buffers before recording begins.

#### Modern descriptor models: push descriptors, descriptor indexing, buffers, and heaps

Following Arseny Kapoulkine's [Vulkan renderer efficiency guide](https://zeux.io/2020/02/27/writing-an-efficient-vulkan-renderer/) and the [Khronos descriptor management sample](https://docs.vulkan.org/samples/latest/samples/performance/descriptor_management/README.html), start by caching classic sets before rewriting the binding model:

* **Push descriptors (`VK_KHR_push_descriptor`, core in 1.4):** Remove pool bookkeeping, not descriptor writes, and [`VkDescriptorSetLayoutCreateInfo`](https://docs.vulkan.org/refpages/latest/refpages/source/VkDescriptorSetLayoutCreateInfo.html) forbids `VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC` inside a push-descriptor layout—requiring layout splits. Cached sets are better for `DeferredSurface` and `CasterRecorder`.
* **Descriptor indexing (core in Vulkan 1.2, [`VkPhysicalDeviceVulkan12Features`](https://docs.vulkan.org/refpages/latest/refpages/source/VkPhysicalDeviceVulkan12Features.html)):** A single sampled-image table indexed per draw is the prerequisite for multi-material indirect drawing (because indirect commands cannot swap descriptor sets). Query only the features actually needed: a fixed fully populated table with dynamically uniform indices requires `shaderSampledImageArrayDynamicIndexing` (core 1.0) plus per-stage/set descriptor limits; enable `shaderSampledImageArrayNonUniformIndexing`, `runtimeDescriptorArray`, `descriptorBindingPartiallyBound`, or `descriptorBindingVariableDescriptorCount` only when used.
* **Skip `VK_EXT_descriptor_buffer`:** [`VK_EXT_descriptor_heap`](https://docs.vulkan.org/features/latest/features/proposals/VK_EXT_descriptor_heap.html) supersedes it on newer hardware, lets existing shaders preserve set/binding numbers via pipeline creation mappings ([Khronos Descriptor Heap Guide](https://docs.vulkan.org/guide/latest/descriptor_heap.html)), and avoids descriptor-buffer alignment quirks.
* **Production maturity of `VK_EXT_descriptor_heap`:**
  * [vkd3d-proton 3.2](https://github.com/HansKristian-Work/vkd3d-proton/releases/tag/v3.2) (4 December 2026) enabled descriptor heaps (with robustness) by default, keeping `VKD3D_CONFIG=no_descriptor_heap` as fallback.
  * [DXVK 3.0](https://github.com/doitsujin/dxvk/releases/tag/v3.0) (June 2026) enabled heaps by default with CPU cost similar to descriptor buffers ([DXVK 2.7](https://github.com/doitsujin/dxvk/releases/tag/v2.7) had noted possible minor GPU-bound regression on descriptor buffers), then [DXVK 3.2](https://github.com/doitsujin/dxvk/releases/tag/v3.2) (November 2026) disabled heaps on AMD Windows drivers, and [DXVK 3.2.1](https://github.com/doitsujin/dxvk/releases/tag/v3.2.1) (8 December 2026) temporarily disabled them on NVIDIA Blackwell GPUs due to hangs.
  * [NVIDIA's descriptor heap guide](https://developer.nvidia.com/blog/streamlining-resource-binding-with-end-to-end-support-for-vulkan-descriptor-heaps/) requires driver R610+ (R595/R610 branches on Turing/Ampere/Ada/Blackwell); project hardware records show the RTX 3090 on 617.42 supporting it while the integrated Radeon lacks it.
  * **Migration and tool constraint:** Binding a resource/sampler heap via [`vkCmdBindResourceHeapEXT`](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdBindResourceHeapEXT.html) invalidates classic descriptor-set state (and vice versa), and [RenderDoc's Vulkan extension matrix](https://github.com/baldurk/renderdoc/blob/v1.x/renderdoc/driver/vulkan/extension_support.md) currently lists `VK_EXT_descriptor_heap` unsupported. A contiguous pass can migrate alone only if both boundaries rebind cleanly, and a classic/descriptor-indexing fallback must remain active so RenderDoc parity captures keep working. Measure against cached sets first.

#### Shadow mesh re-uploads and `DEVICE_LOCAL | HOST_VISIBLE` cautions

`CasterRecorder::prepare` (`G/caster_recorder.cpp:293–321`) copies every `MeshKind::ShadowModel` vertex and index buffer into mapped host memory every frame, and sun and local shadow passes own separate `CasterRecorder` instances—copying the full list twice per frame. First instrument distinct shadow-mesh count, bytes copied per frame, and CPU copy duration across quiet and busy routes. If material, promote shadow meshes into the resident GPU geometry store keyed by content hash so each mesh uploads once.

Do **not** blindly place streaming vertex/index buffers into `DEVICE_LOCAL | HOST_VISIBLE` (ReBAR) memory: [NVIDIA Vulkan Dos and Don'ts](https://developer.nvidia.com/blog/vulkan-dos-donts/) warns that CPU writes over PCIe BAR can be slower than system-memory writes and recommends reserving device-local host-visible memory for small data written once and read repeatedly by the GPU (such as per-draw uniform/constants buffers). Measure memory-type choices independently.

#### Pipeline sharing, `VkPipelineCache`, and modern pipeline extensions

Every `vkCreateGraphicsPipelines` call in `G/` passes `VK_NULL_HANDLE` for the pipeline cache (`0` `vkCreatePipelineCache` sites). Because `LightStage`, `SunShadowPass`, `LocalShadowPass`, and `DisplayStage` are instantiated per slot, identical pipelines are compiled twice—for example, `CasterRecorder` builds 17 pipelines (`G/caster_recorder.cpp:165–205`), creating **68 pipelines for 17 distinct states** across sun + local recorders in two slots (*calculated*).

1. **Deduplicate across slots:** Move immutable `VkPipeline`, `VkPipelineLayout`, `VkDescriptorSetLayout`, and `VkSampler` handles into shared renderer-owned state; keep only mutable `MappedBuffer`s, descriptor pools, and staging rings per slot.
2. **Persist one `VkPipelineCache`:** Create one cache at startup, pass it to all 12 graphics (and 1 compute) pipeline creation sites, and serialize to disk on clean exit. On load, validate [`VkPipelineCacheHeaderVersionOne`](https://docs.vulkan.org/refpages/latest/refpages/source/VkPipelineCacheHeaderVersionOne.html) (`headerSize`, `headerVersion`, `vendorID`, `deviceID`, `pipelineCacheUUID`) and fall back silently to an empty cache on mismatch. Valve's [Source 2 Vulkan lessons](http://media.steampowered.com/apps/valve/2016/Dan_Ginsburg_Source2_Vulkan_Perf_Lessons.pdf) reported cold pipeline compilation spanning 0.2–152 ms before warming a cache.
3. **Pre-create during level/device load and time with core 1.3 feedback:** Attach [`VkPipelineCreationFeedbackCreateInfo`](https://docs.vulkan.org/refpages/latest/refpages/source/VkPipelineCreationFeedbackCreateInfo.html) to log cache hit rate and per-pipeline creation duration, eliminating lazy first-use compilation during gameplay.
4. **Defer `VK_EXT_graphics_pipeline_library` and `VK_KHR_pipeline_binary`:** [Graphics pipeline libraries](https://docs.vulkan.org/features/latest/features/proposals/VK_EXT_graphics_pipeline_library.html) target translation layers like DXVK that discover state combinations at draw time (note: excluding tessellation was [DXVK 2.0's policy](https://github.com/doitsujin/dxvk/releases/tag/v2.0), whereas the Vulkan spec includes tessellation in the [pre-rasterization shader subset](https://docs.vulkan.org/spec/latest/chapters/pipelines.html); [DXVK 2.7](https://github.com/doitsujin/dxvk/releases/tag/v2.7) later removed its legacy state cache). R5's fixed pipeline set is known ahead of time. [`VK_KHR_pipeline_binary`](https://docs.vulkan.org/refpages/latest/refpages/source/VK_KHR_pipeline_binary.html) provides per-pipeline binary keys instead of an opaque cache, but is listed unsupported in RenderDoc and unneeded unless a warmed `VkPipelineCache` still hits runtime stalls.

---

### Memory allocation, budgeting, and aliasing

#### Suballocation vs dedicated allocations

R5 currently performs one `vkAllocateMemory` per resource across 15 call sites in `G/`. The [Vulkan specification](https://docs.vulkan.org/spec/latest/chapters/limits.html) guarantees a minimum `maxMemoryAllocationCount` of only **4,096** live allocations; NVIDIA notes that `vkAllocateMemory` is an [expensive CPU/OS operation](https://developer.nvidia.com/blog/vulkan-dos-donts/), and id Software's [DOOM Vulkan postmortem](https://gpuopen.com/learn/vulkan-and-doom/) warns against invoking it during gameplay because every call creates a Windows kernel allocation.

* **Suballocate textures, model arenas, and small buffers** via [Vulkan Memory Allocator (VMA)](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator) or a compact block allocator, querying `maxMemoryAllocationCount` and logging live allocation counts.
* **Keep large render targets and resized depth/color attachments as dedicated allocations** (`VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT`), following [VMA usage patterns](https://gpuopen-librariesandsdks.github.io/VulkanMemoryAllocator/html/usage_patterns.html): dedicated memory avoids fragmentation on resize, preserves driver compression/tile optimizations, and pairs cleanly with `VK_EXT_memory_priority` where supported. Create heavy GPU-only targets before smaller general buffers/textures.

#### `VK_EXT_memory_budget` legality and telemetry repair

**Physical-device query legality:** Under the Vulkan specification (*Initialization → Extending Physical Device From Device Extensions*, [Vulkan Initialization Spec](https://docs.vulkan.org/spec/latest/chapters/initialization.html) and [Extensions Spec](https://docs.vulkan.org/spec/latest/chapters/extensions.html)), physical-device-level functionality of a device extension—including chaining [`VkPhysicalDeviceMemoryBudgetPropertiesEXT`](https://docs.vulkan.org/refpages/latest/refpages/source/VkPhysicalDeviceMemoryBudgetPropertiesEXT.html) into `vkGetPhysicalDeviceMemoryProperties2`—is **legal as soon as the extension is listed by `vkEnumerateDeviceExtensionProperties`**, provided instance and physical device are Vulkan 1.1+ (core `get_physical_device_properties2`), **without enabling `VK_EXT_memory_budget` in `VkDeviceCreateInfo::ppEnabledExtensionNames`**. `G/game.cpp:1378–1383` checks `vkEnumerateDeviceExtensionProperties` before setting `memoryBudget = true`, so the query at `G/game.cpp:330–337` is spec-legal.

**Actual telemetry limitations to fix (*observed* at `G/game.cpp:220–226,324–338`):**
* `samplePoolPeak()` runs **only** when `imagePool.trim()` sets a new `peakBytes` high, and runs **before** that frame's `DeferredModelAssets::prepare`—so the logged `87.1 MiB` pool, `72.0 MiB` model, and `2,636.8 MiB` device-local figures in `walk-01` are neither end-of-walk nor peak-device totals, and cannot establish VRAM headroom or cross-store duplicate bytes.
* It sums `heapUsage[i]` across `VK_MEMORY_HEAP_DEVICE_LOCAL_BIT` heaps while discarding `heapBudget[i]`, per-heap breakdown, non-local staging/readback heaps, live `vkAllocateMemory` count, driver-padded allocation sizes, and pending retirement queues.
* **Repair (*proposed*):** Poll `vkGetPhysicalDeviceMemoryProperties2` periodically (e.g., every 1–5 seconds and on allocation peaks/resizes), logging `(heapIndex, flags, heapUsage, heapBudget)` per heap alongside tracked live allocation count, staging peak, and retired-pending bytes. On a 24 GB RTX 3090, ~2.6 GB is not under memory pressure; an 8 GB GPU is where budget tracking and eviction policy become decisive.

#### Memory aliasing

[VMA resource aliasing](https://gpuopen-librariesandsdks.github.io/VulkanMemoryAllocator/html/resource_aliasing.html) allows non-overlapping transient targets with compatible `memoryTypeBits` to share backing memory, provided each reuse starts from `VK_IMAGE_LAYOUT_UNDEFINED` behind an explicit execution + memory barrier (and remembering that Vulkan synchronization validation has documented gaps on aliasing hazards). Aliasing comes **after** cross-slot target sharing: slot sharing is simpler, saves more memory up front, and as Hans-Kristian Arntzen noted in [Granite's render-graph analysis](https://themaister.net/blog/2017/08/15/render-graphs-and-vulkan-a-deep-dive/), tighter aliasing trades away GPU pass overlap.

---

### Target math, dead stores, full-screen copies, and local shadow sizing

#### Exact per-slot target payload math (2560×1440)

Both frame slots can hold the following GPU targets. Commands on one graphics queue can overlap, so the second set is only a candidate for reuse (`DisplayChain` is already shared across slots as an existing in-repo precedent).

| Per-slot GPU-only target group (*observed* formats) | Formats & bytes/pixel | Logical payload at 2560×1440 (*calculated*) | Source |
|---|---|---:|---|
| World ID, clean color, depth | `R32_UINT` (4) + `R8G8B8A8_UNORM` (4) + `D32_SFLOAT` (4) = **12 B/px** | 42.19 MiB | `G/world.cpp:72–74` |
| `LightTargets`: Albedo, Position, Accum, Scene, Scene-behind | `R8G8B8A8` (4) + 4 × `R16G16B16A16_SFLOAT` (32) = **36 B/px** | 126.56 MiB | `G/light_targets.cpp:39–53` |
| `LightStage` accumulation | `R16G16B16A16_SFLOAT` = **8 B/px** | 28.125 MiB | `G/local_lights.cpp:41`, `G/light_stage.cpp` |
| `SecondOrder` scene and mask (lazy) | `R16G16B16A16_SFLOAT` (8) + `R8G8B8A8` (4) = **12 B/px** | 42.19 MiB | `G/second_order.cpp:132–136` |
| `SceneEncode` copy | `R16G16B16A16_SFLOAT` = **8 B/px** | 28.125 MiB | `G/scene_encode.cpp:45–75` |
| **Total (fully populated slot)** | **76 B/px** | **267.19 MiB** | Before driver padding, sky targets, and shadow maps |
| **Total (before first `SecondOrder` use)** | **64 B/px** | **225.00 MiB** | `SecondOrder` allocates only on first forward/blended/distort draw |

**Sharing safety contract:** Do **not** assume existing broad barriers protect slot-shared targets. `G/world.cpp:217–235` initializes world targets from `NONE/UNDEFINED`; currently the per-slot fence guarantees the prior frame's reads finished. Once targets are shared across slots, each shared image requires a single layout history and an explicit [same-queue `vkCmdPipelineBarrier2` dependency](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdPipelineBarrier2.html) covering all prior readers, writers, and capture copies before overwrite—even when discarding via `UNDEFINED` (`UNDEFINED` discards contents; it does not synchronize against earlier readers). Keep mapped buffers, descriptor pools, staging rings, and capture readbacks per slot; retire resized shared targets only after **both** slots finish. Because sharing targets serializes the end of frame $N$ against the start of frame $N+1$, accept it only if GPU timestamps show no regression.

#### Two dead full-screen `PSDisplay` draws on uncaptured display frames

**Observed at `G/deferred_lighting.cpp:759–765`, `G/world.cpp:2768–2826`, `G/display_chain.cpp:202–209`, `G/phase_pp.cpp:40–61`, `G/display_pass.cpp:171–186`:**
1. `DeferredLighting::record` executes **two** full-screen `PSDisplay` draws—first to the swapchain (`frame.view`), then to `cleanColor` (`slot.targets[1].view`)—covering **7,372,800 pixel positions** at 1440p (*calculated*).
2. On uncaptured display frames (`!sampled && slot.display != nullptr`), `cleanColor` is never read back (`copyPlanes` runs only when `sampled`), and `DisplayStage` runs `DisplayChain` → `PhasePp` → `DisplayPass`, which overwrites the entire swapchain with a full-screen triangle using `VK_ATTACHMENT_LOAD_OP_DONT_CARE` (`G/display_pass.cpp:174`).
3. **Proposed trial (uncaptured display frames only):** Gate each earlier `PSDisplay` draw independently when `!sampled && slot.display`, preserving linear `Scene`, `PSResolve`, tracer/UI/exposure, and both capture and legacy non-display paths. Separately, lazy allocation of `cleanColor` (`R8G8B8A8_UNORM`) avoids **14.06 MiB per slot** before any capture (updating the non-null check at `G/deferred_lighting.cpp:626` and the target transition loop at `G/world.cpp:1594`). Verify with an explicit uncaptured-path output probe so the capture fallback cannot hide a regression.

#### Five full-screen `RGBA16F` copies (28.125 MiB each way at 1440p)

| Full-screen copy (*observed*) | When active | Lifetime constraint & safe trial (*proposed*) |
|---|---|---|
| `LightStage` accum → `LightTargets` `Accum` (`G/light_targets.cpp:552–569`) | Every stage-lit frame | `World::recordDeferred` runs `LightStage` **before** `DeferredWeather` uses `LightTargets::Accum` as sky/cloud scratch (`G/world.cpp:2745–2766`, `G/deferred_weather.cpp:1433–1492`). Rendering directly into `LightTargets::Accum` today would clobber lighting. First test **sampling `LightStage`'s accum view directly** in `PSResolve` and `SecondOrder` (keeping capture copies and fallback); eliminating the image itself requires reordering weather scratch before lighting and re-verifying sky, weather, alpha accumulation, scene, and distortion. Direct sampling conflicts with [lending this image to later passes](#lend-one-image-instead-of-aliasing-memory); choose one. |
| `Scene` → `SceneEncode` copy (`G/scene_encode.cpp:100–108`) | Every display frame | Ping-pong between two targets instead of copying back into `Scene`. |
| `Scene` → `Scene-behind` (`G/light_targets.cpp:571–585`) | Height fog | Keep: `G/compile_n7.py:146–164` blends sky in encoded space, so fixed-function linear blending is not bit-equivalent. |
| `Scene` → `SecondOrder` water input (`G/second_order.cpp:172`) | Forward/water draws | Keep; optionally test bounding the copy to water screen bounds only if strict parity holds. |
| Distortion result → `Scene` (`G/second_order.cpp:230`) | Distortion draws | Continue downstream passes from the distorted target instead of copying back. |

Do not add savings across an image already eliminated by slot sharing, and do not restructure passes until GPU timestamps confirm copy durations are non-trivial.

#### Local shadow array sizing and whole-array clears

Unlike a fixed 80-layer allocation, Vulkan's `LocalShadowArray` (`G/light_stage.cpp:34–42`, `G/local_shadow_array.cpp`) allocates the exact layer count needed and retains capacity until layer count grows or `arrayEdge` changes—separately per slot. At 2048² `D24_UNORM_S8_UINT` (16 MiB/layer), worst-case 80 layers in both slots would reach 2.5 GiB (*calculated*).

**Caution against blind power/multiple-of-8 rounding:** `LocalShadowPass::record` (`G/local_shadows.cpp:25–31`) clears **every allocated layer (`array.layers()`)** every frame via `vkCmdClearDepthStencilImage`, not just `local.count`. Rounding 1 active layer up to 8 adds **112 MiB per slot** *and* clears all 8 slices every frame (*observed* / *calculated*). First log active vs allocated layers, edge changes, and reallocation frequency; share the array between slots (behind an explicit barrier), test [one full-layer load clear per active lamp](DX12.md#local-shadow-layers-are-cleared-twice) in place of the transfer clear after checking all readers, and choose a measured growth/shrink policy based on observed counts.

---

### Lighting

`LocalLights` (`G/local_lights.cpp:42,188–189`) runs the N7 full-screen `PSAccum` shader (`I/level_deferred_shader.h:629–643,731–851`), looping over up to **1,024 active lights** per qualifying pixel (skipping background and invalid depth, accumulating in `float` before the `RGBA16F` store). When emissive draws exist, `LightStage` splits the pass cleanly: sun accumulation → barrier → emissive draws → additive local-light accumulation (`G/light_stage.cpp:74–90`), preserving R4's draw order.

#### Zero-risk CPU hygiene first (`DeferredLighting` fallback table)

**Observed at `G/deferred_lighting.cpp:76–78,680–708,743–750`:** Every frame, `DeferredLighting::record` zeros a 64 KiB `slot.lights` buffer, copies active lights, flushes it, and updates five `slot.accumSet` descriptors—yet whenever `LightStage` provides `accumulation` (the normal submit route), `:743–744` calls `copyIntoAccum` and **never binds `slot.accumSet`**. Guarding this fallback preparation behind `!accumulation` (while preserving shared constants, `resolveSet`, `fogSet`, and live uploads in `G/local_lights.cpp:290–293`) is an independent, zero-parity-risk cleanup.

#### Ordered CPU-built tile+depth bitmask culling

1. **Measure the GPU ceiling first (two controls):** Hold all shadows and geometry draws fixed. Compare **(a) `lightCount = 0`** inside `PSAccum` (measures maximum possible loop savings—stop if negligible) and **(b) all-bits-set bitmask traversal** (isolates bitmask fetch/loop overhead separately from culling benefit).
2. **Preserve original light index `i` and ascending accumulation order:** Inside `PSAccum`, index `i` addresses the 64-byte `level_lighting::Light` row, the 144-byte local-shadow volume row, and the `LocalShadowArray` slice for the shadowed prefix (`G/local_lights.cpp:43–44,290–305`). Never compact light indices into a dense per-tile array without preserving `i`; iterate set bits in ascending bit order so non-associative floating-point accumulation before the FP16 store matches the unculled sequence bit for bit. Preserve `pointRaw` (`G/world.cpp:2704`), dual cookies, cube-face tests, the sun → emissive → additive local split, and self-lit alpha (`G/compile_n7.py:67–70`).
3. **Conservative bounds and compact buffers:** At 2560×1440, 64×64 screen tiles produce $40 \times 23 = 920$ tiles; storing a 1,024-bit mask (32 `uint32_t` words) per tile costs **115 KiB** (*calculated*), and intersecting with an independent 32-bin depth bitmask adds **4 KiB**. Non-point receivers evaluate `P + N * 0.015` (`I/level_deferred_shader.h:731–851`), so inflate conservative screen/depth bounds for that normal offset plus reconstructed-depth error, and include near-plane or uncertain bounds conservatively (falling back to the full loop at low light counts). [Google Filament's `Froxelizer`](https://github.com/google/filament/blob/main/filament/src/Froxelizer.cpp) provides a production bitset precedent.
4. **API portability:** This needs only a storage buffer and a pixel shader—no compute shader, second queue, or Vulkan-only extension—so DX11 R4 can apply the exact same repair.

---

### WSI, presentation, and frame completion semantics

#### Five distinct frame outcomes

`Presenter::beginFrame` (`W/vkwsi.cpp:365–440`) waits `slot.fence`, loops `vkAcquireNextImageKHR` (up to two recreations on `VK_ERROR_OUT_OF_DATE_KHR`), and only on success resets `slot.fence`, resets/begins `slot.cmd`, and transitions the swapchain image from `UNDEFINED` to `COLOR_ATTACHMENT_OPTIMAL`. `Presenter::endFrame` (`:442–513`) waits `slot.acquire` at `COLOR_ATTACHMENT_OUTPUT_BIT`, signals per-image `cur_.renderDone[f.imageIndex]` at `ALL_COMMANDS_BIT`, calls `vkQueueSubmit2` with `slot.fence`, and **immediately increments `serial_`** (`:474`)—before calling `vkQueuePresentKHR` (`:494`) or taking the injected out-of-date branch (`:476–484`, which never calls `vkQueuePresentKHR` at all).

Therefore, a submission serial (`serial_`) never proves presentation or display, and `firstuse_frames.csv` only measures Lua tick intervals independent of presentation. Telemetry and experiments must track five outcomes per monotonic `attemptedFrameId`:
1. **`AcquireSkipped`** (`ExtentChanged`, `Minimized`, `NotReady` — no submit, fence untouched);
2. **`Submitted(serial)`** (`vkQueueSubmit2` succeeded — GPU work and uploads will execute, exposure swaps at `G/game.cpp:1302–1310`);
3. **`PresentOutOfDate(injected)`** (present skipped; image reclaimed with swapchain; semaphore wait never enqueued);
4. **`PresentOutOfDate(real)`** ([`vkQueuePresentKHR`](https://docs.vulkan.org/refpages/latest/refpages/source/vkQueuePresentKHR.html) still enqueues its wait semaphore even when returning `VK_ERROR_OUT_OF_DATE_KHR`—track separately from failures that do not enqueue);
5. **`PresentAccepted` → `Displayed`** (confirmed on screen by PresentMon 2.3.0 via `DisplayLatency` and `DisplayedTime` [`NA` when undisplayed], or [`VK_EXT_present_timing`](https://docs.vulkan.org/refpages/latest/refpages/source/VK_EXT_present_timing.html) where supported; PresentMon confirms display timing only, not image correctness, so raw output verification stays separate and dropped frames must bound recovery to the next matched displayed frame).

#### Acquire timing, semaphore reuse, and swapchain retirement

* **Late acquire:** Moving `vkAcquireNextImageKHR` after offscreen recording reduces swapchain image hold time, but with `MAILBOX` and 3 images acquire wait is likely small—measure `vkAcquireNextImageKHR` duration first. If moved, split `beginFrame` into `waitSlotAndBegin` vs `acquireSwapchainImage` so `slot.fence` still gates all slot-resource reuse and skipped acquires cleanly discard unsubmitted `PendingUploads`.
* **Swapchain retirement (`W/vkwsi.cpp:314–339`):** Today `collectRetired()` waits `presentsSinceRetire > frames_` and drains the queue with `vkQueueWaitIdle`. As the [Khronos swapchain semaphore reuse guide](https://docs.vulkan.org/guide/latest/swapchain_semaphore_reuse.html) documents, `vkQueueWaitIdle` alone is **not** a portable proof that the presentation engine has finished with a swapchain's images or wait semaphores (reacquiring the same image and waiting proves prior present consumption; a slot fence proves only graphics completion).
* **`VK_KHR_swapchain_maintenance1` (or `EXT`):** Chaining [`VkSwapchainPresentFenceInfoKHR`](https://docs.vulkan.org/refpages/latest/refpages/source/VkSwapchainPresentFenceInfoKHR.html) into `VkPresentInfoKHR` signals a fence in submission order when the presentation engine releases resources for that present (note: this proves resource release, **not** monitor scanout, and must never be awaited when a present call was skipped or failed without enqueueing). Without this extension, follow the [Khronos swapchain recreation sample](https://docs.vulkan.org/samples/latest/samples/api/swapchain_recreation/README.html) to retire old chains only after a proven successor present—tested across minimize, resize storms, both out-of-date paths, and teardown. R5 already uses one `renderDone` semaphore per swapchain image, matching Khronos guidance.
* **Pacing extensions:** [`VK_KHR_present_wait2`](https://docs.vulkan.org/refpages/latest/refpages/source/VK_KHR_present_wait2.html) (per-surface queryable successor to `VK_KHR_present_wait`) and [`VK_EXT_present_timing`](https://docs.vulkan.org/refpages/latest/refpages/source/VK_EXT_present_timing.html) target pacing/latency rather than throughput; query support and keep PresentMon as the Windows reference.

---

### Queues, transfer overlap, and async compute

#### Transfer queues: only for predictable arrivals

Vulkan 1.4 requires every conforming device to expose either host image copy or an additional transfer-capable queue ([Vulkan 1.4 proposal](https://docs.vulkan.org/features/latest/features/proposals/VK_VERSION_1_4.html)). However, [NVIDIA's async copy guide](https://developer.nvidia.com/blog/advanced-api-performance-async-copy/) advises **against** offloading copies needed immediately by the current frame: an asset first discovered during `RenderCollect` still blocks the current frame's draws, so in-frame recording on the graphics queue is simpler and avoids cross-queue synchronization overhead.

Reserve a transfer queue strictly for **predictable preloads** (level textures or spawn prefetch). In one open-source production case ([`true-sim/engine` PR #383](https://github.com/true-sim/engine/pull/383)), offloading streamed uploads to a transfer queue on an RX 9070 XT cut graphics-queue time in those frames from **1.51–1.68 ms to 0.82–0.98 ms** over three interleaved runs—but the same change hit device-lost errors on the integrated GPU even after reverting copies into the frame, underscoring the need to test both discrete NVIDIA and integrated AMD hardware.

**Strict transfer-queue handoff rules:**
1. Inspect [`VkQueueFamilyProperties`](https://docs.vulkan.org/refpages/latest/refpages/source/VkQueueFamilyProperties.html) (`queueCount`, `queueFlags`, `minImageTransferGranularity`). A second queue may live in the graphics family (still requires explicit synchronization) or a dedicated transfer family.
2. **Never race two uploads into the same image.** Once a copy is queued on the transfer queue, the graphics queue must wait on its [timeline semaphore](https://www.khronos.org/blog/vulkan-timeline-semaphores) signal value (core in 1.2; note acquire/present still require binary semaphores) before reading—never fall back to recording a duplicate in-frame copy for an already-queued image, and never stall the CPU.
3. Across distinct queue families with `VK_SHARING_MODE_EXCLUSIVE`, pair matching release and acquire [`VkImageMemoryBarrier2`](https://docs.vulkan.org/refpages/latest/refpages/source/VkImageMemoryBarrier2.html) calls (identical subresource range, layout pair, and `src`/`dst` family indices) around the semaphore handoff, starting conservatively with `ALL_COMMANDS` signal/wait ([Khronos Transfer Queues tutorial](https://docs.vulkan.org/tutorial/latest/Synchronization/Transfer_Queues_Streaming/03_staging_sync.html)). NVIDIA's driver ignores sharing mode, so concurrent sharing is free there ([NVIDIA Dos and Don'ts](https://developer.nvidia.com/blog/vulkan-dos-donts/)), whereas AMD's [DOOM Vulkan study](https://gpuopen.com/learn/vulkan-and-doom/) measured ~3% from exclusive vs concurrent image sharing—never assume concurrent sharing is portable/free.
4. [`VK_KHR_maintenance9`](https://docs.vulkan.org/refpages/latest/refpages/source/VK_KHR_maintenance9.html) makes queue-family ownership transfers optional for buffers and linear images; for optimal images, verify the destination family bit in [`VkQueueFamilyOwnershipTransferPropertiesKHR::optimalImageTransferToQueueFamilies`](https://docs.vulkan.org/spec/latest/chapters/resources.html#resources-sharing) and respect the attachment-usage exclusion (images with `COLOR_ATTACHMENT`, `DEPTH_STENCIL_ATTACHMENT`, `TRANSIENT_ATTACHMENT`, `INPUT_ATTACHMENT`, `ATTACHMENT_FEEDBACK_LOOP`, or `FRAGMENT_SHADING_RATE_ATTACHMENT` are never exempt). It never removes execution/memory dependencies.

#### Async compute: defer until an independent compute workload exists

R5 runs zero in-frame compute shaders today. AMD's [DOOM (2016) async compute result](https://gpuopen.com/learn/vulkan-and-doom/) (~7% GPU time reduction) overlapped compute covering roughly half the frame; [NVIDIA Vulkan Dos and Don'ts](https://developer.nvidia.com/blog/vulkan-dos-donts/) cautions that pre-Ampere hardware overlaps graphics-queue compute poorly (RTX 3090 is Ampere). If exposure, bloom, or light culling later moves to compute, run and time it on the graphics queue first; add an async compute queue only when GPU traces expose idle shader units alongside an independent compute workload.

---

### Synchronization2, barriers, and GPU timestamping

#### Audit of broad `ALL_COMMANDS` barriers and redundant transitions

Although R5 uses core synchronization2, **13 barrier sites in `G/`** still use `VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT` with full `MEMORY_WRITE` → `MEMORY_READ | MEMORY_WRITE` scopes (*observed*):
* `Target::transition` (`G/gpu_pass.cpp:82`), `LocalShadowArray::transition` (`G/local_shadow_array.cpp:84`), `DisplayStage` (`G/display_stage.cpp:33`), `SecondOrder` (`G/second_order.cpp:32,41`), `SceneEncode` (`G/scene_encode.cpp:87`), `CasterRecorder` (`G/caster_recorder.cpp:430`), `LocalLights` (`G/local_lights.cpp:218`), `LightTargets::copyIntoAccum` / `copySceneBehind` (`G/light_targets.cpp:560,580`), and three depth/world transitions (`G/world.cpp:2535,2724,2781`).
* **Redundant uncaptured round trips (`G/world.cpp:2780–2798`):** Before `DisplayStage`, `World::recordDeferred` unconditionally transitions `Position` and `Accum` via `toAttachment` then immediately `toSampled` (`:2794–2798`), and emits an `ALL_COMMANDS` `depthBack` barrier (`:2780–2792`) even when `!sampled`. On uncaptured frames where `Position` and `Accum` are already in `SHADER_READ_ONLY_OPTIMAL`, skipping those four round-trip transitions (while preserving capture and fallback layouts) is a clean localized trial.
* **Shadow barrier structure:** `LocalShadowPass::record` (`G/local_shadows.cpp:26–34`) already transitions and clears the entire `LocalShadowArray` in single array-wide calls—there is no per-layer barrier loop to coalesce there. `SunShadowPass::record` (`G/sun_shadow.cpp:37–50`) brackets one `CasterRecorder::record` call with three individual cascade transitions before and three after; those six calls can coalesce into two batched `vkCmdPipelineBarrier2` calls with 3 image barriers each.

#### Empirical expectations for barrier tightening

Do not assume large GPU gains from tightening barriers in dependent chains. A [2026 six-GPU Vulkan barrier study](https://arxiv.org/abs/2607.26506) found:
* In **dependent pass chains** (the bulk of an R5 frame), barrier placement produced no effect passing its stability criterion.
* Removing barriers between **independent passes** (synthetic workloads) saved **29.3%** (compute) / **32.4%** (render) on RTX 5070 and **32.3%** (compute) / **7.3%** (render) on RX 7900 XT, but made an integrated **Radeon 780M 42.4% slower** at 32 render passes. (Khronos's [pipeline barriers sample](https://docs.vulkan.org/samples/latest/samples/performance/pipeline_barriers/README.html) reports 13% on a fragment-bound tile-based Mali workload.)
* Therefore, test barrier tightening only after GPU timestamps exist, prioritize independent shadow passes, and verify both discrete NVIDIA and integrated AMD hardware.
* [`VK_KHR_unified_image_layouts`](https://docs.vulkan.org/features/latest/features/proposals/VK_KHR_unified_image_layouts.html) guarantees `VK_IMAGE_LAYOUT_GENERAL` matches specialized layouts on supporting hardware (outside `UNDEFINED` initialization, `PRESENT_SRC_KHR`, and video), simplifying layout tracking code—it does **not** remove execution or memory barriers and is not a standalone speed optimization.

#### GPU timestamp contract and synchronization-validation limits

* **Timestamp queries ([`vkCmdWriteTimestamp2`](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdWriteTimestamp2.html)):** Query `timestampValidBits > 0` on the graphics queue family (`VkQueueFamilyProperties`) and `VkPhysicalDeviceLimits::timestampPeriod`. Allocate one per-slot `VK_QUERY_TYPE_TIMESTAMP` pool, reset it via `vkCmdResetQueryPool`, and read back only after `slot.fence` signals (or use `vkGetQueryPoolResults` with `VK_QUERY_RESULT_64_BIT`). **Two strict rules:** (1) implementations may execute `vkCmdWriteTimestamp2` at any stage *logically later* than `stage`, and GPU passes overlap, so **never demand that individual pass ranges add up to whole-frame GPU time**—compare each pass against a whole-frame bracket and cross-check queue bubbles in Nsight Systems; (2) optionally query [`VK_KHR_calibrated_timestamps`](https://docs.vulkan.org/refpages/latest/refpages/source/VK_KHR_calibrated_timestamps.html) (`VK_TIME_DOMAIN_DEVICE_KHR` + `VK_TIME_DOMAIN_QUERY_PERFORMANCE_COUNTER_KHR`) to align GPU timestamps against Windows QPC CPU spans (noting idle GPU clocks can still drift).
* **Synchronization validation is necessary, not sufficient:** Khronos's [synchronization validation documentation](https://github.com/KhronosGroup/Vulkan-ValidationLayers/blob/main/docs/syncval_usage.md) lists explicit gaps—it does **not** fully validate host-memory access hazards, buffers read through indirect draw/dispatch commands, memory aliasing hazards, or precise dynamic shader descriptor access. Staging uploads, indirect buffers, and aliased targets therefore require explicit reasoning plus planted-fault tests in addition to clean syncval runs.

---

### Vulkan-specific advanced features vs DX11

To make any R5 Vulkan vs R4 DX11 comparison scientifically valid, changes must be separated into three tiers and tested in a **three-arm comparison**: (1) R4 DX11 with portable repairs, (2) R5 Vulkan with the same portable repairs, and (3) R5 Vulkan with one Vulkan-specific mechanism enabled.

| Tier | Mechanisms | Notes |
|---|---|---|
| **Portable (DX11 R4 can do the same)** | Single-pass texture/mesh hashing, unified image store, batched uploads, diagnostic readback gating, skipping dead `PSDisplay` draws and unused `DeferredLighting` fallback table, uploading shadow meshes once, conservative CPU tile+depth light masks, static shadow caching | Crediting these to Vulkan measures renderer hygiene, not the API. |
| **Explicit-API (Vulkan & DX12)** | Persistent `VkPipelineCache`, cached descriptor sets / dynamic UBOs, descriptor indexing texture tables, exact-stage sync2 barriers, dedicated transfer/compute queues, timeline semaphores, memory suballocation/aliasing, indirect draws (`vkCmdDrawIndexedIndirect` / `Count`) | Removes explicit-port overhead or unlocks GPU-driven submission shared across modern APIs. |
| **Vulkan-specific (beyond DX11)** | **`VK_EXT_host_image_copy`** (direct CPU-to-optimal BCn uploads); **`VK_KHR_maintenance9`** (optional ownership transfers on buffers/linear/eligible optimal images); **`VK_EXT_descriptor_heap`** (DX12-style heaps keeping existing set/binding shader numbers); **`VK_KHR_swapchain_maintenance1`** (per-present fences); **`VK_KHR_unified_image_layouts`**; **`VK_EXT_graphics_pipeline_library`** & **`VK_KHR_pipeline_binary`**; **`VK_EXT_multi_draw`** (`vkCmdDrawMultiIndexedEXT`); **`VK_KHR_present_wait2`** / **`VK_EXT_present_timing`**; native Linux/Steam Deck execution without translation | None of these is required for the initial repair sequence. Gate each on an independent query and RenderDoc-safe fallback. |

**Indirect-draw candidate status:** Opaque static shadow casters (`G/caster_recorder.cpp:347–365`) are a **candidate** first indirect-draw target (one pipeline, zero sampled textures, shared per-cascade `graph.transform` UBO), **not** an established win. Draws can still split by `LevelGpu` buffer (`d.set`), vertex buffer offset (`plan.vertices[d.vb]`), dynamic stride (`d.stride`), index buffer offset (`plan.indices[d.ib]`), and interleaved `Cutout` draws in `graph.order`. Collect a run-length histogram across quiet and busy Cordon routes—and reduce per-frame CPU mesh/texture hashing (including hands/equipment validation passes) and per-draw caster descriptor duplication first—before prototyping indirect drawing.

---

### Feature checks, fallbacks, and capture-tool compatibility

Query and enable every optional capability independently at startup, logging `advertised`, `enabled`, and `active` states. Do not raise the baseline device floor.

| Capability | Exact query / feature check | Fallback path | RenderDoc / tool note |
|---|---|---|---|
| GPU timestamps | `VkQueueFamilyProperties::timestampValidBits > 0` and `limits.timestampPeriod > 0` | Exclusive CPU spans only; no GPU duration claims | Fully supported |
| CPU/GPU clock calibration | `VK_KHR_calibrated_timestamps` (`DEVICE_KHR` + `QPC_KHR` domains) | Uncalibrated per-slot GPU brackets + Nsight Systems | Optional diagnostic only |
| Memory budget | `VK_EXT_memory_budget` in `vkEnumerateDeviceExtensionProperties` (physical-device query; no device enablement required) | Own tracked allocation totals | Fully supported |
| Timeline semaphores | `VkPhysicalDeviceVulkan12Features::timelineSemaphore` | Per-slot `VkFence` + binary handoffs | Fully supported |
| Dedicated transfer queue | `vkGetPhysicalDeviceQueueFamilyProperties2`: distinct transfer-capable family or 2nd queue + `minImageTransferGranularity` | Batched copies in `frame.cmd` on graphics queue | Supported; test both NVIDIA and AMD iGPU |
| Ownership transfer exemption | `VK_KHR_maintenance9` (`maintenance9`) + `optimalImageTransferToQueueFamilies` bit + non-attachment usage | Paired exclusive release/acquire barriers around semaphore | Supported in [RenderDoc 1.47](https://github.com/baldurk/renderdoc/blob/v1.47/renderdoc/driver/vulkan/extension_support.md); unsupported in [Nsight Graphics appendix](https://docs.nvidia.com/nsight-graphics/UserGuide/appendix.html); verify capture and replay separately |
| Host image copy | Vulkan 1.4 or `VK_EXT_host_image_copy`: `hostImageCopy`, `pCopyDstLayouts`, `HOST_TRANSFER` usage, `optimalDeviceAccess == VK_TRUE` | Batched staging copy in `frame.cmd` | Supported in RenderDoc 1.47 and Nsight Graphics; keep staging fallback for parity comparison |
| Push constants (`PhasePp`) | `VkPhysicalDeviceLimits::maxPushConstantsSize >= 128` | Slot-owned mapped UBO slice (without `vkCmdUpdateBuffer`) | Fully supported |
| Descriptor indexing | `shaderSampledImageArrayDynamicIndexing` (1.0) + per-stage/set limits; `Vulkan12Features` nonuniform/runtime/partiallyBound only as used | Cached classic descriptor sets | Fully supported |
| Descriptor heaps | `VK_EXT_descriptor_heap` (`descriptorHeap`), reserved ranges, driver allowlist (note DXVK 3.2/3.2.1 AMD Windows & Blackwell exclusions) | Descriptor indexing / cached classic sets | **Unsupported in RenderDoc 1.47**; retain classic/indexing arm and verify extension-enabled output via native raw dumps |
| Pipeline cache & feedback | Core 1.0 `VkPipelineCache` + `VkPipelineCacheHeaderVersionOne` UUID check; core 1.3 `VkPipelineCreationFeedbackCreateInfo` | Empty cache on header/UUID mismatch | Fully supported |
| Pipeline binaries | `VK_KHR_pipeline_binary` | `VkPipelineCache` | **Unsupported in RenderDoc 1.47 and Nsight Graphics** |
| Unified image layouts | `VK_KHR_unified_image_layouts` (`unifiedImageLayouts`) | Explicit optimal layout tracking | Keep explicit layout path for older drivers |
| Present fences & timing | `VK_KHR_swapchain_maintenance1` (`swapchainMaintenance1`) / `VK_EXT_present_timing` / `VK_KHR_present_wait2` | Khronos present-history retirement; PresentMon 2.3.0 reference | `VK_KHR_swapchain_maintenance1` supported in RenderDoc 1.47 and Nsight Graphics; verify Windows driver support for timing extensions |

---

### Parity gates and verification discipline

The port's V6 limits allow up to 2% differing pixels per class (5% for trees and grass, threshold >6/255), where an entire broken sub-block smaller than half of a 64×64 tile can pass every gate (`docs/renderer/vulkan/N7_V6_LIMITS.md:26`). That tolerance is appropriate for cross-API porting, **not** for GPU optimizations—a dropped light in one culling tile or a missing mip level would slip straight through. Because native Vulkan already achieves byte-identical repeats on scored frames (`docs/renderer/vulkan/N7_M3.md:30`), enforce a five-step gate for every optimization:

1. **Repeatability check:** Run the baseline build twice on the target view/route and confirm byte-identical raw attachments (`Position`, `Albedo`, `Accum`, `Scene`, final output). Fix test non-determinism before measuring any change.
2. **Strict old-vs-new diff:** Require **byte-identical** raw G-buffer, accumulation, scene, and presented outputs against the baseline build (pre-declaring any bounded tolerance *before* running if floating-point order intentionally changes).
3. **First-frame and uncaptured-path coverage:** For upload/caching changes, score the **very first frame** (`E`) in which each new texture or mesh appears (catching placeholders, stale layouts, or missing mips that vanish by frame `E+1`). For dead-store removals (`PSDisplay`), include an uncaptured-path output probe so the capture path's fallback draw cannot mask a regression.
4. **Planted-fault negative control:** Deliberately inject a small fault (drop 1 contributing light in 1 tile, drop 1 shadow caster, omit 1 mip level, or corrupt 1 cached wind offset) and require the parity test to **fail**.
5. **Clean timing vs validation separation:** Run Vulkan Validation Layers (`syncval` + GPU-AV) in dedicated correctness runs, never in timing runs. Unload RivaTuner (`RTSSHooks64.dll`) for all validation and timing runs, and verify that existing R4 V6 parity gates still pass.

---

### Realistic ordered experiments

Change **one variable per experiment**, run at least five interleaved A/B repetitions on clean Release plain-OGSR routes (quiet Cordon, busy return/combat route, and repeatable first-use points), and compare every upload/sync change across the **two-slot retirement + display window (`W_event`)**: from frame `E` entry until both `slot_E` (reused at `E+2`) and `slot_{E+1}` (reused at `E+3`) fences signal **and** PresentMon confirms the first valid displayed frame of `E`.

| # | Experiment (*proposed*) | What it isolates | Continue if | Stop / reject if |
|---|---|---|---|---|
| **G0** | **Telemetry foundation:** Per-pass `vkCmdWriteTimestamp2` + `attemptedFrameId` exclusive CPU spans + periodic per-heap `VK_EXT_memory_budget` + live `vkAllocateMemory` count + PresentMon alignment (logging on/off overhead check) | Establishes actual GPU pass durations, queue bubbles, heap headroom, and upload/fence attribution | Instrumentation overhead sits inside run-to-run noise and repeatable first-use events reproduce cleanly | Timestamp or logging overhead distorts frame intervals (move to in-memory ring dump) |
| **G1** | **Upload isolation ladder:** (U0) current `verify=on` per-image → (U1) `verify=on` single batched submit+wait → (U2) `verify=off` batched with separate source-hash, `cubeViews`, and `DeferredModelAssets::validate` spans → (U3) `verify=off` in-frame `frame.cmd` recording + two-phase post-submit publication + unified physical store (independent provenance-hash toggle) | Separates per-image submit/wait, readback verify, residual source hashing, earlier queue drain, and duplicate storage | Both upload CPU span **and** two-slot `W_event` (plus displayed frame tail) shrink, with byte-identical frame-`E` parity | Upload span falls while `E+2` fence wait rises by `≈ Δ` (shifted wait), or any first-frame image/mip differs |
| **G2** | **Queue-drain & dead-work hygiene:** (a) Remove `vkQueueWaitIdle` in `Textures::State::~State` (keeping teardown/abort safety); (b) skip unused `DeferredLighting` 64 KiB fallback table/bindings when stage supplies accum; (c) skip dead `PSDisplay` draws on uncaptured display frames + lazy `cleanColor` (14.06 MiB/slot) | Zero-architecture-risk CPU, GPU pixel-fill, and memory hygiene | Clean syncval, uncaptured-path probe byte-identical, measurable CPU/GPU/VRAM win | Any visual, exposure, UI, or capture discrepancy |
| **G3** | **Descriptor & shadow-mesh caching:** (a) Cache `DeferredSurface` sets (keyed on buffer generation + wind offset); (b) dynamic UBOs + shared opaque set in `CasterRecorder`; (c) test `PhasePp` 84 B push constants vs mapped UBO and coalesced `Display` flush; (d) count shadow-mesh copy bytes, then move to resident GPU store if material | Recording CPU overhead and redundant buffer flushes/copies | Recording CPU drops past noise with clean syncval and byte-identical outputs | Descriptor/mesh-copy CPU share is already <2% of frame time |
| **G4** | **Shared pipelines & persistent `VkPipelineCache`:** Deduplicate slot-owned pipelines (68 → 17 caster pipelines), wire one disk-backed `VkPipelineCache` with UUID validation, pre-create at load, log via `VkPipelineCreationFeedbackCreateInfo` | Startup and mid-play pipeline compilation hitches | Zero gameplay pipeline creations and faster warm startup | Warm startup unchanged or cache invalidates unexpectedly |
| **G5** | **Target sharing & copies:** (a) Share one GPU-only target set across slots with explicit same-queue barriers (~225–267 MiB logical savings); (b) compare [copy and reuse versus direct sampling](#lend-one-image-instead-of-aliasing-memory) separately from cross-slot sharing and ping-pong; (c) measure active vs allocated layers, test [one full-layer clear per active layer](DX12.md#local-shadow-layers-are-cleared-twice) including empty caster lists, then assess array sharing | VRAM footprint and full-screen bandwidth | Memory drops as predicted and GPU frame time does not regress | GPU timestamps regress from lost cross-frame overlap, or syncval fails |
| **G6** | **Lighting ceiling & conservative bitmask culling:** Measure `lightCount = 0` ceiling and all-bits-set traversal control; if ceiling is material, implement 64×64 screen (115 KiB) + 32-bin depth (4 KiB) bitmasks visiting original index `i` in ascending order | Full-screen `PSAccum` light-loop cost on busy/return routes | Zero-light ceiling exceeds noise, net frame time improves after CPU mask build+upload, raw `Accum` matches bit-for-bit, and dropped-bit fault fails parity | Ceiling is inside noise, CPU build cost erases GPU gain, or a single `Accum` bit differs |
| **G7** | **Barrier tightening & WSI retirement:** (a) Skip uncaptured `Position`/`Accum` round trips (`G/world.cpp:2794–2798`); (b) coalesce `SunShadow` 3+3 transitions; (c) tighten `ALL_COMMANDS` barriers where Nsight GPU Trace shows a bubble; (d) adopt `VK_KHR_swapchain_maintenance1` present fences (or Khronos history fallback) | Sync2 GPU bubbles and resize/Alt+Tab robustness | Trace shows bubble closing without integrated-Radeon regression; resize storms pass cleanly | Dependent-chain barriers show no gain or integrated GPU regresses |
| **G8** | **Vulkan-specific trials (strictly after G0–G7):** Evaluate `VK_EXT_host_image_copy` for cold BCn assets, dedicated transfer queue for predictable preloads, descriptor indexing + indirect-draw candidate (only after opaque caster run-length histogram), and `VK_EXT_descriptor_heap` (keeping classic/indexing RenderDoc arm) | True Vulkan-vs-DX11 deltas on a three-arm benchmark | Beats repaired direct Vulkan and matched repaired R4 without breaking parity or iGPU stability | Fails on either vendor, loses to repaired direct path, or breaks RenderDoc parity workflow |

---

### Unverified items requiring measurement

* Every GPU pass duration (`SunShadow`, `LocalShadow`, G-buffer, `PSAccum`, `PSResolve`, `DeferredWeather`, `SecondOrder`, `SceneEncode`, `DisplayChain`, `PhasePp`, UI) and whole-frame GPU busy vs idle share.
* Exact split of the 26.6 ms residual inside `Textures::State::upload` between source FNV-1a hashing, `vkCreateImage`/`vkAllocateMemory`, and driver staging overhead.
* Distinct shadow-mesh count, bytes copied per frame in `CasterRecorder::prepare`, and whether `MappedBuffer` selects coherent or non-coherent memory on both target GPUs.
* Run-length histogram of opaque static shadow casters after splits by `LevelGpu` set, vertex/index buffer offset, dynamic stride, and cutout interleaving.
* Real driver-padded target sizes, peak live `vkAllocateMemory` count, per-heap `heapUsage` vs `heapBudget`, and non-local staging peak on both the 24 GB RTX 3090 and an 8 GB / integrated AMD GPU.
* Device and Windows driver support on project hardware for `VK_EXT_host_image_copy`, `VK_KHR_maintenance9`, `VK_KHR_swapchain_maintenance1`, `VK_KHR_unified_image_layouts`, `VK_KHR_calibrated_timestamps`, `VK_KHR_present_wait2`, and `VK_EXT_present_timing`.

---

### Primary references

* Khronos Vulkan Specification: [Initialization — Extending Physical Device From Device Extensions](https://docs.vulkan.org/spec/latest/chapters/initialization.html), [Extensions](https://docs.vulkan.org/spec/latest/chapters/extensions.html), [Synchronization — Host Writes](https://docs.vulkan.org/spec/latest/chapters/synchronization.html#synchronization-submission-host-writes), [Resources — Sharing](https://docs.vulkan.org/spec/latest/chapters/resources.html#resources-sharing), [Limits](https://docs.vulkan.org/spec/latest/chapters/limits.html), [Pipelines](https://docs.vulkan.org/spec/latest/chapters/pipelines.html).
* Khronos Vulkan Refpages, Proposals, and Guides: [`VK_EXT_memory_budget`](https://docs.vulkan.org/refpages/latest/refpages/source/VK_EXT_memory_budget.html), [`VK_EXT_host_image_copy`](https://docs.vulkan.org/refpages/latest/refpages/source/VK_EXT_host_image_copy.html), [`VkHostImageCopyDevicePerformanceQuery`](https://docs.vulkan.org/refpages/latest/refpages/source/VkHostImageCopyDevicePerformanceQuery.html), [`VK_KHR_maintenance9`](https://docs.vulkan.org/refpages/latest/refpages/source/VK_KHR_maintenance9.html), [`VK_EXT_descriptor_heap`](https://docs.vulkan.org/features/latest/features/proposals/VK_EXT_descriptor_heap.html) & [Guide](https://docs.vulkan.org/guide/latest/descriptor_heap.html), [`VK_KHR_swapchain_maintenance1`](https://docs.vulkan.org/refpages/latest/refpages/source/VK_KHR_swapchain_maintenance1.html), [`VK_KHR_unified_image_layouts`](https://docs.vulkan.org/features/latest/features/proposals/VK_KHR_unified_image_layouts.html), [`VK_KHR_calibrated_timestamps`](https://docs.vulkan.org/refpages/latest/refpages/source/VK_KHR_calibrated_timestamps.html), [`VK_KHR_present_wait2`](https://docs.vulkan.org/refpages/latest/refpages/source/VK_KHR_present_wait2.html), [`VK_EXT_present_timing`](https://docs.vulkan.org/refpages/latest/refpages/source/VK_EXT_present_timing.html), [`vkCmdWriteTimestamp2`](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdWriteTimestamp2.html), [Timeline Semaphores](https://www.khronos.org/blog/vulkan-timeline-semaphores), [Swapchain Semaphore Reuse](https://docs.vulkan.org/guide/latest/swapchain_semaphore_reuse.html), [Swapchain Recreation Sample](https://docs.vulkan.org/samples/latest/samples/api/swapchain_recreation/README.html), [Synchronization Validation Usage](https://github.com/KhronosGroup/Vulkan-ValidationLayers/blob/main/docs/syncval_usage.md).
* Vendor guides, allocators, and production case studies: Arseny Kapoulkine, [*Writing an efficient Vulkan renderer*](https://zeux.io/2020/02/27/writing-an-efficient-vulkan-renderer/) (*GPU Zen 2*, 2019); NVIDIA, [*Vulkan Dos and Don'ts*](https://developer.nvidia.com/blog/vulkan-dos-donts/), [*Async Copy*](https://developer.nvidia.com/blog/advanced-api-performance-async-copy/), and [*Descriptor Heaps*](https://developer.nvidia.com/blog/streamlining-resource-binding-with-end-to-end-support-for-vulkan-descriptor-heaps/); AMD GPUOpen, [*Vulkan and DOOM*](https://gpuopen.com/learn/vulkan-and-doom/) and [Vulkan Memory Allocator](https://gpuopen-librariesandsdks.github.io/VulkanMemoryAllocator/html/usage_patterns.html); Valve (Dan Ginsburg), [*Source 2 Vulkan Performance Lessons*](http://media.steampowered.com/apps/valve/2016/Dan_Ginsburg_Source2_Vulkan_Perf_Lessons.pdf); Hans-Kristian Arntzen, [*Render Graphs and Vulkan*](https://themaister.net/blog/2017/08/15/render-graphs-and-vulkan-a-deep-dive/); Google Filament, [`Froxelizer.cpp`](https://github.com/google/filament/blob/main/filament/src/Froxelizer.cpp); [vkd3d-proton 3.2](https://github.com/HansKristian-Work/vkd3d-proton/releases/tag/v3.2), [DXVK 2.7 / 3.0 / 3.2 / 3.2.1](https://github.com/doitsujin/dxvk/releases/tag/v3.2.1), [`true-sim/engine` PR #383](https://github.com/true-sim/engine/pull/383), [2026 Six-GPU Barrier Study](https://arxiv.org/abs/2607.26506), and [RenderDoc Vulkan Extension Support](https://github.com/baldurk/renderdoc/blob/v1.x/renderdoc/driver/vulkan/extension_support.md).
* Books: Marco Castorina & Gabriel Sassone, [*Mastering Graphics Programming with Vulkan*](https://www.packtpub.com/en-us/product/mastering-graphics-programming-with-vulkan-9781803230207) (Packt, 2023; async loading, frame graphs, timeline semaphores, clustered deferred lighting); Sergey Kosarevsky, Alexey Medvedev & Viktor Latypov, [*Vulkan 3D Graphics Rendering Cookbook*](https://github.com/PacktPublishing/3D-Graphics-Rendering-Cookbook-Second-Edition) (Packt, 2nd ed., 2025); Graham Sellers, [*Vulkan Programming Guide*](https://www.pearson.com/en-us/subject-catalog/p/vulkan-programming-guide-the-official-guide-to-learning-vulkan/P200000009086/9780134464688) (Addison-Wesley, 2016).

---

## Lessons from *Mastering Graphics Programming with Vulkan*

**By Claude Opus 5.6 (Claude Code) · 31 December 2026**

This section checks Marco Castorina and Gabriel Sassone's book (Packt, 2023) against the R5 Vulkan source at `42ea14b84`. Chapters 2–9 were read in full and chapter 11 mostly. Chapters 1, 10 and 12–15 were read only for material that could apply here. Locators name the chapter and subsection, because the EPUB has no stable page numbers.

**Book** marks what the authors say. **R5** marks a proposal made here, which is untested. **Correction** marks a place where the book is wrong, incomplete or out of date. The book gives almost no timings, so it supports designs, not expected savings. No build, game run or capture was made for this section. Path shorthand is the same as in the previous chapter, plus **R4/** = `ogsr_engine/Layers/xrRenderPC_R4/`.

### What changes in this report

| Topic | Earlier advice | After the book study |
|---|---|---|
| Full-screen `RGBA16F` images | Share targets between slots, then consider aliasing | **New, smaller step:** three images inside one slot can be [one ordinary image](#lend-one-image-instead-of-aliasing-memory). It competes with part (b) of G5 |
| Frame graph | Work on targets before any graph | Same order. **New:** a [declared pass table](#a-pass-table-that-checks-before-it-schedules), used first only as a checker |
| Skinned shadow casters | Share descriptor sets for opaque casters | **New:** [upload each pose once](#upload-each-pose-once), then perhaps skin once for all shadow views |
| First use of a texture | Batch the uploads | **New, separate:** [read and decode files early](#read-files-early-but-keep-the-first-frame), with a wait at first use |
| Light bitmasks | Tile and depth masks | Confirmed. **Added:** [bound each lamp face by its frustum](#light-masks-keep-bitmasks-and-bound-each-face), not only by its sphere |
| Indirect draws with GPU culling (step D) | Test after CPU-written indirect draws | Same order. **Added:** [rules for the counter, overflow and occlusion](#rules-for-gpu-culling) |

These recommendations stay as they were:

| Topic | Why the book does not change it |
|---|---|
| Frame fences | Ch. 5 "Replacing multiple fences with a single timeline semaphore" simplifies waiting across queues. R5 has one queue and two slots, so two fences are enough until a second queue exists |
| Pipeline cache | Ch. 2 "Improving load times with a pipeline cache" uses a cache path per pipeline and compares vendor, device and UUID. One shared cache with a full header check, as proposed in G4, is simpler and stricter. Check the file size before reading the header |
| Shader reflection | Ch. 2 "Automating pipeline layout generation" reads bindings from SPIR-V. `G/compile_deferred.py` already does more: it validates the module and compares entry points, bindings and block offsets with a pinned contract |
| Parallel recording | Ch. 3 uses primaries for whole passes and secondaries to split a pass with many draws. R5 should start with whole passes, as already proposed, because each has its own rendering scope |
| Mesh shaders, sparse shadows | Large asset or streaming changes for a modest draw count. See [the corrections](#corrections-to-the-book) before using either chapter |

### Lend one image instead of aliasing memory

**Book.** Ch. 4 "Computing resource aliasing" and Figure 4.5 reuse memory once the last reader of a resource has run.

**R5** (*observed* lifetimes). Three images in each slot have the same size, format and usage flags, because every `Target` is created the same way (`G/gpu_pass.cpp:15–51`). Their lives do not overlap:

| Image | Written | Last read |
|---|---|---|
| `LightStage` accumulation (`G/light_stage.cpp:24`, `:90–91`) | Sun and lamp lighting | `copyIntoAccum` (`G/light_targets.cpp:552–569`) |
| `SceneEncode` copy (`G/scene_encode.cpp:74`) | Copy of `Scene` | The encode draw that follows (`:120–125`) |
| `SecondOrder` scene (`G/second_order.cpp:134`) | Water input, then distortion output | The copy back into `Scene` (`:229–236`) |

`DisplayStage` records the encode before `SecondOrder` (`G/display_stage.cpp:195–213`). One owner can therefore lend a single image to all three in turn. This needs no shared memory between different `VkImage` objects, so none of the aliasing rules apply. Each borrower already starts from `VK_IMAGE_LAYOUT_UNDEFINED`, and each transition must also wait for the previous borrower's last access.

- **Saving:** up to 56.25 MiB per slot at 2560×1440 (*calculated*: two images of 28.125 MiB). `SecondOrder` creates its image only when forward, water or blended draws exist, so the saving is 28.125 MiB until then. If slots share targets first (G5 part a), this is saved once, not twice.
- **Conflict with G5 part (b).** That trial samples the `LightStage` image directly in the resolve and in `SecondOrder`. The image then lives through the water draws (`G/second_order.cpp:187`) and cannot be lent. Pick one:

| Choice | Removes | Still shareable |
|---|---|---|
| Keep `copyIntoAccum` and lend | Up to 56.25 MiB per slot | All three images |
| Sample directly (G5 b) | One full-screen copy per frame | `SceneEncode` copy and `SecondOrder` scene, 28.125 MiB |

Measure the copy first. If it costs little, lending is the simpler gain. For direct sampling, redirect the accumulation readback in `stageCopies` to the actual producer and keep that image alive through the copy.

**Third alternative.** Swapping Scene and scratch for encoding or distortion extends scratch lifetime. Test this separately with two explicitly versioned images. Track which one holds the current scene through forward rendering, capture and UI. Never sum its savings with three-way reuse.

Give the frame slot ownership above both lighting and display. Rebuild dependent views and descriptor sets together on resize, after all users retire. At each handover track the actual last access. Order the lighting transfer read before the encode transfer write, then the encode fragment read before the next transfer or attachment write. Include earlier writes and diagnostic copies in the dependency chain. A layout discard alone provides no execution order. Recompute scopes for the optional second encode.

- **Risks:** descriptor sets keep the old view after a resize. `SceneEncode` writes its set only when it creates its own image, so the lender needs a generation number. The planted `encode_twice` test encodes again after `SecondOrder` (`G/display_stage.cpp:192–195`) and must keep working.
- **Proof:** fill the image with NaN each time it is handed over. All parity captures must stay identical, with synchronization validation clean. As a planted fault, lend the image before the water draw has finished with it. The comparison must fail.
- **Fallback:** each pass keeps its own image, behind one switch.

### A pass table that checks before it schedules

**Book.** Ch. 4 "Implementing a Frame Graph" describes passes and their inputs and outputs in JSON, sorts them, and derives barriers and reuse from that. The authors say their version does not detect cycles or remove unused passes.

**Correction.** Do not copy the reuse code from "Computing resource aliasing". The text says a freed resource must be able to hold the new one, but the printed loop takes the next free entry without checking size, format or memory type. The chapter also names each resource once, so it cannot describe an image that is written, read and then written again.

**R5.** That last case is normal here. `Accum` holds sky and cloud scratch before it holds lighting (`G/deferred_weather.cpp:1433–1498`). `Scene` is rewritten by weather, resolve, encode, water and distortion. Some readers exist only on captured frames.

Start with a small C++ table that lists each pass, the resource **version** it reads or writes, the stage and access, and the condition that enables it. In a debug build:

1. Record the barriers the renderer really issues and compare them with the table.
2. Work out the last reader of every version, with captures on and off.
3. Report writes nobody reads and transitions with no reader between them. It should find the known cases, such as the dead `PSDisplay` draws and the uncaptured `Position` and `Accum` round trips (`G/world.cpp:2780–2799`).

Go further only if the table finds something the manual audit missed. Letting it issue barriers is a second decision, and automatic pass ordering is not needed for a fixed frame. The planted fault is a missing read in the table, which the checker must report.

### Upload each pose once

**Book.** Ch. 5 "Implementing cloth simulation using async compute" moves vertices in a compute shader and draws the result later. "Benefits of using compute shaders" gives the reason: it avoids copying vertices from the CPU every frame. Reusing one result in several shadow views is the R5 step below, not a claim from the book.

**R5** (*observed*). Skinning runs again in the vertex shader for every shadow view. `CasterRecorder::drawModel` also writes the bone palette again for every skinned draw. It always clears and binds 6,144 bytes, although a bone uses only 48 (`G/caster_recorder.cpp:58`, `:278–295`, `:393–405`). The same pose can be uploaded for three sun cascades and for each lamp face that sees the character.

**Step 1: share the palette.**

- Give each pose an ID in the frame packet, and first share within a recorder, then use a slot-owned palette buffer across sun and local recorders. Do not use the pointer as the ID. Each collected draw owns its own copy of the palette (`R4/level_shadow_model_bridge.h:459–490`).
- Bind the shared range at binding 1. The transform at binding 0 still changes with each draw. Use separate dynamic binding ranges for 48-byte tree wind and 6,144-byte skin data. Respect uniform alignment and [base plus dynamic offset plus range](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdBindDescriptorSets.html) within the buffer. Keep cutout image and sampler bindings distinct.
- A parent pose alone is insufficient. Submeshes can expose different `skinBones()` counts (`R4/level_shadow_model_bridge.h:313`). Share only matching skeleton generations, pose revisions, remaps and identical overlapping matrix bytes. Upload the longest compatible prefix, up to 128 bones. A short first draw must never supply zero padding to a longer draw. Preserve the original per-draw counts and DX12 receipt bytes. Test both short-first and long-first order.
- The shader and its inputs do not change, so the shadow maps should match byte for byte.
- First count skinned caster draws and distinct poses in a crowded scene. **Stop** if the repeated bytes and their recording time are inside the noise.

**Step 2: skin once in compute, for shadows only.** Try this only if GPU timestamps show that shadow vertex work matters.

- One dispatch per pose and mesh writes object-space positions before `wvp` so world placement is applied exactly once. All shadow views then draw them with a plain vertex shader.
- Start on the graphics queue. A compute write needs one barrier to `VERTEX_ATTRIBUTE_INPUT` before the shadow passes. A second queue adds semaphores and ownership rules, and shadows start early in the frame, so there may be little to overlap with.
- **Do not feed the G-buffer from this buffer.** The shadow shader blends rows without `precise` (`I/level_shadow_model_shader.h:98–141`). The G-buffer shader uses `precise` sums per bone and also needs normals and tangents (`I/level_skin_shader.h:284–325`). The two results can differ in the last bits.
- Even the shadow result may differ, because the compiler can fuse operations differently in the two shader stages. **Reject** the step if one shadow texel changes.
- Follow the book's advice on layout: its "Writing compute shaders" subsection stores plain floats to avoid the padding of three-component vectors.
- **Planted fault:** use the previous frame's pose for one bone.

### Read files early but keep the first frame

**Book.** Ch. 3 "Asynchronous loading" puts file reads on an I/O thread, copies through a 64 MB staging buffer and submits to a transfer queue. "Processing a file request" and "Processing an upload request" handle one item at a time. The renderer picks up finished textures on a later frame.

**Correction for R5.** The last point breaks R5's rule that a new image is correct in its first frame. The request list is also last-in, first-out, so old requests can wait a long time.

**R5.** Take only the CPU half. A model texture is opened, decoded, checked and hashed on the collecting thread at first use (`R4/level_model_images.h:182–277`, called from `R4/level_collect_model_harvest.h:194`).

1. When a level or spawn list names a texture, queue its read and decode in first-in, first-out order.
2. The worker produces an immutable result and a proven hash. It makes no Vulkan calls and does not touch the shared cache.
3. At first use, the collector takes the result. If it is not ready, the collector **waits for it**, or decodes it itself. It never draws a placeholder.
4. The collector alone adds results to the cache, in the order they are used. The cache limits and the logged refusals then stay the same.

The engine's file system and its texture lookup are not known to be thread-safe (unverified). Resolve paths on the engine thread and give the worker only the path or the raw bytes. Limit the bytes in flight, and cancel the queue when a level unloads.

- **Measure:** time waiting at first use, unused prefetches, peak memory and the worst frame. Do this apart from the upload trial (G1), because decode and upload are different costs.
- **Stop** if most requests are not predicted in time, or if the disk work slows the frame it was meant to protect.
- **Planted fault:** delay one worker result past its first use. The frame must be late but correct.

### Light masks: keep bitmasks and bound each face

**Book.** Ch. 7 "Implementing light clusters" sorts lights by depth. Each depth bin stores the first and last light index, and each 8×8 pixel tile stores one bit per light (Tables 7.2 and 7.3).

**R5.** The bit per tile is what this report already recommends. Three details should not be copied:

| Book choice | Problem in R5 | Use instead |
|---|---|---|
| Lights sorted by depth | Changes the order of floating-point sums. Index `i` also selects the shadow volume and array layer (`I/level_deferred_shader.h:731–852`) | Original order, ascending bits |
| First and last index per bin | Without sorting, two distant indices make almost every light a match | A full bitmask per bin |
| 8×8 tiles | 1,024 bits per tile is 7.03 MiB at 2560×1440, against 115 KiB for 64×64 tiles (*calculated*) | 64×64 first |

**Added for R5.** One omnidirectional lamp becomes up to six rows with the same sphere, one for each cube face. A test against the sphere alone keeps all six in every tile the lamp touches. The shader then rejects five of them per pixel. Intersect the sphere with the world-axis cube-face pyramid selected by `N7FaceId(N7ToWorld(...))` (`I/level_deferred_shader.h:297,768`), preserving X then Y then Z tie priority. The shadow camera frustum can differ. Clip conservatively at the near plane and fall back to the full sphere or all tiles if the camera is inside or projection is ambiguous. Test each spot against its cone.

Widen every bound for the 0.015 normal offset, rounding and face-edge ties. If a bound is uncertain, set the bit. A row the shader rejects adds nothing, so removing it early should be exact. Prove that in two steps: first run the bit loop with every bit set and require an identical `Accum`, then enable culling.

Also handle two edge cases that the printed code leaves open: clamp the depth bin beyond the far plane, and round the tile count up when the screen is not a multiple of the tile size.

### Rules for GPU culling

These apply to step D of the [first indirect pass](#first-indirect-pass-opaque-static-shadow-casters). They do not move it earlier.

**Counter and list.** In ch. 8 "Per-light mesh instance culling", one shader invocation clears the counters and a shader barrier follows.

- **Correction:** a shader barrier orders execution only inside its own workgroup. Another workgroup can add to a counter before it is cleared. Clear with `vkCmdFillBuffer` and a transfer-to-compute barrier.
- Give every list a capacity and check it before writing. Also pass that capacity as `maxDrawCount`. On overflow, set a flag that the CPU reads later, and size the lists so that it cannot happen in a scored run. For this pass the bound is simple: the number of casters.
- The chapter skips transparent and alpha-tested meshes. R5 must keep cutouts, branches and alpha-tested models as casters (`G/caster_recorder.cpp:60–71`), so they stay on the direct path.
- The cube-face test in "Shadow cubemap face culling" has little to offer at object level. The CPU already builds a caster list for each lamp face (`R4/level_local_bridge.h:327–343`).

**Occlusion.** Ch. 6 "Occlusion culling" tests objects against last frame's depth pyramid, draws, rebuilds the pyramid and tests the rejected objects again.

The baseline is not "no occlusion culling". The engine already runs its CPU occlusion test (HOM) before R5 collects anything (`R4/r4_R_render.cpp:131`, `:249–256`, `:348–354`). Count how many of the roughly 930 G-buffer draws survive HOM but add no visible pixel. **Stop** if that number is small.

If it is worth trying, the printed code needs these repairs before it is safe:

| Printed approach | Failure | Safe rule |
|---|---|---|
| Halve the pyramid size at each level | Odd sizes lose an edge row. At 1440 lines, 45 becomes 22 | Reduce every covered parent texel, including odd edges. Alternatively pad with far depth and scale UVs to the padded extent |
| Floor of log₂ of the larger projected dimension | A footprint nearly two texels wide can span three columns or rows | Start at `ceil(log2(max(1,widthPx,heightPx)))` in pyramid-base pixels. Clamp to valid mips. Map the conservative rectangle to actual texel bounds. Fetch all touched texels. Four suffice only for a verified 2×2 or smaller footprint |
| Infinite reverse-Z sphere depth | R5 uses finite standard depth with a less-or-equal test | Project the sphere's nearest point with the actual projection and divide clip Z by W. For positive view Z and W = Z this is `P22 + P32 / (centerZ - radius)` in row-vector notation. Reduce depth with **max** and reject only if the nearest depth is strictly greater than that maximum plus a safety margin |
| Sphere crossing the near plane | Has no valid screen rectangle | Always visible |
| Radius scaled by one matrix column | Wrong for uneven scale | Use the largest scale for orthogonal axes. With shear use a conservative bound on stretch or keep visible |
| Cone culling for every meshlet | Wrong for two-sided and alpha-tested surfaces | Turn it off for them |

Visibility from the last frame is only a hint. The second test must draw everything the first one missed. After a camera cut, a resize or a scope change, treat everything as visible. The object ID target and the final image must match the full draw list exactly. As a planted fault, skip the second test during a fast turn.

### Smaller points worth keeping

- **Parallel recording needs more than command pools.** Ch. 3 "The allocation strategy" gives each thread and frame its own command, descriptor and query pools. In R5 the same applies to mapped buffers: `CasterRecorder` resets its descriptor pool and moves one write position through each buffer. One recorder must never be shared by two threads.
- **Reset whole pools.** Ch. 3 "Command buffer recycling" prefers this to freeing single buffers, without giving a number. R5 resets one buffer per frame (`W/vkwsi.cpp:130`, `:419`). Change it when parallel recording is added, not before.
- **Descriptor arrays need a retirement rule.** See the correction below before using ch. 2 "Updating the descriptor set". Also, the book fills empty slots with a dummy texture. In a scored R5 run a missing texture must fail the run, or the dummy hides the fault.
- **Limit CPU waits.** Ch. 5 suggests a finite timeout for a timeline wait. The same helps with a fence: on timeout, log the serial and check for device loss. Do not reuse the slot.
- **Exchange images instead of copying.** Ch. 11 swaps its history and output images each frame. Compare this as the [third alternative](#lend-one-image-instead-of-aliasing-memory) for `SceneEncode`.
- **Specialization constants.** Ch. 9 "Taking advantage of specialization constants" could turn fixed modes into constants. The driver may then generate different arithmetic, so every variant needs the byte comparison. Low priority until a GPU trace shows branch cost.

### Corrections to the book

The book was published in 2023. Links go to the current specification where it was checked for this section.

| Where | Book | Current rule |
|---|---|---|
| Ch. 2 "Checking for support", "Updating the descriptor set" | Checks partial binding and runtime arrays, then updates one global set | Also check the update-after-bind feature for each descriptor type and [non-uniform indexing](https://docs.vulkan.org/refpages/latest/refpages/source/VkPhysicalDeviceVulkan12Features.html). [Update-after-bind](https://docs.vulkan.org/refpages/latest/refpages/source/VkDescriptorBindingFlagBits.html) covers changes before submission. It does not allow replacing an entry that a pending frame uses. For unused elements during pending work, check `descriptorBindingUpdateUnusedWhilePending`, set `VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT` and prove non-use under the binding rules. Otherwise wait for retirement. Keep indices stable |
| Ch. 2 "From SPIR-V to pipeline layout" | The parser keeps 8 bits of the opcode and assumes one descriptor per binding | The opcode is the low 16 bits. Reflection also cannot tell a dynamic uniform buffer from an ordinary one, so record that in the pinned contract |
| Ch. 3 "Primary versus secondary command buffers" | Says one pass cannot be split across primaries, and that secondaries can only draw | Dynamic rendering can also [suspend and resume](https://docs.vulkan.org/refpages/latest/refpages/source/VkRenderingFlagBits.html) a scope across primaries. Outside rendering, secondary buffers recorded without `RENDER_PASS_CONTINUE_BIT` can also record compute, transfer, synchronization and query commands subject to each command's restrictions |
| Ch. 5 "Enabling the timeline semaphore extension" | Notes that timelines are core in 1.2, but still looks for the extension by name | A 1.3 renderer does not need the extension name. Timelines are [part of core Vulkan 1.2](https://docs.vulkan.org/refpages/latest/refpages/source/VK_KHR_timeline_semaphore.html). Enable the feature itself. Guard "current value minus frames in flight" against underflow in the first frames |
| Ch. 6 "Implementing task shaders" and ch. 8 | NVIDIA's mesh shader extension | Use [`VK_EXT_mesh_shader`](https://docs.vulkan.org/refpages/latest/refpages/source/VK_EXT_mesh_shader.html), which has different commands, shader outputs and limits |
| Ch. 8 "Creating and allocating sparse textures" | Divides the pool size by a block's texel area, and does not state the pool's unit | That works only if the pool is counted in texels. For a pool in bytes, divide by the block size in bytes. Standard blocks are [64 KiB](https://docs.vulkan.org/spec/latest/chapters/sparsemem.html). Binding is a queue operation and needs semaphores even on the same queue. Reads of unbound areas are undefined without `residencyNonResidentStrict` |
| Ch. 9 "Integrating variable rate shading using Vulkan" | Uses a shading-rate texel size of 1×1 | It must lie between the device's [minimum and maximum attachment texel size](https://docs.vulkan.org/refpages/latest/refpages/source/VkRenderingFragmentShadingRateAttachmentInfoKHR.html) |
| Ch. 12 | Says bottom- and top-level acceleration structures cannot be built in one submission | They cannot share one build **command**. Separate commands can follow each other with an [acceleration structure build barrier](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdBuildAccelerationStructuresKHR.html) |

**Not candidates for parity work.** Variable rate shading (ch. 9), froxel fog (ch. 10), temporal antialiasing (ch. 11), and ray-traced shadows, global illumination and reflections (ch. 13–15) all change the picture. So do the packed G-buffer formats in ch. 7 and shadow resolution chosen by screen size in ch. 8. They belong to a later quality project with the owner's approval.

### Order, gates and fallbacks

G0 comes first for all of these. Change one thing at a time.

| Trial | When | Feature needed | Continue if | Fallback |
|---|---|---|---|---|
| Pass table as a checker | Before G5 | None. Debug build only | It finds the known dead writes and the planted fault | Remove it. Release code is unchanged |
| Lend one `RGBA16F` image | In G5, as an alternative to part (b) | None | Memory falls as calculated, frame time does not rise, captures match | One image per pass |
| Share palettes | With G3 | None. Check the dynamic uniform buffer limit | Shadow maps match and recording time falls | One palette per draw |
| Decode early | Beside G1, measured apart | None | The worst first-use frame improves with no wrong first frame | Decode at first use |
| Face bounds for light masks | In G6 | None | Fewer lights per pixel, identical `Accum` | Sphere bounds, then the full loop |
| Shadow skinning in compute | After G3 and GPU timings | Compute on the graphics queue | Every shadow texel matches and GPU time falls | Vertex shader skinning |
| Depth-pyramid culling | After indirect draws win | `drawIndirectCount`, optionally `samplerFilterMinmax` | It beats HOM alone, with identical ID and image | HOM and the full draw list |

### What transfers to DX12

Most of this is renderer design and does not need Vulkan. Check the DX12 source before copying a size or lifetime.

| Finding | DX12 equivalent | Difference |
|---|---|---|
| Lend one image | [G4a target sharing](DX12.md#g4a-collapse-per-slot-gpu-only-transient-targets), before [G4b aliasing](DX12.md#g4b-placed-heaps-aliasing-and-tight-alignment) | Same resource, so state transitions are enough. An aliasing barrier is needed only for different resources in one heap |
| Pass table with versions | [Static pass table](DX12.md#static-pass-table-enhanced-barriers-and-fence-barriers) | Already recommended there. Add resource versions and capture-only readers |
| One upload per pose | [Shadow storage and caching](DX12.md#shadow-storage-retention-packing-and-caching-l2) | DX12 also binds a 6,144-byte palette (`ogsr_engine/Layers/xrRenderDX10/r5_native_shadow_model_pipeline.h:201`). Its repeat count is unverified here |
| Decode early | [Staged uploads](DX12.md#g5-staged-uploads-immutable-shadow-meshes-and-copy-paths) | Same CPU work. Only the upload path differs |
| Face bounds for light masks | [Ordered light culling](DX12.md#lighting-tail-and-ordered-culling-l1) | DX12 draws lamps in batches, so also intersect with the batch range. Its warning not to cull a face by its central ray still holds |
| Counter and overflow rules | [Culling on the GPU](DX12.md#culling-on-the-gpu) | Clear with a copy or `ClearUnorderedAccessViewUint`, then a UAV or transition barrier before use. `ExecuteIndirect` also takes a maximum count |
| Sparse shadows | Reserved resources | Tile mapping is also a queue operation. Deferred on both |

DX11 can also use the lent image, the early decode, the shared palette and the CPU-built light masks. Apply shared repairs to R4 as well before claiming a gain from the API.

### What remains unverified

- The number of skinned shadow draws, distinct poses and repeated palette bytes per frame.
- Whether driver allocation makes the lent image save exactly the calculated size.
- GPU time of `copyIntoAccum`, which decides between lending and direct sampling.
- How often a texture's first use can be predicted, and whether the engine's file reads are safe on another thread.
- How many draws survive HOM without adding a visible pixel.
- Whether a compute shader and a vertex shader give identical skinned positions on both NVIDIA and AMD.
