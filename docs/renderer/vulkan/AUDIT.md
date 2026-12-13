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
