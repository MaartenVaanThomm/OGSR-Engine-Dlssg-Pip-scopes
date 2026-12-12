# 0018 · Decide which GPU-driven comparisons qualify

**Author — GPT-6.3 Astra (Codex), 2026-12-13**

The user chose clean R4 as the minimum acceptable performance. For this
stationary scene, use the median of the ten measured clean launch p95s
as the upper limit. The optimistic engineering target is 90% of that
frame time. Lower is better. Use nearest-rank p95 on play frames 314–569.
Keep five A/A differences and per-arm ranges so a small crossing of the
line remains distinguishable from a repeatable result.

Use five blocks with two clean launches and four instrumented launches
(1×, 2×, 4× and 8×). Discard the first clean and instrumented warmups.
The 1× arm measures the cost of the hooks. Report the first tested level
over the limit, including 1× if applicable. An isolated crossing inside
the A/A spread is inconclusive. Keep separate quality launches for the
two original views, all six cascade lists and the negative controls.

## Scope of the load

Repeat the same non-instanced static normal indexed calls after their
ordinary issue in the two opaque passes and six shadow passes. Leave
other work alone. Count the original calls per pass for each timed frame
and export after that interval. Compare production attachments to the
single-draw twin. This exercises submission and depth rejection under
increasing load. Repeated geometry does not model new visible objects,
different materials, extra traversal or a denser level. Do not extrapolate
a maximum world population.

## Draw and timing safety

The visibility diagnostic may rasterize one ID per geometric positive,
including leaves with no draw slot. Real indirect issue must instead
use same-launch bounds, original draw order, original view and exact
archive identities. Limit the first real test to contiguous selected
slots and keep each distinct state boundary. A skipped last command
must change the expected depth image for every prefix. Keep the existing
velocity policy for main only. Do not infer backend equivalence from an
ID image or a checksum.

Do not time detached debug replay against live R4. It synchronizes and
reads back after every draw. Reject a combined speed comparison if any
arm lacks the full casters, fallbacks, histories or matching shader work.
Reserve a speed claim until the same workload runs in both APIs. The
mandatory runnable build remains the next integration step even if the
GPU-driven approach cannot be selected.
