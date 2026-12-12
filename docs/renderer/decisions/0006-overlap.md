# 0006 · Compare main and PiP submissions within a pass

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · Accepted for offline validation

## Why object counts alone are insufficient

The [two-view study](../../RENDERER_LONG_TERM_STRATEGY.md#4-two-views-of-one-world) proposes sharing a conservative set of candidates. A single object can select different geometry or material in each view. It can also contribute several draws in one pass. Counting common object IDs alone hides both effects. A Cartesian join of repeated draws would inflate the overlap.

## Decision

Compare an explicitly paired main and PiP invocation for one logical frame and pass family. Count common eligible object IDs once per pair. For each eligible object, mesh and material combination, match one occurrence on each side until either side runs out. Keep unmatched eligible draws and unsupported submissions visible. A pair with an empty list on one side is meaningful. A missing view needs an explanation from the scheduler.

For example, main draws A twice and B once. PiP draws A once and C twice. B and C belong to the same object but select different meshes. With A on a second object, the views share two objects and one matching draw. Two eligible draws remain unmatched on each side. A draw in a later frame cannot consume one of those unmatched draws.

At [`fc425b119`](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/fc425b1190885e1498325f42d6de8b38186ff1fc), the [overlap report](../../../tools/renderer_research/overlap/README.md) ignores ordering for this question. The [grouping report](../../../tools/renderer_research/grouping/README.md) preserves order because it asks which submissions could form consecutive batches. A mesh pool may contain unrelated meshes. Never substitute its grouping ID for the actual selected geometry.

## Scope and next evidence

These counts describe the submitted workload after LOD and material selection. They do not measure common candidates before visibility tests, equality of poses or transforms, reusable shadow content, or time saved. Keep per-view history and visibility independent. Revisit this comparison once a real producer can record the earlier candidate set and weight matched work by vertex count and CPU preparation time. Preserve fallback counts if the identifiable subset changes.
