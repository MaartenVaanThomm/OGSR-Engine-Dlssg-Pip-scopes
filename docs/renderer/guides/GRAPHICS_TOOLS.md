# Graphics diagnostics for OGSR

**GPT-6.3 Astra (Codex) · 20 December 2026**

Start with the symptom and reproduce it in a normal build. The table links to project checks that can narrow a discrepancy before a GPU capture. For executable locations and machine-specific setup, see `~/.t3/projects/t3-setup/lessons/gpu-capture-tools.md` on the owner's PC.

## Choose a measurement

| Question | First check | Follow-up |
|---|---|---|
| Did the two runs render the same view? | [Replay contract](../../../tools/immersion_test/CONTRACT.md), [route](../../../tools/renderer_research/level_walk/README.md), [live log and samples](../../../tools/renderer_research/level_live/README.md) | Compare camera, jitter, scene, draw IDs and coverage before comparing colour. |
| Where did this pixel change? | [R4 attachments](../../../tools/renderer_research/attachments/README.md) and the corresponding native plane | RenderDoc for native R4 or Vulkan. PIX for R5 DX12. Inspect the first divergent draw, bound subresource, constants, sampler, depth test and blend. |
| Is the scope wrong before composition? | Compare PiP inside its measured scissor, then lens centre, glass ring, bezel, and finally the [UI](../../../tools/renderer_research/level_ui/README.md). | Capture the same zoom transition on both paths. Check the actual mask, depth, reticle, overlay order and the copy to the swap chain. |
| Is a material, light or shadow missing? | [G-buffer](../../../tools/renderer_research/level_lighting/README.md), [receiver and local lights](../../../tools/renderer_research/level_lighting/RECEIVER.md), [forward draws](../../../tools/renderer_research/level_lighting/FORWARD.md), [sprites](../../../tools/renderer_research/level_lighting/SPRITES.md) | Inspect shader permutations and the draw that wrote the surface. Check the [OGSR-only bunker](../native/N7_OGSR_BUNKER.md) for the frozen terrain regression. |
| Did a highlight clip or a fade turn the screen black? | [Highlight witnesses](../../../tools/renderer_research/level_lighting/HIGHLIGHTS.md), FP16 scene, post, exposure, grade, final UI and present | Compare in the same colour domain. Check game-supplied fade and brightness. An all-black frame cannot prove detail parity. |
| Why does frame time rise near NPCs or during zoom? | PresentMon frame times, [Tracy zones](../../TRACY_SCOPE_PROFILING.md), [trace audit](../../../tools/renderer_research/trace_audit/README.md) | Use Nsight Systems or WPR/WPA, GPUView and [ETW analysis](../../../tools/renderer_research/etw/README.md) for thread waits and queue gaps. Use [timestamp queries](../../../tools/renderer_research/queries/README.md) for GPU intervals. |
| Which GPU pass is expensive? | Reproduce the same workload with and without PiP. Check CPU submission and GPU waits first. | Use Nsight Graphics GPU Trace on NVIDIA for expensive ranges and its Shader Profiler for hotspots. Record counter availability. |
| Is a PSO or binding invalid? | [DXBC reflection](../../../tools/renderer_research/native12/SHADER_CHECK.md), [DX12 probe](../../../tools/dx12_research/dxbc_probe.cpp), [Vulkan depth probe](../../../tools/vulkan_research/depth.cpp) | FXC for SM5, DXC for SM6, Vulkan validation and SPIR-V tools for Vulkan. Preserve the actual target, defines and compiler flags. Device tests require the lock even without a window. |
| Did the renderer reject a frame or lose the device? | [Startup](../../../tools/renderer_research/startup/README.md), [resource lifetime](../../../tools/renderer_research/level_life/README.md), first failing guard, HRESULT and debug-layer messages | Use CDB or WinDbg with matching PDBs for CPU faults. For NVIDIA GPU exceptions, check whether Aftermath produced a dump. Preserve the original log and debug run separately. A clean process exit alone proves little. |

## Capture a comparable pair

