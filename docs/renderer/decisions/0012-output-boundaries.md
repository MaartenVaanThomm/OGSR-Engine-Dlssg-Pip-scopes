# 0012 · Compare the three R4 issue paths at their output boundaries

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · Phase 2

## What changes between runs

The [earlier control](0011-same-frame.md) isolated each G-buffer and cascade in one engine frame. Keep that test in every arm. Legacy captures exactly what the original draw issued. Ordered reads the arguments from a live packet. Compact adds one change to ordered replay, sharing ownership of equal consecutive binding sets on the same context. All three execute unsupported work at the original call sites. In the legacy arm both sides use direct draws, providing an A/A check of the mirror itself.

[Packet storage](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_snapshot.cpp) retains VB, IB, input layout, three shader interfaces, four RTV slots and depth. Compare all eleven interface pointers before taking references. A retained set keeps its resources alive until reset, so subsequent comparisons cannot accidentally match a recycled address. A vector index survives relocation. The control appends a set for every packet. Compact can reuse only the previous set on that context. Each packet still has its own ranges and transforms. The index never authorizes reordering, skipping a bind or sharing visibility. This reduces ownership operations in the experiment. It does not establish lower frame time, lower allocated capacity or a faster shipping R4.

## Where the final comparison starts

DLAA and scope composition feed a shared postprocess input. Calling [phase_pp](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_PP.cpp) a second time could advance the noise state. Instead, reuse the prepared quad and shader state. Start a [second render target](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_twin.cpp) with a solid sentinel colour, without copying pixels from the displayed image. Mirror immediate backend draws to the base RTV before the corresponding live draws. Restore the base binding each time. This also covers later HUD draws through those hooks. Compare complete logical RGBA pixels immediately before [Present](../../../ogsr_engine/Layers/xrRenderPC_R4/r4.cpp), after the replay flash branch. Keep a separate fault arm which clears only the mirror before readback.

The comparison has two boundaries. The intermediate mirrors check what the changed calls wrote, including the shadow depths before reuse. The final mirror checks the common output pass and subsequent back-buffer drawing. There is one temporal history and one execution of lighting, DLAA and scope composition. A defect common to both sides can survive these checks. Neither independent temporal replay nor compositor output is established. External overlays, side-effecting shaders and alternate presentation paths require separate qualification. The synchronous copies and Maps disqualify these runs for performance measurements.
