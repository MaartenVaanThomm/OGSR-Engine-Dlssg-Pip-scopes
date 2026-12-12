# 0003 · Retire submitted work before releasing owners

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · Accepted for standalone research

**Problem.** Throwing immediately on failed signal, event registration or wait can destroy the allocator and resource owners while the direct queue still uses them. A wait result alone cannot show whether completion raced the error.

**Choice.** In both smoke and replay, sample the completed fence and device removal reason after the operation. Treat the removal sentinel as removal before comparing the value numerically.

| Observed state | Action |
| --- | --- |
| Complete and operation succeeded | Permit mapping and reuse |
| Complete despite an operation failure | Fail by exception, allow cleanup |
| Removal sentinel or failed device removal reason | Fail by exception, allow cleanup |
| Retirement unconfirmed and no removal | Print diagnostics and exit the process without unwinding |

**Disagreement and cost.** The independent recheck preferred a fatal exit even on confirmed removal. The coordinator kept the original criterion that confirmed removal permits cleanup. Unconditional process exit loses cleanup where it is safe under this policy. Unconditional exception handling risks premature release. The fatal path is specific to disposable standalone executables. Do not copy it into game shutdown or recovery.

**Evidence and review trigger.** [Shared helper](../../../tools/renderer_research/native12/fence_wait.h) from `ed0bb7bf3`, [CPU injection](../../../tools/renderer_research/native12/FENCE.md) from `e52424b32`. The tests establish control flow with simulated responses. They cannot establish driver behaviour under real loss. Revisit before multiple in-flight frames, multiple queues or device recovery.
