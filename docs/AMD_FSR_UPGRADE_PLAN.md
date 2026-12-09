# AMD FSR upgrade plan

Status **Planned** · 2026-12-09

Keep the DX11 scene renderer and use D3D12 for the new FSR effects. Measure the cost of the mid-frame texture handoff first. Reuse the existing D3D12 presentation path for frame generation and evaluate a native DX12 renderer separately if the measurements justify it.

OGSR currently builds a DX11 port of the FSR 3.1.2 upscaler. The AA pass already provides scene color, depth, motion vectors, jitter and history reset. The DLSS-G bridge creates a D3D12 device on the rendering adapter, uses shared textures and fences, and currently gates bridge startup and scene capture on NGX. See [SDK pin](../Update_Components.cmd#L36), [AA dispatch](../ogsr_engine/Layers/xrRender/RenderTargetPhaseAA.cpp#L794) and [bridge architecture](ARCHITECTURE.md).

| Target | Planned support |
| --- | --- |
| **FSR Upscaling 4.1.2** | RX 6000, 7000 and 9000 series and supported Ryzen APUs. Keep the existing DX11 FSR 3.1.2 path as the fallback. |
| **FSR Frame Generation 3.1.6** | Analytical provider for supported GPUs that lack the ML provider. Start with one generated frame per rendered frame. |
| **FSR Frame Generation 4.0.2** | ML provider for RX 9000 or newer. Share the frame-generation integration with 3.1.6. |

Use the signed D3D12 DLLs from [AMD FSR SDK 2.4](https://gpuopen.com/amd-fsr-sdk/). Query provider availability on the selected adapter and log the actual provider, version and fallback reason. Pin provider versions for benchmark runs so driver overrides do not change the comparison. See [AMD hardware and API requirements](https://gpuopen.com/amd-fsr-framegeneration/).

## Tracking

| Planned GitHub issue | Plan section | Depends on |
| --- | --- | --- |
| [#4](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/issues/4) | [Benchmark DX11/DX12 interop](#1-measure-dx11dx12-interop) | Baseline captures on Radeon |
| [#5](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/issues/5) | [Add FSR 4.1.2 upscaling](#2-add-fsr-412-upscaling) | Interop benchmark and go/no-go |
| [#6](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/issues/6) | [Add FSR 3.1.6 and 4.0.2 frame generation](#3-add-fsr-frame-generation) | Vendor-independent D3D12 presentation path from the interop work |
| [#7](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/issues/7) | [Evaluate a native DX12 renderer](#4-evaluate-a-native-dx12-renderer) | Interop and CPU profiling results |

Run the interop benchmark first. If the round trip is viable, prototype FSR 4.1.2 upscaling next. Once the presentation path works without NGX, FG can proceed independently of the upscaler result. Validate analytical FG before ML FG so RX 6000 and 7000 users can benefit. Revisit AMD's swapchain and a native backend after profiling.

## Tools and integration options

| Tool or option | How it fits this fork |
| --- | --- |
| Existing DX11/DX12 bridge, NVIDIA NGX and the engine pacer | Start here. Reuse shared handles, fences and the D3D12 presentation path. Move NGX capability checks into the NVIDIA backend and verify that the NVIDIA path still behaves correctly. [Bridge architecture](ARCHITECTURE.md) |
| AMD FSR SDK 2.4 and AMD FG swapchain | Use signed D3D12 effect DLLs and manual FG dispatch first. Evaluate the AMD swapchain separately for driver-assisted pacing and its UI composition options. [SDK](https://gpuopen.com/amd-fsr-sdk/) · [Swapchain](https://gpuopen.com/manuals/fsr_sdk/techniques/frame-interpolation-swap-chain/) |
| Microsoft D3D11On12 | Runtime translation runs D3D11 calls on a D3D12 device. Wrapping or unwrapping compatible render targets can remove some copies, but resource handoffs still require synchronization. Benchmark the translation layer's CPU and memory overhead and verify deferred contexts, ReShade hooks and resource compatibility before adopting it. [D3D11On12](https://learn.microsoft.com/en-us/windows/win32/direct3d12/direct3d-11-on-12) · [Resource interop](https://microsoft.github.io/DirectX-Specs/d3d/TranslationLayerResourceInterop.html) |
| DXVK | Translates DX11 to Vulkan at runtime. Useful as a separate compatibility or performance comparison. FSR SDK 2.4 supports Vulkan, but this route would still require access to renderer inputs and Vulkan effect integration. [DXVK](https://github.com/doitsujin/DXVK) |
| NVRHI and OpenXRay | NVRHI can handle resource-state tracking, descriptor binding and deferred destruction for a native backend. Review OpenXRay's frame graph PR for reusable ideas and check compatibility with OGSR's shaders and passes. Integrating it requires source changes across the renderer. [NVRHI](https://github.com/NVIDIA-RTX/NVRHI) · [OpenXRay PR](https://github.com/OpenXRay/xray-16/pull/2187) |
| Tracy, GPU timestamps and bridge pacing CSV | Profile DX11 scene and CPU submission costs with the existing Tracy build. Use D3D12 timestamps and queue timings to isolate the handoff and effect. Extend the existing pacing CSV for AMD FG timing and correlate it with capture results. [Tracy setup](TRACY_SCOPE_PROFILING.md) · [Bridge CSV](ARCHITECTURE.md) |
| PIX, Radeon GPU Profiler and PresentMon | Use PIX or RGP to inspect D3D12 submissions, barriers and queue stalls. Use PresentMon to cross-check present intervals and the engine's frame counts. Measure input-to-display latency separately where capture hardware is available. [PIX](https://devblogs.microsoft.com/pix/) · [RGP](https://gpuopen.com/rgp/) · [PresentMon](https://github.com/GameTechDev/PresentMon) |

## Risks to verify

| Risk | What to check |
| --- | --- |
| Upscaling consumes its own performance gain | DX11 must wait for the output mid-frame. Test copy bandwidth, loss of GPU overlap, texture allocation and VRAM use at each resolution. Capture matched resolutions to isolate overhead, then compare actual gameplay settings to see whether upscaling improves delivered performance. |
| Cross-API resource hazards | Check adapter selection, shareable formats and UAV support, fence ordering and resource lifetime under resize, device loss and teardown. Validate both debug layers. |
| Temporal artifacts | Check vector sign and scale, depth, camera data, jitter and history reset. Inspect fast pans, disocclusion, weapon edges, scope reticles and transitions into or out of PiP. |
| UI and presentation | Verify HUD-less capture and ReShade ordering. Test VRR and VSync, windowed and fullscreen modes, and base FPS near AMD's recommended lower bounds. Report rendered and presented FPS separately. |
| Provider and dependency regressions | Test startup with AMD DLLs absent or incompatible, and a clean install with the signed DLLs. Record driver and effect versions and test DLSS-G on NVIDIA after bridge changes. |

## 1. Measure DX11/DX12 interop

- [ ] Enable the interop path independently of NGX. Preserve native DX11 startup and NVIDIA frame generation if the AMD path is unavailable. Reuse the same-adapter device, shared handles and GPU fences.
- [ ] At the AA dispatch point, pass representative color, depth and motion vectors to a dummy D3D12 pass and return a display-resolution texture to DX11. Validate sharing and UAV format compatibility. Check buffer lifetime during resize and teardown. Keep the path GPU-only.
- [ ] Compare native DX11 with the no-op bridge at the same internal and output resolutions. Log copy and fence-wait costs and median and 95th-percentile rendered frame times at 1080p and 1440p, with and without PiP. Separate the interop overhead from any effect dispatch time.
- [ ] Record a go/no-go for the upscaling path based on frame-time cost and correctness. Frame generation can proceed independently because it uses the end-of-frame presentation path.

## 2. Add FSR 4.1.2 upscaling

- [ ] Add an opt-in provider at the existing AA dispatch point. Verify motion-vector scale and direction, depth convention, input color/exposure, jitter and output sizing against the SDK contract. Return the result before the existing scope and HUD composition passes.
- [ ] Rebuild resources and reset history on resolution or quality changes and camera discontinuities. Fall back to the existing DX11 FSR path when the AMD DLLs or compatible provider are unavailable or initialization fails.
- [ ] Compare against DX11 FSR 3.1.2 at matched render scales and against native rendering. Record frame time, ghosting and disocclusion around the weapon, scope and foliage. Verify at least one Radeon on each available hardware tier and record coverage gaps.

## 3. Add FSR frame generation

- [ ] Add an AMD backend to the D3D12 presentation path. Start with SDK manual dispatch and the existing pacer. Prepare frame IDs, depth, motion vectors, jitter, camera data and history resets for each real frame. Keep FG selection independent of the AA or upscaling provider.
- [ ] Verify the 3.1.6 analytical provider and then the 4.0.2 ML provider. Capture HUD-less color independently of ReShade and verify HUD composition on generated frames. Check PiP edges and fast camera movement with ReShade both enabled and disabled.
- [ ] Test resize, alt-tab, display and FG mode changes, loading screens, shutdown and NVIDIA DLSS-G regressions. Measure real and presented FPS, frame intervals and latency on Radeon. Use AMD's recommended input rates of at least 60 FPS for 3.1.6 and 30 FPS for 4.0.2 as test reference points. [AMD pacing and minimum frame rates](https://gpuopen.com/manuals/fsr_sdk/techniques/frame-interpolation-swap-chain/)
- [ ] Evaluate AMD's swapchain if the manual path has pacing problems or driver-assisted pacing becomes a requirement. AMD requires its swapchain to dispatch FG during presentation for driver-assisted pacing. [AMD swapchain integration](https://gpuopen.com/manuals/fsr_sdk/techniques/frame-interpolation-swap-chain/#driver-assisted-frame-pacing)

## 4. Evaluate a native DX12 renderer

- [ ] Use the interop traces and CPU profiling to identify which bottleneck a renderer port would address. Compare the current bridge, a D3D11On12 experiment with shared underlying resources, and a native backend using OpenXRay's NVRHI work as a reference.
- [ ] Scope the DX12 port across pipeline state, descriptors, resource lifetime and barriers, and command submission. Estimate the work to retain shader and material compatibility, PiP and ReShade behavior. Document a go/no-go independently of the FSR features.

[Microsoft D3D11On12 and performance considerations](https://learn.microsoft.com/en-us/windows/win32/direct3d12/direct3d-11-on-12) · [Microsoft DX12 porting guide](https://learn.microsoft.com/en-us/windows/win32/direct3d12/porting-from-direct3d-11-to-direct3d-12) · [OpenXRay NVRHI renderer proposal](https://github.com/OpenXRay/xray-16/pull/2187)
