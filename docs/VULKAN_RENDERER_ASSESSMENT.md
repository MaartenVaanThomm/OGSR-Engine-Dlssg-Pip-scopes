# Vulkan for OGSR R4

**Dedicated investigation · 12 December 2026 · Companion to [issue #7](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/issues/7) and the [D3D12 assessment](DX12_RENDERER_ASSESSMENT.md)**

[Follow-up on long-term benefits](RENDERER_LONG_TERM_STRATEGY.md) covers shared scene data, GPU-driven rendering and the case for a wider rewrite.

**Recommendation — keep the D3D11 renderer and measure [#4](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/issues/4) first.** Vulkan is a credible way to run these shaders. It has a weak business case as a Windows-only optimization for this fork. D3D12 can reuse more of the working presentation stack and shader compiler. Neither backend has demonstrated a frame-time advantage here. Reopen native Vulkan if a specific portability target, a measured driver problem or a shared backend project justifies owning a second presentation and shader path.

The result that most changes my view is a **real Vulkan draw with three unmodified OGSR shaders**. On an RTX 3090 and an integrated Radeon, the PiP depth pass matched the predicted depth and stencil at every pixel in six controlled cases. That makes a broad HLSL rewrite hard to justify up front. It leaves the hardest product question open. Can we preserve frame generation, pacing, temporal history and mod compatibility at a cost that beats the existing renderer?

| Preliminary claim | What I found | Decision consequence |
| --- | --- | --- |
| Implicit bindings must all be annotated by hand | Compiler shifts plus reflection worked on 323 unmodified modules in the richer configuration. The same constant occupied five different byte offsets across scope stages and variants. | Generate layouts and stage-specific writes. Preserve material names. |
| Vulkan costs the fork DLSS-G | Today's NGX wrapper is D3D12-specific. NVIDIA documents a Vulkan path with different swapchain and lifetime rules. | Budget a separate integration and define acceptable feature differences before committing. |
| FSR support is ambiguous | AMD SDK 2.4 explicitly lists Vulkan for the planned upscaler and both FG providers. The fork pins a different DX11 package. | Vendor API coverage is encouraging. Runtime support on each target adapter remains unverified. |
| DXVK may break the bridge | The reviewed implementation has shared-fence code. Its texture handle type and the native D3D12 consumer are the more concerning boundary. | Test opening a shared texture before spending time on a full DXVK benchmark with FG. |
| A port would save CPU time | No shipping OGSR Vulkan frame, driver comparison or working #4 timing was measured here. | A working shader and a small draw give no FPS estimate. |

## Scope and provenance

The [project plan, sections 1–4](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/16a7b54850a2cb3265b9782685fec108a8e1a537/docs/AMD_FSR_UPGRADE_PLAN.md) targets Windows, newer FSR effects and eventually a decision on native D3D12. This report asks whether Vulkan changes that decision. Source references use the [fork at 16a7b5485](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/16a7b54850a2cb3265b9782685fec108a8e1a537), the same baseline as the companion study. Both reports are published on `pip-dlssg`. Use the pinned tree for the experiments. Renderer paths below start in `ogsr_engine/Layers/` and shader paths in [gamedata/shaders/r3](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/16a7b54850a2cb3265b9782685fec108a8e1a537/Game/Resources_SoC_1.0006/gamedata/shaders/r3).

| Model | Role |
| --- | --- |
| GPT-6.3 Astra, high, via Codex | Sole researcher and author of this Vulkan investigation. Reviewed the code and primary sources, designed, wrote and ran both probes, interpreted results and made the recommendation. No new delegated reviews. |
| SubQ Savant 1.4, high | Prior feasibility inventory and estimates in the supplied `DX12_VULKAN_FEASIBILITY.md`. Its Vulkan assumptions are tested here. |
| Claude Sonnet 5.5, effort unspecified | Prior review appendix to that inventory, including the distinction between the local NGX implementation and available Vulkan support. |
| Claude Opus 5.5, medium | Earlier D3D12 study only. Reviewed migration design, bindings and upload lifetime. |
| Gemini 4 Neon, medium via Antigravity | Earlier D3D12 study only. Reviewed profiling and interop controls. |

## 1. How much HLSL survives?

I enumerated every VS, HS, DS, GS and PS file under the reference R4 shader directory, including nested folders. This is a **source-file census at fixed settings**. Files can be unused, and a single file can produce many game permutations. No frequency weighting, runtime preprocessor replay or external mod pack is implied.

[The sweep](../tools/vulkan_research/sweep.py) compares FXC SM5 with DXC SM6 targeting Vulkan 1.2 SPIR-V, using the same include roots, `main`, row-major packing and defines per input. The first run used `SKIN_0`, `SM_5`, `GBUFFER_OPTIMIZATION`, shadow size 2048 and `TESS_PN` for HS/DS. The **R4** run adds FP16 filter and blend, hardware shadows and PCF, branching, vertex texture fetch, soft water and soft particles. These follow [r4.cpp:716–795](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/16a7b54850a2cb3265b9782685fec108a8e1a537/ogsr_engine/Layers/xrRenderPC_R4/r4.cpp#L716-L795). Quality, weather, skinning, material and mod switches still need real use traces.

| Inputs | Files | FXC | DXC HLSL 2021 | DXC HLSL 2018 |
| --- | ---: | ---: | ---: | ---: |
| Minimal flags, unmodified | 337 | 323 | 25 | 314 |
| R4 flags, unmodified | 337 | 332 | 25 | 323 |
| R4 flags, four temporary source files edited | 337 | 332 | 25 | 332 |

For unmodified R4 the DXC 2018 successes comprise 119/120 vertex, 0/1 hull, 1/1 domain, 6/6 geometry and 197/209 pixel files. **323 of the 332 FXC successes** also passed DXC. All 323 passed `spirv-val --target-env vulkan1.2` without enabling scalar block layout in the validator. Warning-free compilation was not required. Implicit vector truncations deserve review. A passing module says nothing yet about pipeline interfaces, initialized data or visual equivalence.

The language version mattered more than the shader model. In 297 of the 312 failing 2021 logs the compiler diagnosed short-circuiting ternaries with non-scalar conditions. See `common_functions.h:130,146` and `3dss_base.vs:24`. Use `-HV 2018` as a compatibility baseline. Test a future 2021 migration independently. A compiler upgrade should invalidate caches and rerun the corpus.

### What accounted for the other nine?

| Inputs accepted by FXC | DXC failure and controlled change | Remaining risk |
| --- | --- | --- |
| Six water PS files and `ogsr_ssr.ps` | Indexed expressions inside `[unroll(...)]` failed to parse. Replaced the attributes with `[loop]` at `screenspace_water.h:40,74` and `screenspace_reflections.h:54`. Kept loop bounds. | Compare generated code, register pressure, derivatives, divergence and GPU time at each quality. A constant unroll count per permutation is another candidate. |
| `models_lfo_light_dot_weapons.ps:17` | Duplicate TEXCOORD0. Kept only the used `float4 pos2d : SV_Position` parameter, removing two unused inputs. | Its VS failed in both controls. No linked material result. |
| `dx11/tess.hs:39` | DXC explicitly rejects `partitioning("pow2")` for SPIR-V. Substituted `integer` to test compilation. FXC disassembly of the original declares `partitioning_pow2`. | This change can alter geometry. It needs a separate numerical and visual test. |

The five common failures were `fluid_draw_texture.ps` (textureNumber), `fluid_obststaticbox.ps` (boxLBDcorner redefinition), `models_lfo_light_dot_weapons.vs` (convert_to_screen_space), `ssdo.ps` (no main) and `ssss_ogse_final.ps` (smp_rtlinear). These are FXC diagnostics under the test settings. Trace actual entry points, includes and use before calling them game bugs. The fixed copies remained outside the shipping tree.

**Tessellation needs a targeted test.** [R_Backend_LOD.cpp:6–12](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/16a7b54850a2cb3265b9782685fec108a8e1a537/ogsr_engine/Layers/xrRenderPC_R4/R_Backend_LOD.cpp#L6-L12) computes `clamp(ceil(lod^5 * 8), 1, 7)`. The `triLOD` binder in `xrRender/Blender_Recorder_StandartBinding.cpp:59–62,970` feeds the edges and inside level in `dx11/tess.h:32–39`. The hull shader can subsequently write negative levels to discard a patch. [Vulkan spacing modes](https://docs.vulkan.org/spec/latest/chapters/tessellation.html) lack a pow2 mode. Capture D3D11 primitive counts for factors 1 through 7 and discarded patches. Compare equal spacing with explicit positive-factor quantization, preserving discard values. Include PN, height map and combined options, adjacent edges, silhouettes and LOD transitions. A blind integer substitution risks changing levels 3, 5, 6 and 7.

### Bindings and stage interfaces

The experiment uses [DXC's register shifts and automatic assignment](https://github.com/microsoft/DirectXShaderCompiler/blob/main/docs/SPIR-V.rst#hlsl-register-and-vulkan-binding) with `-fvk-use-dx-layout`. In set 0 the probe reserves 256 numbers per stage in VS/HS/DS/GS/PS order, with offsets 0/64/128/192 for b/t/s/u. This sparse numbering makes overlaps easy to detect. Production layouts should be sized from reflection.

SPIRV-Cross reflection on the 323 R4 modules found up to 4 uniform buffers, 12 sampled images and 4 separate samplers per module. The highest relative slots were **5, 42 and 6**. Counting live textures to size a slot-indexed array would be unsafe. No duplicate within these bands, array descriptor or unexpected set was observed. No active storage resource was needed by this sample. Verify every future binding class and descriptor count against actual device limits.

| Where `s3ds_pip_params` was read | Set 0 binding | Byte offset |
| --- | ---: | ---: |
| Base and both reticle GS variants | 772 | 144 |
| Depth PS | 1028 | 0 |
| Base PS | 1028 | 16 |
| Standard reticle PS | 1028 | 80 |
| PSO and SUSAT reticle PS | 1028 | 224 |

An identical name, even at an identical binding, does not imply the same byte layout. Replace `D3DReflect` (`xrRenderPC_R4/r4.cpp:516,557,594`) with a reflected **per-permutation** map of stage, set, binding, type, block size, offset, array stride and matrix layout. Fan each named update out to all affected destinations. Preserve texture and sampler lookup by name from the material script. Check [Vulkan buffer layout rules](https://docs.vulkan.org/guide/latest/shader_memory_layout.html) and run asymmetric matrix tests. The probe's identity transform cannot expose a transposition error.

For the six chains selected by [3dss.s](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/16a7b54850a2cb3265b9782685fec108a8e1a537/Game/Resources_SoC_1.0006/gamedata/shaders/r3/3dss.s), all reflected consumer user inputs matched producer location, semantic name and type. This check ignores built-ins, interpolation, the GS outer primitive array and whether values were actually written. In particular `3dss_base.vs` still leaves RDrops unwritten, the issue exposed by the D3D12 study. The tested depth PS only consumes TEXCOORD0 plus position. A successful draw cannot clear that defect for other consumers.

## 2. A real depth and stencil draw

[depth.cpp](../tools/vulkan_research/depth.cpp) creates a native Vulkan 1.3 device, enables geometry shaders and dynamic rendering, and runs the **unmodified** `3dss_base.vs → 3dss_base.gs → 3dss_zwrite.ps` chain from `3dss.s:12–18`. Two triangles cover a 32×32 target. The input R32 float texture holds distinct exactly representable depths `(pixelIndex + 1) / 2048`. The output is D32 float plus S8, cleared to depth 1. Stencil starts at 2 except for the negative control. The test uses an always-pass depth comparison with writes, stencil equality with reference and masks 2, and zero on stencil operations. It substitutes a clear for the preceding mask draw.

This checks more than pipeline creation. The VS reads an identity transform and attributes at locations 0, 1 and 4. A negative viewport height sets orientation. The GS receives its own parameters. The fragment shader uses the pixel position to load the source, discards selected fragments and writes depth. After explicit transitions, the CPU compares **both aspects** against a separate expectation. The queue is drained between cases to isolate faults.

| Case | Expected depth writes | RTX 3090 | Integrated Radeon |
| --- | ---: | ---: | ---: |
| 0. Unmodified UVs | 1,024 | 1,024 | 1,024 |
| 1. U shifted by 2, rejection off | 1,024 | 1,024 | 1,024 |
| 2. Same shift, GS rejection only | 0 | 0 | 0 |
| 3. Same shift, PS rejection only | 0 | 0 | 0 |
| 4. Enlarged lens, K = 1.2, eyecup inactive | 984 | 984 | 984 |
| 5. Stencil initially zero | 0 | 0 | 0 |

**Zero depth or stencil mismatches in 12,288 pixel pairs. Zero validation errors** with Khronos validation and synchronization validation enabled. NVIDIA driver 617.42 reported Vulkan 1.4.351. The AMD integrated GPU reported driver 2.0.353 and Vulkan 1.4.315. Both were on one Windows 11 PC. The two rejection cases deliberately supply different stage constants to isolate the branches. For case 4 the shader's 0.48 UV radius and GS expansion give a screen-space radius of `1.2 × 1.02 × 0.5 = 0.612` in normalized coordinates. The 40 outside pixels retain depth 1 and stencil 2. This tests coupling across stages, including discard behaviour.

**Limits.** Synthetic geometry, one skinning permutation, float vertex attributes and a simple depth input. No full G-buffer draw, actual scope mesh, moving camera, eyecup geometry, reticle color, UI, presentation, game capture or D3D11 reference image. The test drains the queue and is unsuitable for performance measurement. The integrated Radeon does not stand in for a discrete Radeon or establish FSR provider eligibility.

## 3. Which feature paths actually exist?

### NVIDIA — try direct Vulkan NGX first

The earlier assessment understated the most useful option. [Update_Components.cmd:25–36](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/16a7b54850a2cb3265b9782685fec108a8e1a537/Update_Components.cmd#L25-L36) pins NVIDIA DLSS **v310.7.0**. I verified the local checkout at `a291cc7d`. Its [Vulkan FG helper](https://github.com/NVIDIA/DLSS/blob/a291cc7d2cc642a51566f3dfd5376f635cd1b284/include/nvsdk_ngx_helpers_dlssg_vk.h#L32-L75) exposes `NGX_VK_CREATE_DLSSG` and `NGX_VK_EVALUATE_DLSSG`. Its [SR helper](https://github.com/NVIDIA/DLSS/blob/a291cc7d2cc642a51566f3dfd5376f635cd1b284/include/nvsdk_ngx_helpers_vk.h#L113-L160) exposes Vulkan DLSS creation and evaluation. I compiled and linked references to all four helpers against the pinned Windows x64 library. The address check returned 0. **No NGX initialization, capability query, generation or presentation was performed.**

That path has a close correspondence to [the D3D12 wrapper](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/16a7b54850a2cb3265b9782685fec108a8e1a537/ogsr_engine/Layers/xrRenderDX10/dlssg_ngx_wrapper.cpp#L178-L264). Retain the camera, reset, jitter, motion scale, HDR and HUD-less data model. Replace resources with Vulkan image/view metadata, perform extension discovery before creating the instance and device, check feature availability on that device, and record evaluation on a Vulkan command buffer. Keep inputs valid until GPU completion. Prove one interpolated output and correct UI ordering on supported RTX hardware before porting the pacer. The existing wrapper still calls D3D12 directly at lines 56 and 153.

[NVIDIA Streamline](https://github.com/NVIDIA-RTX/Streamline/blob/625db07d4bca5abc67d781c42af7e7fb0761f1b6/docs/ProgrammingGuideDLSS_G.md#L608-L624) is a second route. It intercepts Vulkan acquire and present, can report failures asynchronously and has [specific VSync restrictions](https://github.com/NVIDIA-RTX/Streamline/blob/625db07d4bca5abc67d781c42af7e7fb0761f1b6/docs/ProgrammingGuideDLSS_G.md#L1113-L1122). Those restrictions describe that integration. Direct NGX pacing behaviour is unverified. Pick **one** owner for presentation. Do not have the engine pacer and a swapchain interceptor both schedule generated frames.

### AMD, ReShade and ImGui

[AMD's 2.4.0 release notes](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases/tag/v2.4.0) explicitly cover Vulkan for upscaling 4.1.2, FG 3.1.6 and 4.0.2 and the FG swapchain. Driver-assisted pacing has separate hardware and driver conditions. PresentMon integration in that swapchain release is DX12-only. The [Vulkan API header](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/v2.4.0/Kits/FidelityFX/api/include/vk/ffx_api_vk.h#L32-L61) expects Vulkan device and function information. Searching the fork's pinned DX11 FSR 3.1.2 dependency cannot determine support in that release.

The current SR and FSR calls are in `xrRender/RenderTargetPhaseAA.cpp:183,836`. Preserve the render and display extents, motion units, jitter sign, depth convention, exposure, reset, masks and pre-UI ordering. Log the selected provider and version per adapter. Verify native scale before sub-native upscaling. Validate analytical and ML FG separately, then test [AMD's swapchain](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/v2.4.0/Kits/FidelityFX/docs/techniques/frame-interpolation-swap-chain.md) as a distinct pacing option. Keep a working non-FG path on unsupported hardware.

`ogsr_engine/xr_3da/ReShadeCompat.cpp:33–41,60,81–86` routes a D3D12 runtime to the bridge. The fallback can retain another runtime, but Vulkan command recording, image layout restoration and HUD-less capture order need explicit validation. `ogsr_engine/xr_3da/device.cpp:9,104,249` uses ImGui DX11. Integrate the [Vulkan renderer backend](https://github.com/ocornut/imgui/blob/master/backends/imgui_impl_vulkan.cpp), including font uploads, descriptors and swapchain changes. Test HDR, alt-tab, resolution change, overlay disable/re-enable, loading and teardown with FG active.

## 4. Can a hybrid or DXVK avoid the port?

### What the two drivers advertised

The bridge creates D3D11 NT shared textures and opens them on D3D12. It creates fences in the opposite direction. See [dx11_dlssg_bridge.cpp:746–764](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/16a7b54850a2cb3265b9782685fec108a8e1a537/ogsr_engine/Layers/xrRenderDX10/dx11_dlssg_bridge.cpp#L746-L764), lines 1093–1127 and 1308–1373. The probe queried Vulkan external image properties for RGBA8 UNORM, R32 float and RG16 float, matching the SDR proxy, converted depth and motion formats. Each query used optimal tiling, 2D, color attachment, sampled and both transfer usages. It also queried D3D12-fence timeline semaphore properties.

| Handle | RTX 3090 | Integrated Radeon |
| --- | --- | --- |
| D3D11 texture, all three formats | Import only, dedicated | Import only, dedicated |
| D3D12 resource, all three formats | Import only, dedicated | Import only, dedicated |
| Opaque Win32, all three formats | Import and export | Import and export, dedicated |
| D3D12 fence timeline | Import only | Import only |

For every image query the compatible handle mask contained only the requested type. [Khronos distinguishes these memory handles](https://docs.vulkan.org/refpages/latest/refpages/source/VkExternalMemoryHandleTypeFlagBits.html). Its [D3D11 and D3D12 fence bits are aliases](https://docs.vulkan.org/refpages/latest/refpages/source/VkExternalSemaphoreHandleTypeFlagBits.html). Import-only describes **who creates the shared object**. Pixel flow and signaling a successfully imported timeline are separate questions. No handles were exchanged here. No claim about bandwidth, actual resource compatibility, HDR or zero-copy operation follows.

If a Windows hybrid becomes necessary, match the physical device by LUID, create shareable textures and fences on the Direct3D side and import dedicated allocations into Vulkan. Test open, exact pixel pattern, monotonic fence values in both directions, timeout recovery, resize and repeated destruction. Specify external ownership transfers and layouts at each handoff. Compare separate input/output rings against a serialized control. A Vulkan scene with D3D12 FG would retain two APIs and new synchronization costs. A DX11 scene with Vulkan AA still needs its result mid-frame. Neither route resolves #4 for free.

### DXVK is a useful control with a specific compatibility risk

At [DXVK 167f9de1](https://github.com/doitsujin/dxvk/tree/167f9de161a4f1b71a5e53f6202ac3d241952ae1), [OpenSharedFence](https://github.com/doitsujin/dxvk/blob/167f9de161a4f1b71a5e53f6202ac3d241952ae1/src/d3d11/d3d11_device.cpp#L1644-L1660) constructs a [shared fence](https://github.com/doitsujin/dxvk/blob/167f9de161a4f1b71a5e53f6202ac3d241952ae1/src/d3d11/d3d11_fence.cpp#L13-L31). The [texture implementation](https://github.com/doitsujin/dxvk/blob/167f9de161a4f1b71a5e53f6202ac3d241952ae1/src/d3d11/d3d11_texture.cpp#L52-L68) selects opaque Win32 for NT handles. OGSR passes the result to native D3D12 `OpenSharedHandle`. The disjoint masks above give no assurance that this works. They do not prove failure of a specific DXVK build or Wine stack.

Run DXVK in an isolated install, logging loaded modules, adapter and exact version. Start with ordinary D3D11 presentation, FG, overlays and vendor AA off. Separately test adapter matching, D3D12 device creation, fence open/signal/wait and each shared image open. Only then enable SR, FG and ReShade one at a time. Follow the [Windows caveats](https://github.com/doitsujin/dxvk/wiki/Windows). No DXVK binary was installed or run. A gain under translation would justify studying the affected driver path. It would not estimate native Vulkan performance. A Linux/Wine target additionally needs its own packaging, windowing, middleware and mod tests.

## 5. What a native implementation would require

If implemented, the native Vulkan backend will be called **R5 Vulkan** and use the startup identifier `renderer_r5_vk`. The existing R4 renderer and the DXVK control remain separate from this proposed backend.

### OpenXRay and NVRHI

I reviewed [OpenXRay PR #2187](https://github.com/OpenXRay/xray-16/pull/2187) at `af3f3bd1`, without building it. The [Vulkan backend](https://github.com/OpenXRay/xray-16/blob/af3f3bd1fa6135511fec8897bbad48f7608f05d5/src/Layers/xrRender/Backend/VulkanBackend.cpp#L144-L185) wraps an existing device and queues in NVRHI. It requests Vulkan 1.2 at line 376, and [configures descriptor indexing, timelines, synchronization2 and dynamic rendering](https://github.com/OpenXRay/xray-16/blob/af3f3bd1fa6135511fec8897bbad48f7608f05d5/src/Layers/xrRender/Backend/VulkanBackend.cpp#L624-L729). Some requested features are clamped to device support. Non-uniform storage-buffer indexing is explicitly required for its instance geometry.

**A specific mismatch matters for OGSR.** The inspected core feature list at lines 660–674 does not enable geometry or tessellation shaders. Both need an explicit support check and device enablement for these R4 paths. The working depth probe enables geometry shaders. This is a reason to adapt device selection before reusing that backend. It does not imply a defect in OpenXRay's own pass set.

The [Slang compiler](https://github.com/OpenXRay/xray-16/blob/af3f3bd1fa6135511fec8897bbad48f7608f05d5/src/Layers/xrRender/Shaders/SlangCompiler.cpp#L209-L280) uses an SM6.6 profile, direct SPIR-V emission and class shifts. Its policy differs from this probe. The [pinned NVRHI fork](https://github.com/OpenXRay/NVRHI/blob/1f503c0e06465025b73e6357f7b7ea82a710555c/doc/ProgrammingGuide.md#L98-L108) has immutable binding sets with strong resource references. Test the same captured draw through raw Vulkan and [NVRHI](https://github.com/NVIDIA-RTX/NVRHI) before selecting a library. Match the library's Vulkan binding offsets to reflection, measure set reuse and check descriptor lifetime across resource replacement. Borrow the queue wrapper, pipeline cache handling and pass declarations first. Importing the complete material system and scheduler would confound the API comparison.

### Minimum design and regression targets

1. **Keep the R4 pass order and scripts.** Capture real shader keys, include resolution, declarations, render states, target formats and vertex layouts from a representative mod and the reference game. Key SPIR-V by compiler build, target, shifts, packing, entry point, macros and transitive source hashes. Store reflection alongside it. Record missed pipelines and cache invalidation. Test a cold first visit and a warm repeat.
2. **Make recording lifetimes explicit.** `ogsr_engine/xr_3da/Engine.h:12–15` provisions nine worker contexts plus the immediate one. `xrRender/R_Backend.h:567–570` finishes and executes lists. Start with one graphics queue, per-worker command pools per in-flight frame and explicit submission dependencies. Recycle after timeline completion. Replace the DISCARD/NO_OVERWRITE paths in `xrRender/R_DStreams.cpp:76,87,191` and `xrRenderDX10/dx10ConstantBuffer.cpp:82` with aligned upload slices. Track high water marks, non-coherent flushes, descriptor pool rollover and deferred destruction.
3. **Describe actual dependencies.** [The second scene](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/16a7b54850a2cb3265b9782685fec108a8e1a537/ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L483-L529) resets state around another calculate/render pair. Rebind viewport, scissor, stencil, pipeline and resources. A state reset provides no Vulkan memory dependency. Track attachment reads and writes, depth and stencil aspects, sampling and transfers across lists. Start with [Khronos synchronization examples](https://docs.vulkan.org/guide/latest/synchronization_examples.html). Keep the same-size scope copy and the resized resolve as separate tests (`xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:245–255`). Keep main AA history isolated from PiP. Test a moving, asymmetric scene for Y inversion, winding, jitter and velocity sign errors.
4. **Own the complete presentation lifecycle.** Implement surface format and present mode negotiation, queue-family support, acquire, resize, out-of-date handling and frame retirement. Avoid per-frame device-idle waits. Follow [present semaphore reuse guidance](https://docs.vulkan.org/guide/latest/swapchain_semaphore_reuse.html). The existing [bridge design](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/16a7b54850a2cb3265b9782685fec108a8e1a537/docs/ARCHITECTURE.md#L72-L86) overlaps work using deferred waits and two output slots. Measure this property again. Preserve ordering, real/generated frame identity and HUD composition through resets.

### Decision gates and cost

The [D3D12 study](DX12_RENDERER_ASSESSMENT.md) found approximately 3.39 ms of incremental PiP frame time in the baseline and 1.81 and 1.54 ms in two optimization runs. These are historical D3D11 measurements on different builds. They do not isolate API cost. As of this review #4 was open with no posted result. Comparing isolated PiP CPU and GPU intervals cannot establish the removable whole-frame cost.

- **First gate, on D3D11.** Use the same build and camera, PiP off/on, a busy draw-heavy scene and a GPU-heavy scene. Fix internal and display size, latency, VSync, caps, AA and overlay state. Separate no bridge, idle bridge and a real AA round trip. Measure main and worker recording, command-list playback, driver-thread CPU, GPU queues, waits and presentation. Use Tracy, ETW and PresentMon with matching frame IDs. Keep driver work off the critical path out of projected savings.
- **Second gate, only for a named target.** If the goal is speed, require repeatable critical-path headroom after cheaper D3D11 changes. If the goal is portability, specify the platform and feature floor. Replay captured shadows, opaque geometry, combine, scope and history through Vulkan and the proposed D3D12 control. Include descriptor churn, upload bytes, cold PSO stalls and residency. Require no unexplained validation errors and review depth, stencil, color, velocity and temporal results before timing.
- **Third gate, before production.** Alternate at least five warmed runs per configuration on target NVIDIA and discrete Radeon hardware. Report per-run medians and p95/p99, spread, real frame time, display intervals, end-to-end latency where measurable, VRAM and crash/reset behaviour. Compare FG off first. A proposed Windows performance bar is a repeatable **at least 10% reduction in median real frame time** in the targeted CPU-limited workload, beyond run noise, with no material p95 regression elsewhere and a credible advantage over D3D12. This is a proposed threshold. For portability use pre-agreed feature and performance floors on the target OS instead.

My **low-confidence planning range** for one experienced graphics engineer, retaining R4 materials and using a thin device abstraction, is below. Estimates cover a Windows parity effort and assume access to representative mods, FG hardware and vendors' supported SDKs. They exclude a general Linux engine port, upstream renderer replacement and a second production native backend.

| Deliverable | Person-weeks |
| --- | ---: |
| Real permutation capture, compiler/cache, reflection, linkage and tessellation | 4–8 |
| Device, memory, descriptors, upload rings, command recording and synchronization | 8–14 |
| R4 passes, shadows, queries, PiP, post effects and temporal correctness | 12–22 |
| Presentation, overlays, resize, HDR and frame pacing | 5–10 |
| SR and FG integrations, fallbacks and hardware qualification | 7–14 |
| Mod regressions, performance, stalls, stability and release support | 6–12 |
| **Total** | **42–80** |

Savant's preliminary estimate was 45–80 person-weeks. The broad overlap reflects similar scope and uncertainty. The experiments reduce concern about basic compilation. They do little to narrow integration and QA cost. I would authorize at most a **2–4 person-week prototype** after the first gate, counted within the estimate, with a captured multi-pass replay and one present/FG feasibility test as deliverables. Stop if resource churn erases the measured CPU opportunity, required presentation behaviour fails, or the project cannot sustain the hardware matrix.

## 6. Reproduction

Use an x64 VS 2022 developer PowerShell, Python 3, Windows SDK FXC 10.0.26100.0, Vulkan SDK 1.4.363.0 with validation layers, DXC 1.9.0.5512 (`01b62ad47`), SPIRV-Tools and SPIRV-Cross. Start at the repository root on `pip-dlssg`. PowerShell 7.4+ preserves native binary pipelines. Use a fresh directory per run. Fetch `origin pip-dlssg` if the reference object is missing.

```powershell
$ref = '16a7b54850a2cb3265b9782685fec108a8e1a537'
$out = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ([guid]::NewGuid().ToString()))
$base = 'Game/Resources_SoC_1.0006/gamedata/shaders'
git archive $ref "$base/r3" "$base/common" | tar -xf - -C $out.FullName
$src = Join-Path $out.FullName "$base/r3"
$tools = (Resolve-Path tools/vulkan_research).Path
$env:PATH = "$env:VULKAN_SDK\Bin;$env:PATH"
$fxc = 'C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\fxc.exe'
Push-Location $out.FullName
try {
    python "$tools/sweep.py" $src minimal --fxc $fxc
    python "$tools/sweep.py" $src r4 --fxc $fxc --r4
    cl /nologo /EHsc /std:c++20 /O2 "/I$env:VULKAN_SDK\Include" "$tools/depth.cpp" /link "/LIBPATH:$env:VULKAN_SDK\Lib" vulkan-1.lib
    $env:VK_LAYER_VALIDATE_SYNC = '1'
    Set-Location r4/2018
    & "$($out.FullName)\depth.exe"
    if ($LASTEXITCODE) { throw 'Depth probe failed' }
} finally { Pop-Location }
```

The sweep records expected failures in `results.json` and per-stage logs. Read the counts even when the script exits successfully. Inspect the JSON reflections before using the draw probe with any other compiler or source. Its bindings and offsets are fixed to this experiment. It runs on every enumerated device and returns nonzero on device failure, validation error or pixel mismatch. The query results are informational. For the edited control, repeat the four file changes in section 1 **only in the extracted copy**, then rerun the R4 command with a fresh output folder. Do not substitute edited shaders in the main draw test.

For the optional NVIDIA link check, use a separate checkout of the pinned SDK and set `NGXROOT` to its root. Save this as `ngx.cpp` in the temporary directory.

```cpp
#include <nvsdk_ngx_helpers_dlssg_vk.h>
#include <nvsdk_ngx_helpers_vk.h>
auto volatile createG = &NGX_VK_CREATE_DLSSG;
auto volatile evalG = &NGX_VK_EVALUATE_DLSSG;
auto volatile createSR = &NGX_VULKAN_CREATE_DLSS_EXT;
auto volatile evalSR = &NGX_VULKAN_EVALUATE_DLSS_EXT;
int main() { return !(createG && evalG && createSR && evalSR); }
```

```powershell
cl /nologo /EHsc /std:c++20 /MD "/I$env:VULKAN_SDK\Include" "/I$env:NGXROOT\include" ngx.cpp /link "/LIBPATH:$env:NGXROOT\lib\Windows_x86_64\x64" nvsdk_ngx_d.lib advapi32.lib user32.lib
.\ngx.exe
```

No engine binaries, game files, SDKs or shader caches are redistributed with this report. The two research tools are standalone and outside the engine build.
