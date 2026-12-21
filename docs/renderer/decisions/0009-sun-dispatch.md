# 0009 · Keep asynchronous sun recording for the next control

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · Provisional R4

## Decision

Keep `r_mt_sun on` and `r_mt_sun_draw on` for the first accepted-build comparison. Test a priority-zero static opaque family with matching shadow casters across the main and PiP views after qualification. Record all three cascades separately. Begin with the existing draws in their submitted order and keep a fallback ledger for everything outside the selected family.

## Why this workload

In the counted sample, 212 of 213 eligible PiP draws had a corresponding main draw. The duplicate identities justify testing shared candidates. They do not prove that the two views select identical geometry for shadows or can share culling, bindings, transforms or history. Tag caster identity, selected geometry and material per cascade before attempting a reduction. Check independent per-view depth and visibility first.

The [sun measurements](../phases/PHASE_1A.md#sun-recording-and-playback) place the longest CPU recording job and the longest PiP GPU interval in different cascades. The render thread often reaches the PiP join before recording completes. Forcing it to start recording there also makes main pay for work that was usually complete in advance. The [paired intervention](../phases/PHASE_1A.md#draw-dispatch-and-presentation) showed that an increase in CPU time before presentation need not increase elapsed frame time by the same amount.

## What would change the decision

- Re-run the paired control on the visually accepted PiP revision. Keep output hashes and verify the actual scheduling mode. A reproducible whole-frame improvement beyond A/A variation, with matching outputs, would justify re-evaluating dispatch.
- If calibrated, process-specific queue evidence shows repeated starvation before the sun lists, test earlier dispatch or a different join order against the original. The present system-wide scheduler evidence leaves that attribution open.
- If the selected family rarely casts into the measured cascades, retain the opaque comparison and choose a separate high-coverage caster family. Never infer caster overlap from the opaque ledger alone.
- Recheck lights on the slowest frames. This stationary workload does not settle outdoor traversal, other adapters or frame generation.

This decision selects an experiment. Phase 2 integration still depends on baseline acceptance, qualification, the remaining Phase 1A checks and independent review. Phase 4B still requires a runnable R5 build.
