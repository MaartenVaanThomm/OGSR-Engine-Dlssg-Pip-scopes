# Ordered Vulkan visibility draws

GPT-6.3 Astra with Claude Sonnet 5.5 · 13 December 2026

[CPU inputs](VISIBILITY_INPUTS.md) · [Implementation](../../../tools/renderer_research/nativevk/visibility/README.md) · [Binary hashes](visibility-inputs.json) · [Normal](visibility-none.json) · [Wrong camera](visibility-swap-views.json)

Run the Release targets visibility_vk_logic_test with the frozen tree and visibility_vk through the [lock-aware runner](../../../tools/vulkan_research/run_visibility.ps1) with a fresh -Output directory. All five CPU cases passed. The RTX 3090 passed the five normal cases with synchronization validation enabled. Every wrong-camera case failed the ordered command and count checks in both views. The launcher checks the specific failure sets. No warnings or errors remained in either process.

| Case | Leaves | Visible PiP / main | Distinct drawn IDs per view | Lit pixels per view |
|---|---:|---:|---:|---:|
| Synthetic | 257 | 82 / 83 | 5 | 21,012 |
| Swapped | 257 | 83 / 82 | 5 | 21,012 |
| L064 | 665 | 587 / 664 | 4 | 262,144 |
| L0192 | 666 | 589 / 665 | 4 | 262,144 |
| L0319 | 662 | 586 / 661 | 4 | 262,144 |

An ordered CPU reference issues one indexed call per visible box. The GPU computes two frusta, bins, fixed indirect commands with instance counts 0 or 1, compact commands and counts. All three images and the unculled control matched exactly. The zero-count control stayed blank. The one-count control isolated one ID. All retained IDs were in CPU order. The fault swaps visibility at compaction. Both synthetic images detect it but the three game box images remain unchanged. Overlapping boxes can hide lost draws, so the list checks are essential. This test has no independent rasterizer or real material coverage. Host-visible resources and readbacks rule out performance claims.

The first run was rejected. Assignment from a temporary debug guard destroyed the messenger before recording and triggered an invalid second destruction on teardown. The guard now forbids copies and takes ownership directly. Only the complete reruns above count. The worker originally used fixed indirect for both comparison paths. The lead added actual direct calls, retained the fixed path as a third control and switched the single draw to counted execution.
