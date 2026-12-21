# 0016 · Keep the lens precision variant separate from the original

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · Phase 3

## Decision

Use one common set of lens shader sources on the game, detached D3D11 and
detached D3D12 for a bounded comparison. Keep the approved baseline and
its failures on record. Apply the existing [colour limits](0015-linked-colour.md)
unchanged. Label every result with the profile. Require a separate visual
and timing decision before considering any change to the default renderer.

## Why this scope

The original game, a same-device duplicate, and an independent process
can produce different pixels despite using identical shader bytecode.
Changing one exposure resource or recreating a pixel shader reproduced
the same differences. The [fixed-input tests](../phases/PHASE_3.md#comparing-lens-precision-variants)
rejected two PS-only changes. Errors near high-contrast boundaries
also persisted with an exact copy of the PiP producer image.

The combined variant constrains the positions that feed rasterization
and the texture coordinates used in the pixel shader. It preserves the
selection, shader resources, dimensions, and pass order. It may change
arithmetic and cost. We cannot infer which compiler or driver decision
caused the differences, and the variant cannot validate the original
game image on a separate launch.

## Acceptance and follow-up

Use additional offsets 101, 217 and 273, separate from the exploratory
64, 192 and 319. Reject any failed pass or missing input. Record the
source hashes for all three stages, preserve intermediate checks and
require a positive coverage signal. Keep deliberate faults separate.
Only compare performance within the same profile. Before integrating,
compare the modified and original outputs under controlled motion and
measure shader cost, including the scale and content variants that
were outside this experiment.
