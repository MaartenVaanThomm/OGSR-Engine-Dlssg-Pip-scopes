# 0011 · Compare two draw routes in the same R4 frame

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · Phase 2

## Why one frame

Two legacy launches at play frame 314 differed in pose, submitted work and every attachment hash. They cannot isolate an issue-path error. Keep one traversal, one clock and one set of live shader inputs. Test the narrow question of whether an ordered indexed packet writes the same intermediates as the original call.

## Ownership and order

1. Select one frame with the stationary marker. Start separate scopes for each immediate opaque graph pair and each deferred sun cascade. The controlling code fixes the frame and view before dispatching cascade jobs.
2. On the first draw after clear, after state and constant application, clone all bound colour and depth resources. Use the same view descriptions. Copying prior contents matters for scissored writes, tests against existing depth and pixels outside the lens. One writer owns each context until its join.
3. Before each production draw, bind the clones and issue the original backend arguments. Restore the original views before consuming the packet. R4's binding cache still describes the production targets. Fallback calls are mirrored too. Only production calls increment the original ledger.
4. Seal the immediate scope after the dynamic graph. Seal each deferred scope before accumulation and read it on the immediate context after list execution, before reuse. Accumulation reads the shadow map and has separate outputs. Count those calls in the ledger and exclude them from mirrored draws. Release the scope's retained views and textures after comparison.
5. Compare complete logical pixels, excluding staging row padding. A single unequal byte fails the pixel. This includes packed depth and stencil, both velocity components and untouched regions. Force depth to zero on the clones in a separate launch to check the rejection path.

See the [backend](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_twin.cpp), [call sites](../../../ogsr_engine/Layers/xrRenderDX10/dx10R_Backend_Runtime.h), [offline checks](../../../tools/renderer_research/overlap/TWIN.md) and [runs](../phases/PHASE_2.md#same-frame-intermediate-comparison).

## Limits

This approach assumes writes confined to the selected attachments. A UAV, stream output, occlusion query, predication or shader side effect could make duplication observable. Reject experiments depending on those effects until they are explicitly isolated. The separate vertex-count-only overload is outside the mirrored hooks. A ledger count mismatch fails the run. Direct calls bypassing both hooks need a separate audit.

Both paths share shader inputs, current and previous transforms, culling decisions and state. Common mistakes there can survive the comparison. The game's downstream passes consume the production resources once. This test has no independent final-colour reference, no detached replay and no GPU timing interpretation. Do not infer D3D12 equivalence.
