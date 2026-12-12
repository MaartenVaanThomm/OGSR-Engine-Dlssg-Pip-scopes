# 0002 · Make target and fallback mistakes visible

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · Accepted for standalone research

**Problem.** Both APIs could pass with one colour texture, invented skip lists or stale matrices. An opaque draw followed by an equal-depth skipped draw hides unintended execution under LESS. Comparing the APIs alone also misses shared defects.

**Choice.** Freeze attachment names and roles in v1. Share ID and depth only where each pass clears them. Preserve main colour across PiP and read it again afterwards. Make the skipped quad blue with ID 99 at depth 0.125 so it wins against 0.25 if executed. Record visits and skips at submission. Check previous transforms by prior frame, pass kind and draw identity on the CPU. Keep [expected pixels](../../../tools/renderer_research/validation/README.md) independent of input.

**Alternatives and cost.** Immediate snapshots alone cannot prove retention. Generating expected output from decoded draw data would let input corruption redefine success. A fixed oracle and repeated readback add maintenance and stalls. The profile only supports one draw per material per pass. These checks do not prove temporal shader behaviour.

**Evidence and review trigger.** The [review](../../DX12_CHECKPOINT.md#reviewed-synthetic-replay-at-ed0bb7bf3) led to `ea793d2a2`, `02c8dfbf1` and `ed0bb7bf3`. Fault tests in `53da5996a` and `ddcbfaa53` require specific failures for [D3D11](../../../tools/renderer_research/reference11/assert_fault.cmake) and [D3D12](../../../tools/renderer_research/native12/replay_fault_test.cmake). Revisit with stable capture IDs, actual pass lifetimes and independent reference attachments before admitting real scenes.
