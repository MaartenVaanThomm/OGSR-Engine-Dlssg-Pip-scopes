# 0005 · Reconcile GPU intervals within each view

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · Accepted for offline validation

## Problem and evidence

A missing lights marker shifts all later matches if we join lists by index. The [historical audit](../phases/PHASE_1A.md) found 236 such views. Matching by strict inequalities would also lose real intervals. Across eight exports, lights ended at exactly the start of combine in 146,249 of 147,342 complete main views and 64,454 of 64,883 PiP views. The exported clock can give adjacent events the same timestamp.

## Decision

Use an independent list of expected views and ordered spans. Match observations by logical frame, view and invocation. A future exporter must get its expected view list from scheduling, before query collection. Building that list from successful readbacks would hide a dropped final view. Keep the span layout fixed for a given experiment. Represent conditional work explicitly so the reader can distinguish a disabled pass from a failed query.

Keep the arithmetic in ticks within a valid clock domain. Model spans as half-open intervals. Adjacent children may touch, and a child may share either endpoint with its parent. At each level subtract only the immediate children from the parent. For example, a 100-tick Render with 60 ticks of named passes and a 30-tick gap has 10 ticks outside those intervals. If 18 ticks of the gap have labels, 12 ticks inside the gap remain unresolved. The total unresolved time across those two levels is 22 ticks. Summing the gap and its children would account for 108 ticks in a 100-tick view.

## Limits and reconsideration

At [`5167622aa`](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/5167622aaf4749aebbd57b6a03117225eb09197a), the [validator](../../../tools/renderer_research/timing/README.md) checks the supplied records. It cannot prove the producer issued every marker or supplied honest clock metadata. Validate the real producer against independent submission counts and keep the original G-buffer end and lights start as the gap endpoints. CPU waits and recording tasks have their own timelines. Folding them into this sum could turn concurrency into a fictitious cost.

A tree is appropriate for the single ordered GPU timeline in this experiment. Revisit the representation before measuring overlapping queues or intervals that cross clock domains. Keep overlaps visible in separate timelines and establish synchronization edges before attempting a critical path calculation.
