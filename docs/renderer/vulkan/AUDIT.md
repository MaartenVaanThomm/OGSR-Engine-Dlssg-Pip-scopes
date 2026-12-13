# Phase 5 · Evidence audit

GPT-6.3 Astra (Codex) · 13 December 2026

## Workloads and adapter checks

The [stationary inventory](COVERAGE.md), [moving pair](PHASE_3.md) and [yard](INTEGRATION.md) exercise different constraints. The lead independently rehashed the eight ordinal-zero moving draw archives against the cold and warm JSON manifests in tools/vulkan_research. All matched. The synchronous twin also changed the offset to 64 and matched main and PiP on two more frames. This is a second camera workload in the same level. Neither that probe nor the scripted yard supplies a second CPU-limited game benchmark.

[Integrated AMD](yard-amd-a.json) used the same executable and DLL hashes as [RTX 3090](yard-d.json). AMD selected FIFO, NVIDIA mailbox. Both rendered 120 frames with validation, retired all three swapchains and exited cleanly. The [AMD inset](yard-amd-analysis.json) changed only its rectangle, repeated byte exactly and matched the displaced camera much more closely than the first camera. The two references in that report were rendered on NVIDIA. The comparison mixes API and hardware differences.

All eight BGRA file hashes matched the two launch manifests. For each corresponding pair, compare the maximum absolute difference over the four bytes of each pixel at 1280×720.

| NVIDIA vs integrated AMD | Any difference | Greater than one code step | Maximum |
| --- | ---: | ---: | ---: |
| Main frame 0 | 45,738 | 156 | 184 |
| Main frame 120 | 62,835 | 454 | 175 |
| Main plus second camera | 46,009 | 234 | 184 |
| Repeated pair | 46,009 | 234 | 184 |

These are unresolved differences. Do not infer cross-vendor parity or discrete Radeon performance. There is no second NVIDIA driver, discrete Radeon, HDR, device-removal recovery or vendor interpolation run. The two adapters provide functional coverage only.

## Windows production gates

| Question | Strongest evidence | Decision consequence |
| --- | --- | --- |
| Does real rendering agree? | [Terrain](TERRAIN.md) is byte exact with shader-specific arithmetic and mip bias. [Sun](SUN.md) covers a single depth caster. [Lens](LINKED.md) has tens of thousands of differing pixels and a coverage error. [Lighting](PHASE_3.md) fails at 1,235 and 1,219 pixels. | No full-frame parity. Preserve the strict failures. Freeze any new tolerance against new D3D11 reference repeats before opening holdouts. |
| Is the history independent? | The fixture checks separate logical histories. R4 PiP still has a previous projection matching main in the moving sequence. The yard offsets the camera but has no temporal pass. | No independent moving output, disocclusion or ghosting evidence. |
| Is the CPU or GPU faster? | [Archived timing](TIMING.md) puts stationary A/A launch-mean differences between −0.056 and +0.068 ms. [Box capacity](DENSITY.md) includes asymmetric culling costs. Yard submissions lack matched API arms, and the dual-view outlier is real. | No estimate of the target 10% median real-frame saving against best R4 in two CPU-limited game workloads, or advantage over DX12. No GPU-heavy non-regression result. |
| Does the player see improved latency? | Two slots and mailbox bound recording resources. End-frame calls do not measure display intervals. No input event, scanout or pacing trace. | Latency, tails under gameplay and FG pacing remain unknown. |
| Can it manage resources over time? | [64 serial cycles](LIFETIME_SETUP.md) matched 320 outputs. Process private samples spanned 659–915 MiB. The first pipeline took 3.14–3.54 ms under validation, subsequent medians 0.18–0.21 ms. Driver cache was uncontrolled. | No leak exclusion, residency budget, cold-start guarantee or overlapping multipass lifetime proof. Yard retirement still drains the queue. |
| Can it replace R4 for mods? | [323 modules](SHADERS.md) validate in one configuration. Nine FXC successes fail the new path. Captured permutations have special lowering. No live mod corpus, shader hot reload, ReShade or UI compatibility suite. | Keep the D3D11 route available. The yard cannot load saves or serve as a fallback for unsupported passes. |
| Are vendor and display features ready? | [Presentation results](INTEGRATION.md) show one NVIDIA FIFO failure and successful mailbox and AMD FIFO controls. NGX helpers link. No SR or FG evaluation. | No claim for overlays, HDR, exclusive mode, interpolation, multi-monitor moves, recovery after device loss or discrete Radeon. |

## Disposition after independent challenge

Redirect Windows effort to R4 correctness and the shared evidence tools. Retain the native test scene and Vulkan branch for investigation. Defer a product backend. The best contrary argument is that these tests underexercise Vulkan. A stable pipeline cache, batched descriptors, a linear prefix sum and a complete native renderer could change throughput. That possibility warrants a bounded experiment only after profiling finds a specific remaining CPU bottleneck that the simpler paths cannot address. A separate Linux mandate would change the objective and require its own acceptance criteria.

Use the [original estimate](../../VULKAN_RENDERER_ASSESSMENT.md) of 42–80 person-weeks for one experienced graphics engineer as a low-confidence planning envelope. It allocates 4–8 to shader handling, 8–14 to device and resource systems, 12–22 to scene passes, 5–10 to presentation, 7–14 to SR and FG, and 6–12 to QA and release. Prototype code has no measured production completion fraction. Do not subtract the tracker percentage. This excludes Linux, a second production backend and ongoing maintenance.

## Scope reconciliation

4B.2 is reopened. The owned-window test exercised WM_ACTIVATE and keyboard focus. Both foreground counters were zero. There is no global application switch or natural out-of-date evidence. 4B.3 is conditional on VK-023. It answers the original requirement for one runnable native scene with two cameras, using the later DX12 procedural scene. It does not answer whether the initially inventoried Escape scene works. If Escape is required, remove one more credit. The [later DX12 comparison](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/58c4b10c7/docs/renderer/PHASE_4B.md) reaches exact agreement using a changed sky computation. Our frozen f8b023f25 comparison predates that improvement. Do not mix the two shader revisions.

## Why redirect when speed is inconclusive?

There is no matched experiment from which to estimate a Vulkan gain or loss. The second workload credit is for functional rechecking only. Even a future R4 win would leave a separate question. How much does Vulkan add over DX12 on Windows? At [58c4b10c7](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/58c4b10c7/docs/DX12_PROGRESS.md), DX12 can present a native yard and has a separate compatibility path. Its paired engine measurement is still open at that revision. It may absorb the same explicit-API gains. Keep R4 as the working, game-compatible baseline while the DX12 investigation tests that hypothesis. Funding either replacement requires comparable gameplay evidence. A third backend duplicates shader permutation support, vendor integrations, crash triage, driver coverage and continual mod regression testing.

The lower ends of the shader and pass budgets are especially exposed. Per-module arithmetic patches, nine failed translations and unexplained texture filtering require a general policy. The lens coverage error, shared previous projection and lighting differences add pass-level debugging. FIFO recovery and cross-adapter differences pressure presentation and QA. Plan toward the high end, allow for overrun, and re-estimate after a second adapter and an unseen multipass holdout. The 42–80 range is a prior, with no measured productivity multiplier or risk ceiling.
