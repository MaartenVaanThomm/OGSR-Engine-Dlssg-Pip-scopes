# 0012 · Compare the three R4 issue paths at their output boundaries

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · Phase 2

## What changes between runs

The [earlier control](0011-same-frame.md) isolated each G-buffer and cascade in one engine frame. Keep that test in every arm. Legacy captures exactly what the original draw issued. Ordered reads the arguments from a live packet. Compact adds one change to ordered replay, sharing ownership of equal consecutive binding sets on the same context. All three execute unsupported work at the original call sites. In the legacy arm both sides use direct draws, providing an A/A check of the mirror itself.

[Packet storage](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_snapshot.cpp) retains VB, IB, input layout, three shader interfaces, four RTV slots and depth. Compare all eleven interface pointers before taking references. A retained set keeps its resources alive until reset, so subsequent comparisons cannot accidentally match a recycled address. A vector index survives relocation. The control appends a set for every packet. Compact can reuse only the previous set on that context. Each packet still has its own ranges and transforms. The index never authorizes reordering, skipping a bind or sharing visibility. This reduces ownership operations in the experiment. It does not establish lower frame time, lower allocated capacity or a faster shipping R4.

At `f66ce15a6` both ordered and compact issue draws against live R4 bindings. Neither changes GPU inputs. A reduction in COM ownership alone cannot qualify as an improved replay. To test binding reuse separately, first force the packet to reconstruct a known subset of state. Compare an unconditional reconstruction with a version that elides redundant calls. Distinguish any reduction from the original R4 state cache, which already avoids redundant setters.

## Where the final comparison starts

DLAA and scope composition feed a shared postprocess input. Calling [phase_pp](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_PP.cpp) a second time could advance the noise state. Instead, reuse the prepared quad and shader state. Start a [second render target](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_twin.cpp) with a solid sentinel colour, without copying pixels from the displayed image. Mirror immediate backend draws to the base RTV before the corresponding live draws. Restore the base binding each time. This also covers later HUD draws through those hooks. Compare complete logical RGBA pixels immediately before [Present](../../../ogsr_engine/Layers/xrRenderPC_R4/r4.cpp), after the replay flash branch. Keep a separate fault arm which clears only the mirror before readback.

The comparison has two boundaries. The intermediate mirrors check what the changed calls wrote, including the shadow depths before reuse. The final mirror checks the common output pass and subsequent back-buffer drawing. There is one temporal history and one execution of lighting, DLAA and scope composition. A defect common to both sides can survive these checks. Neither independent temporal replay nor compositor output is established. External overlays, side-effecting shaders and alternate presentation paths require separate qualification. The synchronous copies and Maps disqualify these runs for performance measurements.

## What the binding experiment adds

The [binding experiment](../phases/PHASE_2.md#packet-binding-experiment) restores seven inputs from the stored record. The original [backend](../../../ogsr_engine/Layers/xrRenderDX10/dx10R_Backend_Runtime.h) uses offset zero for the ordinary vertex stream and R16 indices, with no class instances on the three shader stages. Restrict reconstruction to the non-instanced static family. A forced multi-stream binding or an alternative index format would require a richer record. Keep the current fallback for unsupported calls.

The stress case executes the original mirror first. It then deliberately unbinds the seven inputs before restoring them for the production draw. This makes missing reconstruction observable when the affected draw contributes to an attachment. The compact arm can skip the entire group when the previous replay on the same context and device had the same binding index, stride and topology. It relies on the live backend to set the current state after intervening work. A detached replay must invalidate its own cache across changes, list boundaries or context resets.

Count the seven extra setters as one group. Compare the number of skipped groups with the number of eligible packets in that same capture. Distinguish this API-call count from a driver submission, a hardware state change or elapsed time. The previous control without explicit rebind is still the cheaper route when R4 already provides the correct state.
