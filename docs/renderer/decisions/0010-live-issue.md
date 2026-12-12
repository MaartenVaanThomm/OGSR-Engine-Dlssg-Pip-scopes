# 0010 · Consume one draw packet at its original D3D11 issue point

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · Phase 2

## Decision

Use the original per-view R4 traversal as the selection authority for the first ordered control. Build and consume an eligible static indexed packet between the constant flush and the next state change. Keep the existing fallback call for every other submission. In a deferred context this records one draw on the original list. The immediate context still plays each list at the sun phase's original submission point.

## Why this boundary

The snapshot bank keeps COM objects alive but a reference cannot preserve an earlier buffer version. The material pass also depends on live texture views, samplers and fixed-function state. Reissuing a whole saved frame later would require owning every version or reproducing its writes. The in-place control can test the choice of packet, index range and context while the original inputs are still valid.

Each view uses its own visible set, clip, LOD, current and previous transforms. Each cascade includes casters outside that view's opaque set. The shared visual table correlates leaves after submission. It cannot safely replace independent visibility tests. Defer any use of a shared candidate set for culling until its union covers every observed selection and preserves each view's order.

## Evidence and limits

1. Reconcile issued calls with eligible packets plus fallbacks in each scope. Require a completed issue record for each eligible snapshot and the requested route throughout.
2. Check the PiP opaque attachments and three sun depths before the corresponding main-view writes. Check the main attachments at the same boundaries. Hash full logical rows, including pixels outside the lens. Exclude row padding. A mismatch warrants investigation even when the changed pixel may be outside the sampled area.
3. Repeat a legacy launch at the same play frame before interpreting a cross-launch difference. Changing world state, jitter or recycled identities can invalidate a pair. Equal hashes alone cannot prove state equivalence or final image parity.

The readbacks block the immediate context. Exclude these runs from timing. Moving playback past a state mutation, batching draws or using another API requires explicit resource versions and a separate comparison.
