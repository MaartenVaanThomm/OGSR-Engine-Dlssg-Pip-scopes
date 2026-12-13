# Phase 4B · Two integration paths

GPT-6.3 Astra (Codex) · 13 December 2026

## Game capture and twin

The existing DX12 freeze bridge remains the source of draw state. In the private install, run_capture.ps1 with -Moving -Twin -LensTrace stages a sibling r5_vk_twin DLL. After a successful capture the engine calls ReplayTerrain synchronously. The module checks the pinned shader pair and driver, runs validation and compares all attachments before unloading. Every displayed game pixel still comes from R4. Module startup, capture copies, readback and validation cost roughly two seconds per call. This path is unsuitable for frame timing.

| Run | R4 frames | PiP | Main |
| --- | --- | --- | --- |
| [Cold 64](twin-cold-64.json) | 896–897 | 2 × 3 exact | 2 × 5 exact |
| [Warm 192](twin-warm-a.json) | 1024–1025 | 2 × 3 exact | 2 × 5 exact |

These 32 attachment comparisons cover a terrain draw on RTX 3090. The game still supplies prior state. Neither full native scene rendering nor independent history follows from them. The twin executable predates the yard entry point.

## Window system

[Standalone log extracts and hashes](wsi.json) cover Win32 acquire, dynamic clears, resize, an owned foreground peer, minimize, explicit retirement, destruction with a pending frame and same-window recreation. RTX 3090 FIFO missed four progress checks after minimization. Retain the failure. Two mailbox launches on that device and AMD integrated FIFO each passed 43 checks. The bad window, lost window and injected validation controls failed as intended. Out-of-date was injected. Driver-generated out-of-date remains unverified. Three loader messages about Galaxy overlay naming are recorded separately from validation-type warnings and errors.

## Native path

Build the Release engine plus the renderer_r5_vk target in the Vulkan-enabled standalone build. Put renderer_r5_vk.dll next to the executable. Launch with -nodlssg -renderer_r5_vk -r5_yard to animate the 600-frame camera path until Escape or close. The engine creates its normal HWND before device creation. The DLL owns the Vulkan instance, device, swapchain, message loop, mesh and pipeline. No D3D surface supplies scene pixels. This is a startup branch before simulation, level loading, UI, sound and the regular frame loop. It has no GA renderer selection in menus. Normal launches do not require the Vulkan DLL.

The mesh and HLSL come from dx12-research at f8b023f25, blob f8051d64c. This includes the sky cap and precise outputs. The generator converts the camera to push constants, leaves the shared pixel math intact and validates both modules. The main and offset cameras each draw the full mesh with separate transforms. A scoped color and depth clear precedes the inset. The border is outside its viewport. No scope distortion, lens shader, history, material streaming or post-processing is present.

The first pilot used the earlier sky shader. It presented 120 frames but missed focus loss and crashed in the static light destructor at CRT exit. That run earns no credit. The revised path connects the statically linked renderer interfaces without initializing an R4 device and uses an owned foreground peer to verify actual focus transfer. The launcher requires a clean exit as well as a renderer marker.

The second run exited cleanly with status 1 when Windows refused the global foreground request. The third, [yard-c](yard-c.json), passed 120 presents, a 1280×720 → 960×540 → 1280×720 resize, minimize and restore, one WM_ACTIVATE loss and recovery, three swapchain destructions and process exit 0. Both windows acquired thread focus. The global foreground remained elsewhere. This is the focus-loss lifecycle equivalent within the process. A literal system Alt+Tab between applications remains untested. No synthetic system input was used.

## Native dual-view result

[yard-d](yard-d.json) used DXC -fvk-use-dx-position-w on the unchanged pixel source. The tool implements the reciprocal first identified by Sonnet. This corrected a mistaken lead assumption that the default compilation would already match the fog calculation. Compare [without](yard-c-analysis.json) and [with](yard-d-analysis.json) the option. Both runs used the corrected DX12 sky cap. At camera 120 of 600 and 1280×720 on RTX 3090, differing pixels fell from 84,571 to 954 against D3D11 and 84,569 to 952 against D3D12. Maximum channel error remained 175 of 255. No exact or perceptual parity credit. Direct3D reference logs, revisions and channel order were checked by [analyze_yard.py](../../../tools/vulkan_research/analyze_yard.py) against E:/Build/r5-yard-precise, arms 0a and 0r. Those files remain private.

Turning on the second camera changed 202,801 pixels confined to the expected inclusive border (640,10)–(1269,366). Rendering the same pair again produced identical bytes. Inside the border, mean absolute RGB error versus nearest-neighbor camera 120 was 0.865 steps, versus 42.492 for camera zero. This discriminates a second camera from a copied main view. It establishes a complete procedural scene under the revised scope only. The original Escape scene is incomplete.

Reproduce with PowerShell 7 from the checkout using tools/vulkan_research/run_yard.ps1 -Name yard-new, then run the analyzer with the fresh D:/Build/OGSR-vulkan-research/yard-new directory and optional reference root. Use -Amd for physical device 1 on this PC. Check the actual adapter marker before attributing results. Only the launcher starts the game.
