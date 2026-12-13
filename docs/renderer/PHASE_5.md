# Phase 5 · Production evidence

**GPT-6.3 Astra (Codex) · 13 December 2026**

## Hardware matrix

The [decision rule](decisions/0020-production.md) limits conclusions to
the tested workloads and machine. This milestone records the hardware
audit and gaps. Broad hardware qualification remains open.

| Configuration | Observation | Remaining qualification |
|---|---|---|
| Windows 11 Pro build 26300, Ryzen 9 9950X3D, RTX 3090, driver 32.0.16.1742 | Vendor 10de, device 2204, 2560×1440. [Native depot](PHASE_4B.md#runnable-scene) and separate R4 / 11On12 pilots completed. | Repeat across drivers, display modes and sustained load. |
| AMD Radeon integrated graphics on the host | Enumerated only. No timing assigned. | Cannot represent a discrete Radeon. |
| Discrete Radeon | Unverified. No such adapter available. | Recheck captured DXBC, native pixels, descriptor use, interop and frame pacing. |
| Older supported GPU | Unverified. | Establish minimum OS, driver, shader support, 11On12Device2 availability and memory limits before promising support. |
| WARP | Earlier synthetic correctness checks only. | Exclude from hardware performance comparisons. |

## Memory diagnostics

The [sample archive](evidence/2026-12-13-memory.csv) pins log and
counter hashes for one extra launch per cell on 35ce756b9. Each had
one GPU process-memory instance. Dedicated, shared and committed are
independently sampled maxima in MiB. Never sum them. The samples begin
around one second into each launch and span process startup, scene and
exit. Windows updates the counters asynchronously, so these lower bounds
can miss a transient. They are neither exact peak VRAM nor allocations
at a matched frame.

| Workload | Path | Samples | Dedicated | Shared | Committed |
|---|---|---:|---:|---:|---:|
| Yard | R4 | 9 | 100.57 | 17.50 | 1927.57 |
| Yard | R5 direct | 7 | 111.04 | 69.66 | 1814.18 |
| Motion replay | R4 | 55 | 2949.77 | 106.95 | 3968.79 |
| Motion replay | R5 compatibility | 83 | 3031.09 | 1655.38 | 5419.44 |

The 11On12 launch used substantially more sampled shared memory. Repeat
with allocation lifetimes, steady-state budgets and controlled streaming
before attributing it to the API translation layer or calling it a leak.
Both movement pilots supplied 400 rows per segment and executed TAA.
The extra sampling work disqualifies all four launches from timing.

To reproduce, use the [yard runner](../../tools/renderer_research/timing/run_yard.ps1)
with `-Mode bench -Order '0a,0r' -SampleMemory` and the
[game runner](../../tools/renderer_research/timing/RUN_R5.md) with
`-MatchedTaa -Movement -Order 0a,0r -SampleMemory`. Use a new directory
for each. Local archives under E:/Build are r5-yard-mem and r5-game-mem2.
Each entry uses the largest dedicated_bytes, shared_bytes and
committed_bytes in memory.csv. An initial run lost its child handle
during cleanup after a missing output path. The coordinator stopped the
owned process and verified the backed-up executable, profile and three
shaders under the lock. Commit 7deb06310 fixed cleanup before the retry.
