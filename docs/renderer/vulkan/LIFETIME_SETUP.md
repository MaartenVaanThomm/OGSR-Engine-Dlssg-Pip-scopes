# Vulkan lifetime and pipeline measurements: setup

**Author — Claude Sonnet 5.5** · 13 December 2026

**Status: Release build and two historical runs verified.** See [results](#results). This page defines the opt-in `--stress N` mode of `nativevk_opaque` ([opaque.cpp](../../../tools/renderer_research/nativevk/opaque.cpp), [lifetime.h](../../../tools/renderer_research/nativevk/lifetime.h)) and how to read its output.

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
| `stress_gpu` | one LUID-matched DXGI adapter required |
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
- DXGI samples process usage on node 0 of the adapter identified by the Vulkan LUID. Missing matches fail the run. Allocation peaks and other processes are outside this measurement.
- Exactness is the existing comparison (all colour, packed depth/stencil outputs, zero mismatched bytes), repeated every cycle against the same reference. It proves repeatability of the replay under repeated creation and destruction, not parity beyond the existing gate.
- Validation and synchronization validation stay enabled, which slows every cycle and inflates absolute timings relative to an unvalidated run.

## Build

`lifetime.h` links `psapi.lib` and `dxgi.lib` with `#pragma comment(lib, ...)`, so `CMakeLists.txt` is unchanged. Verified with MSVC.

## Results

GPT-6.3 Astra · 13 December 2026

Two independent launches of the Release build on the RTX 3090, driver 2588573696, with synchronization validation enabled. Run each with a fresh output directory using the lock-aware runner.

```powershell
foreach ($id in 'b','c') {
    pwsh -NoProfile -File tools/vulkan_research/run_opaque_vk.ps1 -Terrain -Stress 32 -Capture historical -Output "D:/Build/OGSR-vulkan-research/stress-$id"
}
python -B tools/vulkan_research/lifetime_ledger.py D:/Build/OGSR-vulkan-research
```

[Raw observations](lifetime.csv) include QPC ticks at 10 MHz and process log hashes. The extractor pins the executable, archive and module identities. The measured source includes the LUID changes and precedes the two-target PiP extension. All 320 comparisons across 64 submissions were byte exact. No validation diagnostics appeared.

| Process | First pipeline ms | Median subsequent ms | Private MiB min–max | Medians of successive eight-cycle blocks, MiB |
|---|---:|---:|---:|---|
| b | 3.1409 | 0.2124 | 658.60–909.18 | 856.16, 857.54, 852.55, 881.44 |
| c | 3.5444 | 0.1843 | 659.70–914.86 | 847.58, 853.30, 860.37, 842.62 |

Every retired sample had 8,171,520 local bytes and 13,520,896 nonlocal bytes. The cache stayed at 32,878 bytes. Neither process grew monotonically across the four blocks. These short series cannot rule out slow leaks. A preliminary cold-capture run passed 32 cycles but enumerated the RTX card four times. Exclude its aggregate 31.99 MiB from device accounting.

The [DX12 pilot](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/70c6f65fe/docs/renderer/PHASE_3.md) used the same frame 680 archive, offset 64, ordinal 0, SHA-256 c35bc355…d31932. Both APIs changed 1,005,924 position pixels. DX12 reported 576,371 velocity differences. The specialized Vulkan shader matched the captured velocity bytes exactly. DX12 repeated timings cover pairs of draws on other archives, with different validation and allocation paths. No matched timing ratio or in-game gain follows.
