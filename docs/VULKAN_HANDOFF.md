# R5 Vulkan handoff

**Author — GPT-6.3 Astra (Codex)** · 13 December 2026

[Native Cordon tracker](https://murzinio.github.io/ogsr-vulkan-research/#native) · [Level plan](VULKAN_REAL_LEVELS_PLAN.md) · [Research tracker](https://murzinio.github.io/ogsr-vulkan-research/#research) · [Checklist](VULKAN_PROGRESS.md) · [Checkpoints](VULKAN_CHECKPOINT.md) · [Original plan](VULKAN_RESEARCH_PLAN.md)

For `vulkan-native`, start with the [native Cordon handoff](VULKAN_NATIVE_HANDOFF.md) and [agent prompt](VULKAN_NATIVE_PROMPT.md). The [five open checks](VULKAN_REAL_LEVELS_PLAN.md#research-evidence) now continue on `vulkan-native`. The following instructions cover the earlier research build.

Phase 5 closed at `83bbe4463` with **27 of 32 evidence checks**. Redirect Windows work to R4 and shared tools. We could not measure a gameplay advantage or loss against R4 or DX12. The [audit](renderer/vulkan/AUDIT.md) explains the decision and the low-confidence 42–80 person-week estimate for production work.

## Run the demo on this PC

From the root of `vulkan-research` in PowerShell 7, run one command.

```powershell
pwsh -NoProfile -File ./tools/vulkan_research/Start-VulkanYard.ps1
```

The [interactive launcher](../tools/vulkan_research/Start-VulkanYard.ps1) plays a looping camera path with a second view in the upper right. Press **Escape** or close the window. Keep PowerShell open until cleanup finishes. There is no save loading, menu, playable level or frame generation in this mode. The normal game uses R4. The [in-game twin](renderer/vulkan/INTEGRATION.md) replays selected terrain draws offscreen while R4 supplies every displayed pixel.

Both launchers use the same local setup. The checkout launcher supersedes the loose D: copy.

| Required on this machine | Purpose |
| --- | --- |
| `D:/Build/OGSR-vulkan-research/engine/bin_x64/xrEngine.exe` | Release engine with the opt-in yard entry point |
| `D:/Build/OGSR-vulkan-research/standalone/nativevk/yard/Release/renderer_r5_vk.dll` | Vulkan presenter, draw code and compiled shaders |
| `D:/Gry/OGSR-GA-vulkan-research/bin_x64` | Separate working GA installation with its runtime DLLs and matching game data |
| `$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1` | Cross-project lock installed separately on this PC |

The launchers stage `xrEngine-vulkan-yard.exe` and `renderer_r5_vk.dll` without overwriting existing files. They wait for exit and remove what they staged. If staging fails, check for a surviving process and inspect any existing file before retrying. Never point either launcher at a shared game install. For the recorded binary hashes and expected log see [the final mailbox run](renderer/vulkan/yard-mailbox-e.json). A rebuild can change the hashes.

## Rebuild on Windows

Use a separate source tree for the engine and a separate CMake output directory. Preserve the recorded build if you need to repeat its exact checks. The paths above are the launchers' defaults on this machine. A fresh checkout alone lacks the game, external lock, SDKs, built binaries and private captures.

1. Use VS 2022 Desktop C++ x64 with the Windows SDK, CMake, Python 3.10+ and Vulkan SDK 1.4.363.0 with DXC, glslc, spirv-val and validation layers. The runtime needs Vulkan 1.3 with dynamic rendering and synchronization2.
2. In a **fresh disposable engine copy** of this branch, follow the [engine setup](BUILDING_AND_TESTING.md). Run `Update_Components.cmd` only there. It removes dependency directories before cloning, and some dependencies follow moving branches. In a VS developer shell run `msbuild Engine.sln -m -nologo -v:m -p:Configuration=Release -p:Platform=x64 -nr:false`. The output is `bin_x64/xrEngine.exe`.
3. From the research checkout build the DLL outside the lock. Use a fresh build directory if the CMake cache points at another checkout. The [shader generator](../tools/renderer_research/nativevk/yard/yard_shaders.py) reads the branch's shared yard header. Later DX12 sky revisions change the comparison.

```powershell
$b = 'D:/Build/OGSR-vulkan-research/standalone'
cmake -S tools/renderer_research -B $b -G 'Visual Studio 17 2022' -A x64 -DRESEARCH_VULKAN=ON
cmake --build $b --config Release --target renderer_r5_vk
```

## Verify the handoff

For a CPU-only check from the checkout, use Python with NumPy. The command uses the existing analysis environment. On a new machine substitute a Python interpreter with NumPy installed. These tests need no installation of the game.

```powershell
Push-Location tools/vulkan_research
try {
    & 'D:/Build/OGSR-vulkan-research/analysis/Scripts/python.exe' -B -m unittest test_analyze_linked moving_test test_compare_fixture
} finally { Pop-Location }
```

For the automated 120-frame resize, focus and restore check, use a fresh output name. The [diagnostic launcher](../tools/vulkan_research/run_yard.ps1) exits automatically and checks the game log for `R5VK PASS`. Inspect the JSON and game log in the new directory under `D:/Build/OGSR-vulkan-research`. Check the adapter, presentation mode, validation messages and wall time even on success. FIFO stalled after restore on the recorded NVIDIA setup with validation and a Galaxy overlay layer present. Cause unresolved.

```powershell
pwsh -NoProfile -File ./tools/vulkan_research/run_yard.ps1 -Name "yard-check-$(Get-Date -Format yyyyMMddHHmmss)"
```

Both launchers acquire the lock themselves. Do not nest the wrapper. For any other game, GPU (including WARP), benchmark or focus test, read the lock README beside the wrapper, check existing processes inside the lock and keep it through child exit and cleanup. Release between separate runs. Workers follow the same rules. Keep builds, CPU tests, analysis and retry delays outside. Avoid unfiltered CTest runs because the tree includes graphics tests.

## What to trust and where to resume

Check the [architecture](renderer/vulkan/ARCHITECTURE.md) and [decisions](renderer/vulkan/DECISIONS.md) before extending a probe. Earlier dated investigations describe the code at their recorded revision. Use the final checklist and [review dispositions](renderer/vulkan/REVIEWS.md) for credit. Three checks have narrow scope. **3.1** covers hand-lowered terrain on one driver, **4B.3** covers the procedural yard, and **5.1** covers functional checks with a second camera workload and integrated AMD.

| Open check | Evidence and next discriminating test |
| --- | --- |
| 3.2 | [Lens](renderer/vulkan/LINKED.md) still differs despite [one exact shadow caster](renderer/vulkan/SUN.md). Isolate the extra covered pixel and compare the unblended lens against repeated D3D11 controls. |
| 3.3 | [Moving and lighting](renderer/vulkan/PHASE_3.md) show shared previous projection and lighting differences. Verify independent prior matrices and chain two frames before claiming temporal parity. |
| 3.4 | [Lifetime](renderer/vulkan/LIFETIME_SETUP.md) used serialized cycles. Measure overlapping real passes with fence retirement and separate driver-cache controls. |
| 4B.2 | [Presentation](renderer/vulkan/INTEGRATION.md) tested an owned peer. Verify actual application switching and isolate overlay, validation and FIFO restore effects. |
| 4B.4 | [Gameplay inventory](renderer/vulkan/SCENE.md) lists the missing passes. Matched game runs, display timing and frame generation require a representative native path. Yard host intervals cannot answer that question. |

The branch includes source, test programs, manifests, selected raw intervals and result tables. Original saves, shader caches, draw archives, raw attachment dumps and most game logs remain private. Preserve the D: build root and the E: references named in [visibility inputs](renderer/vulkan/VISIBILITY_INPUTS.md) and [integration](renderer/vulkan/INTEGRATION.md). Check hashes before reusing them. Record new captures separately if the pins change.

For model roles and lessons use the [contributor log](renderer/vulkan/CONTRIBUTORS.md) and [final retrospective](renderer/vulkan/RETROSPECTIVE.md). The latter includes restart criteria.

For both research and native Cordon milestones use the [new publication procedure](VULKAN_REAL_LEVELS_PLAN.md#updating-the-tracker) on `vulkan-native`. The original research branch and its publisher predate the two-view site. Publishing from that branch would replace the native tracker.
