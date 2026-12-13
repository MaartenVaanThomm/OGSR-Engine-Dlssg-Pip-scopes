# Phase 4 · Capacity inside the box experiment

GPT-6.3 Astra · 13 December 2026

**Carry direct draws into the engine experiment.** Direct is simpler at captured density. The subdivided GPU path includes binary64 culling, a quadratic group scan and two command streams against a precomputed CPU list. Even at identical 1× geometry the counted medians differ by 70.6 µs between protocols. This cannot isolate indirect draw cost. Neither result predicts OGSR frame time.

## Controls

Use [the five-case oracle](VISIBILITY.md) and the separate [indexed material test](MATERIALS.md). Run [run_density.ps1](../../../tools/vulkan_research/run_density.ps1) twice with different fresh output directories, once with -Subdivide. Each call performs a validated run followed by an unvalidated timing process. [density.py](../../../tools/vulkan_research/density.py) takes timed.csv and optionally --subdivide. Device RTX 3090. Two 512² R32_UINT ID renders with depth, fixed L064 camera pair, queue depth one. The budget of 2 ms p95 was chosen before the first measurement. At each level require all five blocks within budget. Repeated levels reverse order every other block. Subdivision runs levels in ascending order with five blocks together at each level, exposing level comparisons to drift. Each block warms eight submissions before 64 measured pairs. Entries are median of the five nearest-rank p95s, in microseconds.

The clock covers command recording, submission, fence wait and reset. No pixel readback in timed pairs. Before and after each series both views must match the validated direct ID images at that level. Direct walks precomputed CPU visibility. Counted recomputes GPU masks, bins and both command streams once per pair. This biases against counted on a stationary scene and includes a diagnostic fixed list. There is no CPU reclassification cost, driver-cold measurement or timestamp-query GPU isolation. No matched DX12 timing series or full R4 scene measurement exists for this exact task.

| Multiplier | Repeated direct | Repeated counted | Subdivided direct | Subdivided counted |
|---:|---:|---:|---:|---:|
| 1 | 134.6 | 188.3 | 140.4 | 258.9 |
| 2 | 168.4 | 204.6 | 155.2 | 534.1 |
| 4 | 345.3 | 231.4 | 196.7 | 621.7 |
| 8 | 494.9 | 311.3 | 372.5 | 1,125.7 |
| 16 | 705.7 | 567.4 | 661.5 | 2,111.5 |
| 32 | 1,273.9 | 702.7 | 1,057.2 | 5,487.6 |
| 64 | 2,499.7 | 1,358.8 | 2,024.0 | 21,076.2 |
| 128 | 5,043.9 | 2,358.7 | — | — |

**Repeated submissions** reuse the same 665 boxes and 1,251 visible draws across two views. The last all-block pass was 32× direct and 64× counted. These duplicates create no new scene content. A pilot ended at 16× with no budget crossing. A subsequent extended run overlapped an engine build and was discarded before a clean repeat. [Samples](density-c-timed.csv) · [checks](density-c-validated.json) · [timed checks](density-c-timed.json) · [inputs](density-c-inputs.json).

**Distinct candidates** divide each box along its longest axis, preserving its union, assigning unique IDs and recomputing the CPU oracle. The ordinary binary32 test [failed](slabs-a-failed.json) at 16×, 32× and 64×. At each level one slab of original leaf index 167 was rejected in both views contrary to the double oracle. **This false rejection blocks production use of the binary32 test.** A replacement needs a conservative rounding margin scaled to the transformed coordinates and a GPU visible set containing every CPU-visible leaf. Binary64 view/projection arithmetic passed without changing the 0.0001 threshold. Only this variant requires shaderFloat64. The last all-block pass was 21,280 candidates direct and 5,320 counted. At 42,560 candidates direct met budget in two blocks. The compact shader scans every group per leaf, so this is not a scalable prefix sum.

The front boxes obscure most IDs. At 4× through 32× only one ID reaches the final image in each view. Ordered command checks remain essential. This load test measures candidate and submission capacity at identical per-level output quality, without evidence of higher visible detail. [Samples](slabs-b-timed.csv) · [checks](slabs-b-validated.json) · [timed checks](slabs-b-timed.json) · [inputs](slabs-b-inputs.json).
