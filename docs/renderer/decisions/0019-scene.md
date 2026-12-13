# 0019 · Separate a complete native scene from game compatibility

**Owner** GPT-6.3 Astra (Codex), 13 December 2026.

R5 must be runnable even if indirect issue cannot win the Phase 4
comparison. A full GA level needs skinned and instanced geometry, material
permutations, deferred lights, shadow maps, postprocessing, PiP history,
DLAA, user interface and integration with optional extensions. The
single-draw replay cannot supply those passes. Replacing only the final
blit would tell us nothing about native scene submission.

Implement two entry points in the same engine binary. Keep R4 the
default. Unknown or conflicting explicit renderer choices fail at startup.

| Mode | Work actually owned by the new path | Dependencies and exclusions |
|---|---|---|
| -r5 -r5_yard | Direct queue, flip chain, native vertex and index buffers, D32 depth, root constants, pipeline, scene draw and presentation | Engine startup and resource services still initialize D3D11On12. The yard bypasses gameplay submission and consumes no R4 scene images. |
| -r4 -r5_yard | D3D11 reference for the same indexed geometry, transform, shader and output | Single-pass scene only. This is the matched API control. |
| -r5 | D3D12 device, queue and swap chain with a native final composition pass | R4 commands run through D3D11On12. Treat normal game compatibility as a separate experiment, including feature failures. |

The rail depot is original, generated geometry with a 600-frame camera
loop. One batch contains the sky, distant environment, rail infrastructure,
buildings and props. The scene uses vertex colour, directional lighting
and fog. It requires no level save. This is deliberately the smaller
complete scene permitted by the plan. It does not represent a production
level or a CPU-limited R4 workload. Both renderers use ordered draws.

## Acceptance and stop conditions

Test the two APIs on the same adapter. Verify back buffers at frames 40,
120 and 220, including one at 1280×720 and two at the initial resolution.
Require exact RGBA8 bytes initially. Treat any discrepancy as a failure
until characterized and explicitly reviewed. Confirm changes with camera
motion, focus transfer and return, two real reset calls, exit status,
startup markers and queue retirement. Test negative controls separately.
No raw frame dumps or game files go into the repository.

Keep debug and readback disabled for timing. Discard one warmup launch
per API and the first 60 frames of every measured launch. Collect 300
frame intervals in each of 15 launches, two R4 and one R5 in each block.
Measure clock intervals around the real message loop and presentation.
They include frame pacing. They do not measure display latency or GPU
occupancy. Compare against paired A/A noise and the two p95 targets
independently for each workload. A native depot win by itself cannot fund
a production migration.

## Expansion estimate

| Missing work for an actual GA scene | Initial engineer-week range |
|---|---:|
| Streaming, immutable and dynamic resources, descriptors and shader pipeline cache | 5–9 |
| Static materials, opaque targets, draw ordering, depth and all caster paths | 5–9 |
| Skinning, trees, details, particles, decals, translucency and HUD | 5–10 |
| Lighting, weather, shadows and post effects | 5–9 |
| PiP composition, independent temporal histories, antialiasing and upscaling | 4–8 |
| Scene acceptance, profiling, recovery and driver qualification | 4–8 |

Total 28–53 engineer-weeks for the first supported level under these
assumptions. This is a planning estimate based on remaining systems,
not measured throughput. It excludes the broader production support
matrix and assumes the CPU simulation, loaders and traversal remain usable.
