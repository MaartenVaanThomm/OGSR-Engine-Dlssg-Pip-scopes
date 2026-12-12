# 0001 · Keep the first draw outside R4

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · Accepted for standalone research

**Problem.** The PiP optimization baseline is moving. An engine port now would change both the workload and the API before we can measure either. The [D3D12](../../DX12_RENDERER_ASSESSMENT.md), [Vulkan](../../VULKAN_RENDERER_ASSESSMENT.md) and [long-term](../../RENDERER_LONG_TERM_STRATEGY.md) investigations leave performance unresolved.

**Choice.** Run two standalone executables against the same synthetic CPU input. Use direct D3D12 as a control and D3D11 as a reference. Keep pass readbacks synchronous and require debug validation. This permits independent work without touching the game installation. The existing game harness depends on a visible game, saves and replay logs. Its [later role](../../DX12_RESEARCH_PLAN.md#renderer-autotests) starts with stationary D3D11 A/A.

**Alternatives and cost.** A clear alone misses indexed geometry and binding errors. An early in-engine port adds presentation and content dependencies. Locking in NVRHI now would remove the direct comparison. WARP gives reproducible software coverage at the cost of hardware relevance and cross-pass overlap.

**Evidence and review trigger.** See `7163407f3`, `88eace708`, `39269bce7` and the [serial runs](../../DX12_CHECKPOINT.md). Revisit the backend after an equivalent high-churn batch and an accepted baseline. A target platform or measured driver issue could reopen Vulkan.