1. Follow [installation policy](../native/N7_INSTALLATIONS.md). Use OGSR alone for ordinary tests and a separate OGSR + GA pair for scopes. Match save, route, build identity, settings, resolution, warm-up, and main or PiP view. Keep R4 on native D3D11. PIX sees [translated calls](https://learn.microsoft.com/en-us/windows/pix/gpu-captures/capture-d3d11-apps) on R5's D3D11On12 path.
2. Use D: or E: for builds, active installs and hot scratch. Check launcher defaults, per-process TEMP/TMP, profiler output, video and crash-dump destinations before launch. No C: staging. Use a fresh run directory and keep links outside guarded installs.
3. Use the [shared test mutex](../../DX12_NATIVE_PLAN.md#t3-test-mutex) for each game, GPU, WARP, capture, GPU replay, benchmark or focus test. Check for busy processes inside the lock. Keep it through child exit and cleanup. Avoid nesting a runner that already takes it. Build and analyze CPU-only evidence outside the lock.
4. Choose replay indices, then correlate them to device frames using that run's log. See [R4 dump arguments](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_attachment_dump.h#L6) and [native sample arguments](../../../ogsr_engine/Layers/xrRenderPC_R4/level_live_bridge.h#L454). Do not carry offsets between profiles. The [frozen bunker procedure](../native/N7_OGSR_BUNKER.md) has specific unjittered inputs. Keep its verdict separate from jittered N8 comparisons.
5. Use one graphics capturer per diagnostic run. Check the symptom still occurs and replay works. Confirm fixes on a clean run without capture hooks. Separate [debug-layer runs](../../../ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp#L255) from performance results. Preserve warning counts even when error counts are zero.
6. After each batch and before handoff, archive retained evidence privately in a separate run folder under `V:\BzExcluded\R5-Archive\DX12` or `V:\BzExcluded\R5-Archive\Vulkan`. Include executable and input hashes, arguments, frame mapping, logs, controls and verifier results. Verify SHA-256 and replay paths from the archive before retiring staged copies. Remove only your own unnecessary disposable files. Protect shared and live dependencies, controls, saves and unique evidence. Existing C: cleanup is coordinated separately. Include these rules in worker briefs and handoffs.

## CPU-only checks from the repository root

PowerShell 7 on the owner's PC has Python 3.11 and a separate NumPy installation. This example confines the import path to a child shell.

```powershell
pwsh -NoProfile -Command {
    $ErrorActionPreference = 'Stop'
    $scratch = New-Item -ItemType Directory -Path (Join-Path 'E:/Build' ([guid]::NewGuid().ToString()))
    $env:TEMP = $env:TMP = $env:TMPDIR = $scratch.FullName
    $env:PYTHONPATH = 'E:/Build/native-N0-20261213/analysis'
    py -3.11 -B -m unittest discover -s tools/renderer_research/attachments -p 'test_*.py'
    if (-not (Get-ChildItem -LiteralPath $scratch.FullName -Force)) {
        [IO.Directory]::Delete($scratch.FullName)
    }
    exit $LASTEXITCODE
}
```

For version-specific private checks, read the matching local lead checkpoint if available. Keep the verifier revision alongside its captures. An offline comparison with no thresholds is a measurement only.

## Tracy on this fork

Set `CONFIGURATION_GA=ReleaseTracyProfiler` only for the instrumented build environment and build Release x64. [Engine_properties.props](../../../ogsr_engine/Engine_properties.props#L30) enables on-demand Tracy without frame images. Match the [client protocol](../../../3rd_party/Src/tracy/public/common/TracyProtocol.hpp#L12) to the viewer and capture CLI. The local client reports 0.11.2, protocol 72. [PiP CPU zones and plots](../../../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L705) include `pip_scope_pass` and `pip_res_scale`. Confirm actual instrumentation on the selected backend before interpreting missing zones. Retain a normal Release run as the timing control.

## Windows workstation inventory

Checked on 20 December 2026. File presence and binary metadata do not establish that a given game build can be captured or profiled. Recheck versioned directories after upgrades. The T3 inventory gives exact subdirectories and setup notes.

The private installation record for Nsight and Tracy is `V:\BzExcluded\R5-Archive\DX12\ProfilerInstall-OGSR-20261220\replay.json`. Use the x64 Systems CLI. Its version check passed. The Graphics install includes the host, target and Aftermath utilities. Samples and SDKs were omitted. Neither a CUDA Toolkit install nor a driver update was required.

| Tool | Location and use |
|---|---|
| RenderDoc 1.47 and PIX 2612.15 | `%ProgramFiles%/RenderDoc/qrenderdoc.exe` for [pixel history](https://github.com/baldurk/renderdoc/blob/v1.x/docs/how/how_inspect_pixel.rst) and Python replay. `%ProgramFiles%/Microsoft PIX/2612.15/WinPix.exe` for DX12. CLI tools alongside them are `renderdoccmd.exe` and `pixtool.exe`. |
| [Nsight Graphics](https://developer.nvidia.com/nsight-graphics/get-started) 2026.4.1 and [Aftermath](https://developer.nvidia.com/nsight-aftermath) | `%ProgramFiles%/NVIDIA Corporation/Nsight Graphics 2026.4.1/host/windows-desktop-nomad-x64/` contains `ngfx-ui.exe`, `ngfx.exe`, `nv-aftermath-monitor.exe` and `nv-aftermath-format.exe`. |
| [Nsight Systems](https://developer.nvidia.com/nsight-systems) 2026.6.1 | Under `%ProgramFiles%/NVIDIA Corporation/Nsight Systems 2026.6.1/`, use `host-windows-x64/nsys-ui.exe` and `target-windows-x64/nsys.exe`. |
| Tracy GUI and capture CLI | `%LOCALAPPDATA%/Programs/Tracy/` contains `tracy-profiler.exe`, `tracy-capture.exe` and `PROVENANCE.txt`. Local unsigned Release build by Mistral 5 Flash (High) from [upstream b9ee0d3](https://github.com/wolfpld/tracy/tree/b9ee0d3b4c726c166977fb83969e98349423388e). All 21 common files match after normalizing line endings. Live connection unverified. |
| Windows Performance Toolkit and debuggers | Under `%ProgramFiles(x86)%/Windows Kits/10/`, use `Windows Performance Toolkit/` for WPR, WPA, xperf and GPUView, and `Debuggers/x64/` for CDB, WinDbg and GFlags. The Windows SDK `bin/10.0.26100.0/x64/` includes FXC, DXC and DXCapsViewer. Windows also has DXCap, D3DConfig, DxDiag and both D3D debug layers. |
| [Vulkan SDK](https://vulkan.lunarg.com/doc/view/latest/windows/getting_started.html) | `$env:VULKAN_SDK\Bin` points into 1.4.363.0. Use vkconfig, Khronos validation, VulkanInfo, GFXReconstruct, glslang, glslc, Slang, DXC and SPIR-V validation, disassembly, optimization and reflection tools. Pin compiler paths. See [Vulkan assessment](../../VULKAN_RENDERER_ASSESSMENT.md). |
| Presentation, monitoring and video | PresentMon is bundled with FrameView SDK. Check its CLI schema before parsing. GPU-Z, HWiNFO64, NVIDIA SMI, MSI Afterburner and RTSS provide hardware context. Record overlays and disable capture interference for clean comparisons. Use FFmpeg and ffprobe for [replay recordings](../../../tools/immersion_test/README.md). |
