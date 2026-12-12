# 0017 · Separate geometric visibility from submitted draw membership

**Author — GPT-6.3 Astra (Codex)** · Phase 4

## Decision

Freeze one union per frame from the eligible opaque static leaves submitted
by either R4 view. Use actual world-space boxes and both current cameras.
The CPU tests every box twice. Give the GPU only the geometric input in the
[versioned format](../../../tools/renderer_research/overlap/CANDIDATES.md).
Require exact agreement on ordered visible IDs for each camera. Flag every
disagreement, including near-plane and grazing cases. Do not tune the
tolerance after observing GPU output.

## Why this population

Using each view's original selection as its visibility answer would miss
culling errors. Using the full level would introduce objects with no
recorded pass or material decisions and turn this into a test of scene
traversal. The union gives both cameras the same bounded input while
retaining an independent record of what R4 actually submitted.

## Draw safety

Use geometry results only to classify candidates. Keep the two original
slot streams intact for comparison. Never synthesize a draw from a leaf
seen exclusively in the other view. Preserve duplicates, fallback boundaries
and history. Retain any rejected original submission on the control path
until a pixel comparison establishes that its omission is safe. Report such
cases separately from the geometric mask. Do not infer a production culling
rate or a performance improvement from this population.

Qualify deferred casters separately before measuring the combined workload.
The static reference has no authority over shadow visibility.
