# Vulkan lifetime and pipeline measurements: setup

**Author — Claude Sonnet 5.5** · 13 December 2026

**Status: Release build verified, measurements pending.** No measurement is claimed here. This page defines the opt-in `--stress N` mode of `nativevk_opaque` ([opaque.cpp](../../../tools/renderer_research/nativevk/opaque.cpp), [lifetime.h](../../../tools/renderer_research/nativevk/lifetime.h)) and how to read its output. Results belong in a separate evidence page after a locked run.

## Method

Follows the D3D12 report in `docs/renderer/PHASE_3.md` at `70c6f65fe` ("Repeated linked submission" and "Memory and pipeline creation report"): one device for the whole process, per-iteration objects released and sampled after each iteration, QPC brackets around pipeline creation only, first call reported against the median of the rest, process private bytes after release, raw series kept.

| Item | D3D12 (70c6f65fe) | This mode |
| --- | --- | --- |
| Device | one device, queue, fence | one Vulkan instance, device and queue (`withDevice`, unchanged) |
| Per-iteration objects | released each iteration | command pool, buffers, images, views, samplers, shader modules, descriptor pool and set, pipeline, layout: all destroyed at the end of each cycle |
| Pipeline timing | QPC around `CreateGraphicsPipelineState`; PSO recreated each time | QPC around `vkCreateGraphicsPipelines` only, pipeline recreated each cycle |
| Driver cache | untouched, first call "cold only within this process" | one `VkPipelineCache`, created empty before cycle 1 and retained to the end |
| Correctness | comparison each iteration | exact byte comparison of every output each cycle; any mismatch or validation error aborts |
| Memory | process private bytes, DXGI local/nonlocal after release | `PrivateUsage` after `waitIdle` retirement; DXGI local/nonlocal if available |

"First use" means cycle 1: empty `VkPipelineCache`. "Subsequent" means cycles 2..N: the cache holds the cycle 1 result. The driver's own on-disk or in-memory caches are not cleared, so cycle 1 is cold only relative to the app-level cache and this process, not relative to the driver. Cache size after each cycle is reported, so a cache that is ignored by the driver (size stays at header size) is visible.

## Use

```text
nativevk_opaque draw.bin shaderDir normal dumpDir|- --stress N
```

| Argument | Meaning |
| --- | --- |
| `--stress N` | N in 1..100000, after the four standard arguments, `normal` mode only. Without it behaviour and output are unchanged (single replay, `skip` and `probe-bias` controls intact). |
| `dumpDir` | In stress mode written during cycle 1 only, so file I/O does not distort later timings. |

Run it through the shared PowerShell 7 lock like every other GPU run, on the private D: install, with the terrain or shadow draw used for the exact replays ([terrain](TERRAIN.md), [sun](SUN.md)). The lock is the lead's to hold; this page does not authorize running.

## Output

All on stdout.

| Line | Content |
| --- | --- |
| `stress_clock` | `qpc_hz` for converting ticks |
| `stress_gpu` | one line per hardware DXGI adapter queried, or `unavailable` |
| `stress_csv,iter,pipeline_ticks,pipeline_ms,cycle_ticks,cycle_ms,private_bytes,cache_bytes,gpu_local_bytes,gpu_nonlocal_bytes,validation_errors` | one row per cycle; raw ticks are the evidence, ms are derived; GPU columns are `-1` when unavailable |
| `stress_summary pipeline` / `cycle` | `first_ms`, `repeat_median_ms`, `repeat_min_ms`, `repeat_max_ms`, `repeats` (cycles 2..N) |
| `stress_summary private_mib` | first, min, max, final |
| `stress_summary gpu_local_mib` | first, min, max, final |
| `stress_summary pipeline_cache_bytes` | first and final cache size |
| `PASS: stress N exact replays` | all N comparisons exact, no validation errors |

`cycle` time includes teardown of the cycle's resources (scope exit), which is the retirement cost, but not the post-cycle `waitIdle` or the sampling.

## What it does and does not show

- Monotonic QPC timings, not wall-clock. Pipeline numbers are for this one pipeline with a cache; they say nothing about game frame time.
- Private bytes are sampled after retirement, so transient peaks are not captured. Short runs cannot exclude slow leaks; a trend over a large N (for example several hundred) is the only thing that can, and even that is one workload on one GPU and driver.
- The DXGI numbers are process-wide video memory summed over every hardware adapter. `device.h` exposes no physical device or LUID, so they are **not matched to the Vulkan device**; on a single-GPU machine they are the process's usage on that GPU. Whether DXGI accounts all Vulkan allocations of the process is unverified here. `VK_EXT_memory_budget` was not used because enabling it needs a device extension change in `device.h`.
- Exactness is the existing comparison (all colour, packed depth/stencil outputs, zero mismatched bytes), repeated every cycle against the same reference. It proves repeatability of the replay under repeated creation and destruction, not parity beyond the existing gate.
- Validation and synchronization validation stay enabled, which slows every cycle and inflates absolute timings relative to an unvalidated run.

## Build

`lifetime.h` links `psapi.lib` and `dxgi.lib` with `#pragma comment(lib, ...)`, so `CMakeLists.txt` is unchanged. This assumes MSVC or clang-cl; unverified until built.
