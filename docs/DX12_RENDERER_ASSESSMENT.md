# Should OGSR move its scene renderer to D3D12?

**Issue [#7](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/issues/7) · Research assessment · 12 December 2026**

[Follow-up on long-term benefits](RENDERER_LONG_TERM_STRATEGY.md) covers shared scene data, GPU-driven rendering and the case for a wider rewrite.

**Decision today — retain R4 on D3D11.** Approve measuring the existing renderer and the AA round trip in [#4](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/issues/4). Defer a production port and a full-scene D3D11On12 experiment. Keep #7 open for the missing measurements. A native backend is technically plausible. The evidence so far does not establish a performance return for the work required.

The most promising native option is a **D3D12 implementation of the existing R4 passes**, using NVRHI for device-level operations, retaining FXC, reflection and the current material scripts initially. Test it against a small direct D3D12 control. OpenXRay's frame graph is useful design evidence. Adopting its entire renderer would also change the material system, hardware requirements and render passes, making the result a poor test of the benefit of switching API.

## What changed since the preliminary assessment

| Question | Finding | Implication |
| --- | --- | --- |
| Will today's shaders work? | The D3D12 software device accepted 8 of 11 selected pipelines from a game cache. Initializing a missing vertex output in two temporary shader copies brought that to 11 of 11. | Keep the compiler. Validate stage linkage and actual pipeline combinations early. |
| Is the previous 3.39 ms PiP cost current? | Reanalysis of three runs found 3.39, 1.81 and 1.54 ms of added frame time. The latter two are experimental builds. | Keep both branches separate. The original timing overstates the remaining opportunity on the optimization branch. |
| Does PiP prove a GPU bottleneck? | The relative ordering of CPU and GPU PiP durations reverses in the last run. Several milliseconds of CPU wall time are spent in a presentation wait. | Attribute the whole frame, including queues and idle time. No universal bottleneck established. |
| Can the existing bridge settle #4? | It already has a two-way ReShade handoff. Its normal frame-generation path returns ownership later, and its scene capture is gated on NGX. | Reuse the synchronization pattern. Isolate the mid-frame deadline, depth conversion and output copy. |
| Is a new API needed for FSR? | No measured #4 result was found in the issue, plan or available bench artifacts. | Keep the FSR decisions independent. A failed upscaling round trip alone does not justify replacing R4. |

### Scope and provenance

The brief is [section 4 of the FSR plan](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/16a7b54850a2cb3265b9782685fec108a8e1a537/docs/AMD_FSR_UPGRADE_PLAN.md#4-evaluate-a-native-dx12-renderer). The reference for existing behaviour is [origin/pip-dlssg at 16a7b5485](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/16a7b54850a2cb3265b9782685fec108a8e1a537). The working tree was `pip-scope-optimization` at `4c97caca8`. The plan matches on both. The fixed-camera results and tight-bounds path are branch-local. Renderer citations below are relative to `ogsr_engine/Layers/` at the reference commit unless marked **opt**. Shader paths are relative to `Game/Resources_SoC_1.0006/gamedata/shaders/r3/`.

| Model | Role and limits |
| --- | --- |
| SubQ Savant 1.4, high | Wrote the supplied initial feasibility inventory and estimates, `DX12_VULKAN_FEASIBILITY.md`. Prior work. |
| Claude Sonnet 5.5, effort unspecified | Sampled counts and reviewed the initial assessment, as described in its appendix. Prior work. |
| GPT-6.3 Astra, high, via Codex | Lead researcher and author. Checked both branches, vendor documentation and upstream code, recomputed local data, wrote and ran the D3D12 probe, evaluated both reviews and made the recommendation. |
| Claude Opus 5.5, medium | Independent read-only review of the minimum port, shader compatibility, upload lifetime, binding churn and PiP state. Proposed offline PSO and binding tests. |
| Gemini 4 Neon, medium via Antigravity (reported `gemini-4-neon-medium`) | Independent read-only review of CPU attribution, interop controls and resolution-dependent PiP behaviour. |

Those are all models used for this assessment and the supplied preliminary report. Earlier engine and benchmark development has its own credits in the optimization history. The reviewers did not run the experiments. I checked their key claims against source and did not adopt their numerical decision thresholds. No new game run, physical GPU benchmark, NVRHI build, visual comparison or vendor effect dispatch was performed.

## 1. What the captures actually show

I read the local GA run manifests and recomputed statistics from the counted frame rows. The local optimization branch records the baseline in `docs/SCOPE_PROFILING_REPORT.md:95–129` and the later runs in `docs/optimization/CHECKPOINT.md:116–118`. Those branch-local files are absent from `main`. The scene was a fixed 2560×1440 view in Cordon, alternating PiP off/on over six segments. The harness disables frame generation, VSync and the frame cap. Disabling FG alone does not identify which swap chain was active.

**Frame times in ms.** The extra cost is the difference of the two means within one launch. The p95 columns are quantiles of frame time, not quantiles of a paired difference.

| Run on 2026-12-10 | Count off / on | Mean off / on | Median off / on | p95 off / on | Extra cost |
| --- | ---: | ---: | ---: | ---: | ---: |
| Baseline 01:13:16 | 8,845 / 5,724 | 6.444 / 9.833 | 6.365 / 9.803 | 6.975 / 10.503 | **3.389** |
| Round 9 18:32:54 | 8,806 / 6,796 | 6.473 / 8.286 | 6.377 / 8.165 | 6.971 / 8.864 | **1.813** |
| Round 10 19:25:33 | 8,297 / 6,703 | 6.870 / 8.405 | 6.862 / 8.307 | 7.647 / 9.447 | **1.535** |

The round 10 increment is about 55% smaller than baseline. **Round 10 was still slower than round 9 with PiP on.** Its off frame was 0.398 ms slower and its on frame 0.120 ms slower. Background load was suspected in the checkpoint. The six segments do not provide independent hardware replications. Neither the absolute improvement nor the 0.278 ms change in incremental cost between rounds should be generalized to moving views, other mods or Radeon.

**Tracy means in ms, entire exports.** These populations include periods outside the counted rows. CPU scope time is main-thread elapsed time. GPU zones are timestamp intervals on the immediate context. The two clocks overlap and the intervals can include waits.

| Run | PiP CPU | PiP GPU | GPU `Render` outside PiP | CPU `FrameMove` | CPU `Render process` | CPU `PresentWait` | CPU `Present` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Baseline | 2.986 | 3.761 | 6.274 | 1.350 | 3.865 | 2.496 | 0.180 |
| Round 9 | 2.176 | 2.313 | 6.181 | 1.299 | 3.464 | 2.462 | 0.189 |
| Round 10 | 1.833 | 1.627 | 6.719 | 1.258 | 3.267 | 2.931 | 0.187 |

Three observations change the interpretation.

1. **The 5.56 ms baseline `Render` mean mixes views.** At `766fd44fe`, `xrRenderPC_R4/r2_R_calculate.cpp:545–552` brackets a call to `Render()` with `pip_render`. The callee emits `Render` again at `r4_R_render.cpp:272`. Of 24,257 GPU `Render` intervals, 6,857 were fully inside PiP and 17,400 outside. The outside mean is 6.274 ms. Do not count the inner interval twice or equate the outside group with PiP-off frames. It contains main passes on both kinds of frames.
2. **Waiting dominates the end of the CPU frame in these exports.** Baseline `DoRender End` averaged 2.695 ms, including 2.496 ms in `PresentWait`. Round 10 averaged 3.137 ms including 2.931 ms there. `xr_3da/device.cpp:315–352` under `ogsr_engine` and `xrRenderPC_R4/r4.cpp:1041–1086` locate the zones. `xrRenderDX10/dx10HW.cpp:394–409` either polls the latency object or calls the bridge. This is consistent with backpressure. It does not identify queue occupancy or prove the GPU was executing throughout. A faster submitter could simply reach this wait earlier.
3. **The main-thread PiP interval omits work and includes waits.** At baseline the GPU interval was longer. In round 10 the CPU interval was longer. Neither ordering identifies which work delays the next displayed frame. The proposed 30% of PiP CPU rule would change its threshold from 0.896 to 0.550 ms across those builds even with identical driver behaviour. Its baseline threshold would also pass some results below the preliminary report's separate 1 ms rejection threshold. Reject both rules.

### Reproducing the analysis

Run [summarize.py](../tools/dx12_research/summarize.py) with Python 3 and the paths to `pip_run_base_20261210_011316.json`, `pip_run_opt_20261210_183254.json` and `pip_run_opt_20261210_192533.json`. It reads the associated frame, Tracy CPU and Tracy GPU CSVs. It uses nearest-rank p95, arithmetic means and containment of timestamp intervals. The raw local exports are not in Git. These SHA-256 prefixes identify the inputs, in run order.

| Run | Executable from manifest | Frame CSV | CPU CSV | GPU CSV |
| --- | --- | --- | --- | --- |
| Base | `ba97f50a3d704050` | `b9ec93f4cddb4ab0` | `16ef3f143f7f66bd` | `1eca1095b6717270` |
| R9 | `6eb6c8c10e3868b5` | `33232e4098385790` | `02e0fb5361bbdd66` | `96d5c950c130fa6a` |
| R10 | `54e1e2fe339fa88d` | `2d604a48cfb4ef32` | `70666957ed809c76` | `f11cfa349dffa711` |

## 2. Experiment — can existing DXBC become D3D12 pipelines?

**Yes for a useful subset, with a specific linkage defect in the sample.** Microsoft's [porting guide](https://learn.microsoft.com/en-us/windows/win32/direct3d12/porting-from-direct3d-11-to-direct3d-12#shaders-and-shader-objects) describes older blob support and recommends FXC/SM5.1 or DXC/SM6 for new builds. OGSR already uses `D3DReflect`, a two-CRC cache wrapper and `D3DCompile` (`xrRenderPC_R4/r4.cpp:516–594,846–908`). Migrating the compiler and porting submission can be evaluated separately.

### Measured here

The [standalone C++ probe](../tools/dx12_research/dxbc_probe.cpp) reflected every entry in the local OGSR-GA shader cache. An independent payload scan checked the second CRC with `zlib.crc32` and counted unique byte strings after the eight-byte header. All **263 entries** passed the payload check, comprising **241 distinct blobs**. Cache filenames indicated 149 PS, 105 VS, 5 GS, 2 HS and 2 DS, all SM5.0. No claim is made about which historical run populated the cache or whether all installed mods were exercised.

- All 263 reflected. The maximum exclusive ends of the CBV, SRV and sampler ranges were 4, 14 and 4. No array bindings or other resource classes appeared in this sample. `xrRenderDX10/dx10r_constants.cpp:140–174` expects single bindings and distinguishes stages. A debug assertion in the parser alone cannot establish what every mod uses.
- I ran `CreateGraphicsPipelineState` on **WARP**, FL 12_0, Windows D3D12Core 10.0.26100.10068. The probe uses one stage-visible CBV/SRV table and one sampler table per graphics stage, synthetic vertex formats, float targets and a depth target. It tests selected shader combinations and signature compatibility. No draw, real vertex declaration, descriptor population, framebuffer comparison, driver timing or NVRHI code is involved.
- With the debug layer **both enabled and disabled**, the same three pipelines returned `E_INVALIDARG` (0x80070057). The debug layer diagnosed a vertex output declared but unwritten and read by the next stage. FXC disassembly isolates `TEXCOORD7.xyzw`. The two vertex shaders produced FXC warning X3578.

| Selected combinations | Cached | Two VS overrides | Failure boundary |
| --- | ---: | ---: | --- |
| Four `stub_screen_space` combine variants | 4/4 | 4/4 | — |
| Deferred flat, bump and grass | 3/3 | 3/3 | — |
| Skinned model bump with PN tessellation | 0/1 | 1/1 | VS → HS |
| `3dss_base` with base and depth-write PS | 0/2 | 2/2 | VS → GS |
| `3dss_reticle` | 1/1 | 1/1 | — |
| **Total** | **8/11** | **11/11** | **Zero debug errors with overrides** |

`common_iostructs.h:318,362` declares `RDrops`. `3dss_base.vs:10–42` and `deffer_model_bump.vs:9–57` leave it unwritten for the tested permutation. `3dss_base.gs:7–25` forwards the full structure and `dx11/tess.hs:57` reads the field. The two failing PiP combinations are visible in `3dss.s:2,13`. In scratch copies only, I inserted `O.RDrops = 0;` immediately before `return O;` in those two VS files. Recompiling the unchanged sources first gave byte-for-byte matches to both cached payloads. The modified versions fixed all three PSOs with the other stages and root signature unchanged.

This is strong evidence for an interface issue in those permutations. Zero may be inappropriate for materials that need actual rain data. Check those visually and audit other permutations before changing shipped shaders. The eleven cases are a targeted sample, **not an estimate of the mod failure rate**. The loader recognizes `main_vs_4_1` and `main_ps_4_1` markers (`xrRenderDX10/dx10ResourceManager_Resources.cpp:153,244`). A search found neither marker in the checked-in r3 tree. No SM4.1 case was tested.

### Reproduce without touching the game

Use a VS 2022 x64 developer PowerShell with Windows Graphics Tools installed and SDK 10.0.26100.0 FXC on PATH. Start in the repository root. The commands extract the reference shaders into a temporary directory to keep the test independent of changes on `pip-dlssg`. If the reference commit is missing from your clone, run `git fetch origin pip-dlssg` first. Supply a trusted local cache containing one entry per shader folder. The probe rejects ambiguous folders and reports missing cases as skipped with nonzero exit status. It reads files only. The first run below intentionally returns 1 for the recorded cache.

~~~powershell
$cache = 'E:\Gry\OGSR-GA\_appdata_\shaders_cache'
$out = (New-Item -ItemType Directory -Path (Join-Path $env:TEMP ([guid]::NewGuid()))).FullName
$shaderPath = 'Game/Resources_SoC_1.0006/gamedata/shaders/r3'
git archive --format=zip --output="$out\r3.zip" 16a7b54850a2cb3265b9782685fec108a8e1a537 -- $shaderPath
if ($LASTEXITCODE) { throw 'Reference shader export failed' }
Expand-Archive -LiteralPath "$out\r3.zip" -DestinationPath $out
$src = Join-Path $out $shaderPath
cl /nologo /EHsc /std:c++17 /W4 /O2 /DNOMINMAX "/Fo$out\probe.obj" "/Fe$out\probe.exe" tools/dx12_research/dxbc_probe.cpp
& "$out\probe.exe" $cache
foreach ($name in '3dss_base','deffer_model_bump') {
    $source = Get-Content -Raw -LiteralPath "$src\$name.vs"
    $source.Replace('return O;', 'O.RDrops = 0; return O;') |
        Set-Content -Encoding ascii -LiteralPath "$out\$name.vs"
    foreach ($dir in $src,$out) {
        $suffix = if ($dir -eq $src) { 'control' } else { 'test' }
        fxc /nologo /T vs_5_0 /E main /Zpr /D SKIN_0=1 /D SM_5=1 /D GBUFFER_OPTIMIZATION=1 /D SMAP_size=2048 /I $src /Fo "$out\$name.$suffix" "$dir\$name.vs"
    }
}
& "$out\probe.exe" $cache "$out\3dss_base.test" "$out\deffer_model_bump.test"
~~~

Append `--no-debug` to each probe invocation to repeat without requesting the debug layer. The control SHA-256 prefixes are `b922f80207a2a0f7` and `c60a9721fe5137f0` respectively. Each equals the hash of the corresponding cache file after stripping its first eight bytes. The changed prefixes are `057e547277fcd128` and `b98535d2877bc17c`. The cache fingerprint is `bd4e34656f26bb64`, the prefix of SHA-256 over the concatenated, lexicographically sorted binary SHA-256 digests of the 263 complete files.

## 3. What to borrow from OpenXRay

I inspected [OpenXRay PR #2187](https://github.com/OpenXRay/xray-16/pull/2187) at `af3f3bd1`. At review time GitHub reported it open and unmerged, with 1,964 changed files. That includes work outside the renderer. The [scope discussion](https://github.com/OpenXRay/xray-16/pull/2187#issuecomment-6110552185) and [parity discussion](https://github.com/OpenXRay/xray-16/pull/2187#issuecomment-6929850227) suggest useful regression tests. Comments about earlier revisions do not establish which defects remain. I did not build that branch.

| Source at the inspected revision | What matters for OGSR |
| --- | --- |
| [D3D12 device selection](https://github.com/OpenXRay/xray-16/blob/af3f3bd1fa6135511fec8897bbad48f7608f05d5/src/Layers/xrRender/Backend/D3D12Backend.cpp#L284-L318) and [device creation](https://github.com/OpenXRay/xray-16/blob/af3f3bd1fa6135511fec8897bbad48f7608f05d5/src/Layers/xrRender/Backend/D3D12Backend.cpp#L99-L178) | Requires FL 12_0, SM6.6 and resource binding tier 3. Creates NVRHI around existing queues and sets up bindless resources. Adopt the device wrapping pattern. Keep hardware eligibility a separate decision. |
| [Slang targets](https://github.com/OpenXRay/xray-16/blob/af3f3bd1fa6135511fec8897bbad48f7608f05d5/src/Layers/xrRender/Shaders/SlangCompiler.cpp#L186-L212) and [material variants](https://github.com/OpenXRay/xray-16/blob/af3f3bd1fa6135511fec8897bbad48f7608f05d5/src/Layers/xrRender/Materials/MaterialSystem.cpp#L56-L74) | The DXIL profile is SM6.6. A variant registry and bindless material data are part of the design. Importing this stack would change both compilation and material semantics. |
| [Reflection to bindings](https://github.com/OpenXRay/xray-16/blob/af3f3bd1fa6135511fec8897bbad48f7608f05d5/src/Layers/xrRender/FrameGraph/BindingLayoutBuilder.cpp#L37-L51), [pipeline key](https://github.com/OpenXRay/xray-16/blob/af3f3bd1fa6135511fec8897bbad48f7608f05d5/src/Layers/xrRender/RenderContext/PipelineState.cpp#L9-L67), [constant pool](https://github.com/OpenXRay/xray-16/blob/af3f3bd1fa6135511fec8897bbad48f7608f05d5/src/Layers/xrRender/FrameGraph/VolatileConstantBufferPool.cpp#L18-L43) | Good patterns for separating layout, pipeline and per-draw data. Derive keys from OGSR's actual pass state and size the pools from measured peaks. The example's 1,024 versions are not an OGSR budget. |
| [Graph compilation and execution](https://github.com/OpenXRay/xray-16/blob/af3f3bd1fa6135511fec8897bbad48f7608f05d5/src/Layers/xrRender/FrameGraph/FrameGraph.cpp#L285-L390) | Culling, resource lifetimes, sorting and optional async scheduling solve problems beyond API translation. First declare the existing pass order, including side effects such as history updates and external presentation. Avoid combining a new scheduler with the first port. |

**NVRHI and the OpenXRay renderer are separate choices.** The PR [pins a fork](https://github.com/OpenXRay/xray-16/blob/af3f3bd1fa6135511fec8897bbad48f7608f05d5/.gitmodules) of NVRHI at `1f503c0e`. Its [D3D12 device descriptor](https://github.com/OpenXRay/NVRHI/blob/1f503c0e06465025b73e6357f7b7ea82a710555c/include/nvrhi/d3d12.h#L108-L116) accepts an existing device and queues. [Shader creation](https://github.com/OpenXRay/NVRHI/blob/1f503c0e06465025b73e6357f7b7ea82a710555c/src/d3d12/d3d12-shader.cpp#L66-L75) copies binary data and [graphics pipeline creation](https://github.com/OpenXRay/NVRHI/blob/1f503c0e06465025b73e6357f7b7ea82a710555c/src/d3d12/d3d12-graphics.cpp#L44-L75) forwards it to D3D12. This supports an FXC-first experiment. The WARP probe has not validated NVRHI's own layout generation. Compare the fork with [upstream NVRHI](https://github.com/NVIDIA-RTX/NVRHI) before selecting a dependency. Pin the smallest sufficient version and retain applicable [source notices](https://github.com/OpenXRay/xray-16/blob/af3f3bd1fa6135511fec8897bbad48f7608f05d5/License.txt) if copying code.

The [binding model](https://github.com/OpenXRay/NVRHI/blob/1f503c0e06465025b73e6357f7b7ea82a710555c/doc/ProgrammingGuide.md#L98-L108) makes layouts and sets immutable and keeps references to their resources. [State tracking](https://github.com/OpenXRay/NVRHI/blob/1f503c0e06465025b73e6357f7b7ea82a710555c/doc/ProgrammingGuide.md#L40-L48) needs a known initial state per list, restoration or a permanent state. [Volatile constants](https://github.com/OpenXRay/NVRHI/blob/1f503c0e06465025b73e6357f7b7ea82a710555c/doc/ProgrammingGuide.md#L66-L79) need fresh writes on a new list. [Deferred destruction](https://github.com/OpenXRay/NVRHI/blob/1f503c0e06465025b73e6357f7b7ea82a710555c/doc/ProgrammingGuide.md#L9) still needs garbage collection. NVRHI handles useful mechanics. OGSR must decide when data dies, which queue owns it and which submission can reuse it.

## 4. Compare the three routes on the same workload

| Route | What changes | Potential gain | Cost or failure mode | Decision |
| --- | --- | --- | --- | --- |
| Native D3D11 scene + existing D3D12 bridge | Introduce an opt-in AA handoff independent of FG. Retain the native DX11 fallback. | Access to D3D12 effects with limited renderer changes | Copies, queue bubbles and output dependency before postprocessing | **Measure first** |
| D3D11On12 + shared underlying targets | Create D3D12 first, supply a queue to D3D11On12, change resource ownership and swap-chain setup | May remove staging copies for compatible textures | CPU translation, memory, flushes, view support, extension and hook compatibility | **Conditional experiment** if copies dominate and CPU headroom exists |
| Native R4 over NVRHI or direct D3D12 | Replace device resources, state application, recording and submission while preserving pass semantics | Could remove both translation and cross-API handoffs. May improve CPU-limited frame times | New management of pipelines, descriptors, uploads, hazards, queries, external consumers and lifetime | **Defer production** pending evidence. Prefer NVRHI for the first native slice |

### The existing bridge is a better starting point than the preliminary report suggests

In `xrRenderDX10/dx11_dlssg_bridge.cpp:803–891`, a same-adapter D3D12 device, two direct queues and shared fences already exist. At `:1689–1780` the ReShade path signals and flushes DX11, queues a D3D12 wait, changes resource states, runs effects, restores states, signals back and enqueues a DX11 wait. This is a working *pattern* for a two-way transfer. Its backbuffer, present lock, ReShade callbacks and pacing policy belong to presentation. Reusing them wholesale would contaminate an AA measurement. The code has explicit barriers, but lacks a general scene-state tracker. The depth-conversion compute shader is created on **D3D11** at `:737`.

Three distinct paths must be separated.

- **Presentation only.** `-nodlssg` disables the bridge at `:771`. `-forcedlssgbridge` can bypass rejection after NGX initialization at `:993–1004`. It cannot bypass the capture guard at `:1415–1419`. Neither flag implements #4. Even with FG off the active bridge may copy and present through D3D12 (`:1971–1984`).
- **End-of-frame FG.** `:2146–2214` schedules evaluation and records a pending D3D11 wait. The next frame can do some work before first backbuffer reuse. The effect consumes a completed scene. Its timing cannot price a result needed halfway through the same frame.
- **AA round trip.** `xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:245–271,315,400` finishes the PiP branch and returns before main `PhaseAA`. `xrRender/RenderTargetPhaseAA.cpp:932–970` then selects an AA path and begins postprocessing. A returned image is needed before its first DX11 consumer. Use GPU queue waits, not a blocking CPU fence. An empty dispatch without a dependent consumer misses this deadline.

### Exact #4 experiment I recommend

Use the existing AA input domain from `RenderTargetPhaseAA.cpp:798–806,858–872` and allocations in `xrRenderPC_R4/r4_rendertarget.cpp:230–239,285–297`.

| Texture | Format and size for the test | Required check |
| --- | --- | --- |
| `rt_Generic_0` | RGBA16F at render size | Preserve scene colour, exposure and sampling domain. |
| `rt_zbuffer` | R24G8 typeless at render size | Compare a validated compatible shared view with the bridge's R32F conversion. Count conversion separately. |
| `rt_Velocity` | RG16F at render size | Preserve vector direction, scale, jitter convention and reset behaviour. |
| `rt_Generic_combine` | RGBA16F at display size | D3D12 UAV write, DX11 sample or copy before `BeginPostprocess`. Preserve the existing copy to `rt_Postprocess_0` at `RenderTargetPhaseAA.cpp:595` in both controls. |

Allocate a bounded set of slots at startup or resize. Use a frame ID per slot, validate adapter LUID, dimensions, format support and all view creations. On the producer, unbind conflicting views, populate shared inputs, signal and flush. On D3D12 wait on the input value, take explicit ownership, transition for reads and UAV writes, then return shared resources in the agreed state. Signal output readiness and queue a DX11 wait immediately before first use. Protect reuse until the last consumer finishes. Use independent monotonic fence values per producer. Test repeated resize, failure after submission and teardown for deadlocks. See [Microsoft's resource state rules](https://learn.microsoft.com/en-us/windows/win32/direct3d12/using-resource-barriers-to-synchronize-resource-states-in-direct3d-12).

**Run matched arms.** Each returns the same expected image at the same internal and display sizes. Use a deterministic shader that actually reads all three inputs, with an independent debug mode to expose stale inputs and a frame marker. Validate by readback outside timed regions. Keep equivalent work in the DX11 control, including any resampling. A copy-only control cannot change resolution.

| Arm | Operation | What to compare |
| --- | --- | --- |
| A | DX11 scene, DX11 reference shader, native presentation | Baseline |
| B | Same as A with D3D12 presentation, FG and ReShade off | B − A estimates presentation policy plus bridge cost |
| C | Same as B, also run a minimal ordered 11→12→11 dependency with a consumed marker | C − B estimates the synchronization floor for this queue placement |
| D | Same presentation as B, full shared inputs, equivalent D3D12 shader and dependent DX11 output | D − B is the relevant total penalty. D − C helps locate transfer and shader costs |
| E | Same as D, one compatible direct-shared target at a time | D − E tests whether copies are avoidable and worth removing |
| F, conditional | D3D11On12 scene with and without wrapped AA targets | Compare both to B and D. Separate translation overhead from savings on the handoff |

Subtractions compare paired run statistics. They cannot isolate overlapping GPU operations exactly. Also collect GPU timestamps for each copy, conversion and dispatch, plus the queue timeline. A wait's CPU call time measures enqueue overhead. Compare cross-queue timestamps only after clock calibration. Log residency and allocation peaks.

**Bandwidth check.** With one full copy of each input and one of the returned output, copied payload is `16 × renderPixels + 8 × displayPixels` bytes. At equal resolution this is 49.8 MB at 1080p or 88.5 MB at 1440p per frame, before extra intermediates. Each copy reads and writes. The bridge's existing depth route also copies source depth, dispatches conversion and copies scratch to shared depth (`:1229–1378,1439–1462`). The formula describes a proposed four-copy control, not measured bus traffic or a time prediction.

**D3D11On12 constraints.** [Microsoft documents](https://learn.microsoft.com/en-us/windows/win32/direct3d12/direct3d-11-on-12#limitations) CPU and memory overhead and cautions against complex scenes. Start with D3D12-owned textures and explicit wrap/acquire/release/flush on a shared direct queue. Alternatively [unwrap and return](https://microsoft.github.io/DirectX-Specs/d3d/TranslationLayerResourceInterop.html) eligible translated resources with the required queue and fences. Neither API turns an arbitrary native D3D11 texture into an On12 resource. Test depth/UAV compatibility, deferred contexts, NGX, ReShade, memory and shutdown. A disappointing F result tells us about translation. It cannot veto native D3D12.

**Vulkan and DXVK.** See the [dedicated Vulkan investigation](VULKAN_RENDERER_ASSESSMENT.md) for subsequent shader, hardware and SDK tests. The current [NGX wrapper](../ogsr_engine/Layers/xrRenderDX10/dlssg_ngx_wrapper.cpp#L56) is D3D12-specific. [NVIDIA documents Vulkan DLSS-G](https://github.com/NVIDIA-RTX/Streamline/blob/main/docs/ProgrammingGuideDLSS_G.md), so the feature would require a separate integration. [DXC's SPIR-V options](https://github.com/microsoft/DirectXShaderCompiler/blob/main/docs/SPIR-V.rst) allow inferred bindings and register shifts. Hand-annotating every declaration is unnecessary, though cross-stage collisions, layouts and reflection still need tests. DXVK does not by itself expose the effect inputs to OGSR. Revisit these options for a defined portability goal.

## 5. Whole-frame CPU study and decision criteria

### Controls that can change the verdict

- **Adapter and queue depth.** `xrRenderDX10/dx10HW.cpp:59–89` prefers the high-performance adapter. This machine reports an RTX 3090 and AMD Radeon Graphics on a Ryzen 9 9950X3D. Verify both LUIDs and the physical device used in each run. Integrated Radeon data is useful for correctness but cannot stand in for discrete Radeon bandwidth or driver behaviour. Both swap chains request latency 2 (`dx10HW.cpp:154`, bridge `:982`), while the active bridge also requests DXGI device latency 1 (`dx10HW.cpp:215–216`). Record actual queue depth and wait behaviour. Matching a single setting does not guarantee equivalent pacing.
- **Resolution and PiP.** On **opt**, `xrRender/RenderTargetPhaseAA.cpp:523–529` sizes the scope from display dimensions and a scale. `xrRenderPC_R4/r2_R_calculate.cpp:733–764` requires matching scope and scene dimensions for tight bounds. When unequal, the optimized combine can fall back to a full resolve (`r4_rendertarget_phase_combine.cpp:236–243,293–306`). Log actual dimensions, `pip_lens_bounds_fallback` and the resolve path. Compare equal-scale arms first. Stratify sub-native runs by path. Do not charge a changed PiP pass to the bridge.
- **Presentation and content.** Start with FG, ReShade, VSync and frame caps off. Record actual bridge activation and the effective AA provider, including silent fallback. Use the same save, replay, weather, settings, driver, shader-cache state and power conditions. Add ReShade, HDR and FG separately. Report rendered frames and displayed frames independently.

### Instrumentation

1. **Start with low-overhead captures.** Use [Tracy setup](TRACY_SCOPE_PROFILING.md), sampled CPU stacks and scheduler events from WPR/ETW, GPU queue events and [PresentMon](https://github.com/GameTechDev/PresentMon). Correlate by process, swap chain, frame ID and calibrated timestamps. Preserve an uninstrumented Release control. The indexed draw path even has a `TRACY_ENABLE` conditional around an input-layout check (`xrRenderDX10/dx10R_Backend_Runtime.h:316–323`).
2. **Separate recording, execution and waits.** At device creation log [DriverCommandLists and DriverConcurrentCreates](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/ns-d3d11-d3d11_feature_data_threading). There are nine deferred contexts and one immediate context (`ogsr_engine/xr_3da/Engine.h:12–15`, `dx10HW.cpp:202–206`). That count says nothing about simultaneous work or the number of submitted lists. Trace worker launches, joins, `FinishCommandList` and immediate `ExecuteCommandList` separately (`xrRender/R_Backend.h:562–580`, `xrRenderPC_R4/r2_R_lights.cpp:242–258`, `render_phase_sun.cpp:299–302,383`). Include driver threads and look for the last dependency before a GPU idle gap. Never sum concurrent worker times as wall time.
3. **Measure binding work and actual draws.** Existing `stat.calls` increments at `dx10R_Backend_Runtime.h:308,343,368` and the display at `xrRender/dxStatsRender.cpp:10–14` contradict the claim that there are no counters. They are not a recorded per-view submission history. Count actual Draw/DrawIndexed/instanced calls after early exits. Log context, pass, unique PSO keys, layout and binding-set keys, cache hits across frames, descriptor counts, Map calls, bytes copied, ring high-water marks and resource generations. A high count of unique sets per frame may still be cheap when reused across frames.
4. **Account for unrelated work.** Split engine state traversal, API calls and memory copies. Trace `ClearState`, query polling (`xrRender/r__occlusion.cpp:126,168`), `FrameMove`, worker joins, `PresentWait` and actual Present. Use sampled or batched counters before adding per-draw zones. Check observer overhead on the same replay. Whole-frame CPU sampling and aligned GPU work are required to distinguish costly submission from blocked submission.

### Proposed gates, subject to project priorities

At 1080p and 1440p, use the fixed view, a moving view with PiP transitions and a high-draw scene with PiP off. Include the fast local CPU and a representative slower CPU, plus discrete Radeon and NVIDIA where available. Start with five paired launches per shortlisted comparison, alternate order, warm caches, retain cold-start runs separately and repeat if uncertain. Report paired per-run medians and p95, run-to-run spread, and A/A noise. Resample launches or independent replay blocks for uncertainty. Thousands of adjacent frames are not independent replicates.

| Evidence | Decision |
| --- | --- |
| GPU queue remains fed, or simulation, pacing or engine sorting explains the limiting path | Keep DX11. Target the measured cost directly. |
| D − B is small relative to actual upscaling savings and output is correct | Continue #5 on the bridge. Evaluate #6 independently at presentation. |
| Transfer copies dominate D − B and removing them helps | Try E before F. Continue F only if total frame time, tails, memory and compatibility improve against the best simpler path. |
| Queue bubbles repeatedly follow D3D11 recording or replay on the critical path, or a required feature cannot meet its budget after E | Authorize one bounded native slice and compare matched output. Do not extrapolate from summed API duration. |
| Native slice survives replay, stress and parity tests and shows material end-to-end benefit over the best DX11 route | Re-estimate production work with those results. Otherwise stop. |

For a performance-led project I would pre-register **5% median frame-time improvement** in at least two representative CPU-limited workloads as a provisional investment target, with no repeatable p95 regression beyond measured A/A variation on the rest. At 120 FPS that is about 0.42 ms. This is a proposed value judgment, not a measured hardware threshold. A small isolated pass can qualify for further testing by showing credible headroom. It cannot pass the production gate on its own. For a feature-led project define the missing capability and its latency, memory and quality budgets separately.

## 6. Minimum viable native design

Keep the existing D3D11 renderer selectable at startup and preserve its build. `Engine.sln:74` compiles one R4 project. `ogsr_engine/Include/xrRender/RenderDeviceRender.h:5–40` supplies a high-level device interface. It does not abstract the low-level types aliased in `xrRenderDX10/DXCommonTypes.h:60–61`. First separate the data that describes a pass from the code that submits it. Do not wrap every D3D11 call or require a new frame graph up front.

| Area | First implementation | Failure to test |
| --- | --- | --- |
| Shader and material contract | Keep VFS overlays, Lua `shader:begin` and C++ blenders (`xrRender/ResourceManager_Scripting.cpp:558`, `xrRender/uber_deffer.cpp:31–38`). Collect a manifest of actual stage combinations, masks, constants, declared input layout and render-target formats. Keep resource names and per-stage slots. | Same register number in different stages, missing outputs, shader overrides, skinning, tessellation, GS and stale cache entries. Key new caches by backend, compiler, profile, flags, defines, includes and binding-layout version. |
| Pipeline state | Build a canonical key from stage bytecode hashes, root layout, input declaration, blend, depth/stencil, rasterization, topology class, target formats and sample count. Keep exact topology, stencil reference, blend factors, scissor and viewport dynamic. Prewarm observed keys and log misses. | First-use hitches, hash collisions, attachment changes and the HS/DS patch-list switch at `xrRenderDX10/dx10R_Backend_Runtime.h:299–329`. Compare real state against the synthetic probe. |
| Descriptors | Convert the mutable per-stage SRV cache (`xrRenderDX10/StateManager/dx10ShaderResourceStateCache.cpp:36–85`) into immutable sets keyed by layout, resource identity and generation, view slice, format and sampler. Keep stable materials separate from per-view targets where layouts allow. | Cache references holding resized targets alive, stale streamed textures, sampler exhaustion and lookup time. Compare against direct descriptor tables if reuse is low. |
| Uploads and lifetime | Keep CPU shadows initially. Version constant writes. Allocate non-overlapping vertex/index upload slices per recording task and retire them against completion fences. Record memory high-water marks and reclaim unused sets. | `xrRenderDX10/dx10ConstantBuffer.cpp:77–86` copies only when changed. `xrRender/R_DStreams.cpp:76–87,191`, `FTreeVisual.cpp:129` and `xrRenderDX10/dx10DetailManager_VS.cpp:141` need distinct dynamic-data handling. Volatile constants cannot replace all discard maps. |
| Submission and resource states | Begin with one direct scene queue. Record ordered passes with declared reads/writes by subresource, then add parallel recording at measured bottlenecks. Track state in submission order, including shadow slices, scratch copies and external ownership. Retire command allocators, descriptors and storage after the last consumer fence. | Worker completion order differs from queue order. A fence orders queues but does not choose texture states. Handle UAV ordering, DSV/SRV reinterpretation, resize, device loss and external NGX/ReShade work. |
| Queries and readback | Resolve occlusion queries into buffered readbacks. Measure age, waiting and late-result policy before changing culling. Preserve screenshots and editor capture. | Recreating the synchronous query polling loop in D3D12, stale visibility or visible popping. |
| PiP | Keep the second scene and preserve its result until main composition. Explicitly restore per-view constants, target bindings, scissor, histories and shadow ownership. | `xrRenderPC_R4/r2_R_calculate.cpp:483,517–527` clears D3D11 context state twice. A clear only resets bindings. It cannot replace resource transitions. Test alternating views, motion, changed scale, history discontinuities and fallback. |
| Upscaling, UI and presentation | Extract device/queue ownership from NGX capability checks. Route D3D12 resources to the existing pacer without the obsolete DX11 return path. Port the DX11 DLSS and FSR dispatches and ImGui backend separately. | `xrRender/RenderTargetPhaseAA.cpp:183,798–806` and `ogsr_engine/xr_3da/device.cpp:249` remain API-specific. Preserve the DX11 fallback and verify missing DLLs, mode switches, latency and shutdown. |
| ReShade | Preserve D3D12 runtime selection and ensure external state is restored after callbacks. Keep the existing DX11 route on the fallback backend. | `ogsr_engine/xr_3da/ReShadeCompat.cpp:28–86` and bridge `:1689–1780` require ordering around HUD-less capture, HDR, HUD and real/generated frames. Check for duplicate effects, re-entry and teardown under the present lock. |

### Falsifiable sequence

1. **Capture real manifests on D3D11.** Export pass/state combinations and actual binding reuse for stock data, GA and at least one independently maintained shader overlay. Expand the offline probe to real input layouts, MRT formats, depth/stencil and all observed PSOs. Fail visibly on any missing stage. Resolve invalid semantics at the source with visual tests.
2. **Replay a vertical slice offscreen.** Reuse the same input data in a D3D11 reference and a native NVRHI test. Include a depth-writing G-buffer draw with dynamic data, a shadow or light pass, the PiP GS, a second view that reuses a target, a fullscreen combine and a temporal output. Keep a direct D3D12 version of a high-churn draw batch for cost comparison. Verify intermediate buffers, stencil and motion, then measure CPU recording, GPU time, allocations and cold/warm PSO stalls. A fullscreen triangle alone says little about R4.
3. **Run one complete representative scene behind a startup option** only if the previous steps succeed. Compare identical outputs, repeat on hardware, enable parallelism incrementally and prove resize, alt-tab, loading and device teardown. Only then add optional effects one at a time. Avoid a permanent per-pass cross-API renderer that would multiply the handoff under investigation.

### Work estimate and stopping points

These are my planning ranges for one experienced graphics engineer with working test installs, access to target hardware and a stable R4 baseline. They are **low-confidence estimates**. They assume an incremental NVRHI port, retaining existing materials. They exclude a new material language, Vulkan, a complete OpenXRay import and implementation of new FSR features. A person-week is five engineering days.

| Work package | Additional effort | Evidence needed to continue |
| --- | ---: | --- |
| CPU counters, capture correlation, replay and binding manifest | 3–7 days | Reproducible bottleneck and meaningful opportunity |
| #4 equivalent-work AA benchmark | 1–3 weeks, separate issue | Measured round trip on Radeon with validated output |
| Optional On12 investigation | 1–2 weeks time-boxed | Stop on unacceptable translation cost or unsupported targets. No parity promise. |
| Native offscreen slice, layouts, upload and comparison harness | 2–5 weeks | Correct output, stable memory, measured CPU and GPU cost |
| Device foundation, resources, state, uploads and submission beyond slice | 5–9 weeks | No debug errors under resize, reuse and pressure |
| Real shader permutations, materials, geometry, shadows, lighting and queries | 7–13 weeks | Representative scenes, correct visibility, acceptable cold/warm pipeline behaviour |
| PiP, post, histories, UI and capture | 4–8 weeks | Paired replay and visual checks across resolutions and motion |
| Presentation, ReShade, upscalers and existing FG parity | 4–8 weeks | Vendor and fallback matrix passes |
| Mod validation, performance tuning and release hardening | 5–12 weeks | Reproduction on multiple machines and sustained maintenance plan |

The **native path alone totals 27–55 person-weeks** from offscreen slice through release by adding the last six rows. This is a scope model, not a calibrated forecast. The similarity to Savant's 30–50 weeks is weak evidence. Both estimates depend on unknown shader coverage and how much R4 state leaks across passes. Re-estimate after the slice using measured permutation counts, cache churn and actual hours. Maintaining two backends adds continuing test and debugging cost outside this total.

## 7. What would close #7

Attach the #4 run matrix, hardware and driver identities, effective queue depth, per-view CPU/GPU captures and any remaining coverage gaps. Include the best DX11 control, a reasoned decision to run or skip On12, and the measured opportunity for a native backend. If the opportunity is negligible, close with a no-go and the evidence. If it is substantial, give the native slice its own budget and acceptance criteria before committing to production.

**My assessment today:** the strongest positive evidence is that existing SM5.0 materials can reach D3D12 pipeline creation with localized corrections. The strongest reason to wait is that the only measured whole-frame data here already show substantial presentation waiting and a large gain from changing the work done on DX11. The unresolved question is how much of a representative frame a different submission architecture can actually remove.
