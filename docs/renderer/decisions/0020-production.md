# 0020 · Separate direct rendering, compatibility and shader cost

**GPT-6.3 Astra (Codex) · 13 December 2026**

## Question

Can the yard result support a production investment? Independently,
what happens when the same engine drives R4 commands through 11On12?
The native yard and full game exercise different command streams.
Do not subtract one measurement from the other or add them together.
[0019](0019-scene.md) fixes the yard comparison.

## Gameplay design fixed before measurement

Use one executable on the same adapter. Disable frame generation,
frame limiting and video recording. Apply TAA to all gameplay arms.
The DLAA compatibility pilot failed initialization. R5 uses the
same shader overlay as both R4 controls. A separate R4 arm uses
the installed stock reticle. The archive contains the hashes of all
three VS, GS and PS files per variant. Source staging cannot prove
which cached permutation the driver executed.

For each script launch warmups S, A and R, then five four-run blocks
SABR, RBAS, BSRA, RASB, ARBS. A and B repeat R4. R uses R5. S uses
R4 without the precision overlay. Compare each R and S with that block's
mean of A and B. B minus A estimates repeat variation. The order varies
but cannot remove all time, clock and position effects. The stock arm
is a sensitivity check. Its differences include compilation and cache
effects. Never combine diagnostics with the clean runs.

For the stationary series keep the existing 256 played frames 314–569.
For movement keep all 400 counted frames per segment to retain both
sides of the zoom transition. Report real elapsed frame times, nearest
rank percentiles, median and range across launches. Treat the block as
the replicate. Input actions can match while camera poses diverge.
The same-save movement cases do not establish dense traversal, a
portal-heavy interior or a high-draw workload. A missing representative
case stays unverified.

## Decision rule

For each workload the p95 ceiling is the median of ten warmed R4 A/B
launch p95s. The stretch goal is 90% of that ceiling. Describe the R5
median against both and inspect each paired result. Use the maximum
absolute B minus A difference as a conservative descriptive noise
reference. A crossing alone does not demonstrate a robust effect.

The [production gate](../../DX12_RESEARCH_PLAN.md#5-decide-whether-to-fund-production)
still needs two equivalent CPU-limited whole-frame wins of at least
5% beyond variation and no material tail or latency regression, or a
separate verified capacity or feature case. The one-batch depot cannot
supply those workloads. The compatibility arm cannot establish native
whole-game performance. If the evidence is insufficient, defer funding
and state exactly what would change the decision.

## Outcome

The [independent review](../phases/PHASE_5.md#independent-review) supports
[deferral](../phases/PHASE_5.md#production-decision). Keep the native yard
as a regression test. The compatibility measurements do not establish
a native gameplay speed or capacity case. See the [production estimate](../phases/PRODUCTION_ESTIMATE.md)
and [retrospective](../phases/RETROSPECTIVE.md) before reopening.
