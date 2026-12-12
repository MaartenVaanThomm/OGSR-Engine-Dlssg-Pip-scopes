# Overnight decisions and remaining work

User direction on 13 December 2026 supersedes the earlier midnight
review point. Continue through Phase 5, use the test lock only while
running each game or GPU test, and write a checkpoint at the end of
each major phase. Do not pause for compaction between phases. Use Muse
workers while capacity remains, then Codex workers if Muse runs low.
Keep the active PiP checkout and installs untouched. The user approved
d023920df for the renderer baseline.

| Question | Decision and basis |
|---|---|
| Minimum and stretch | The user requires R4 performance as the floor. Use the clean warmed median p95 and an optimistic 10% lower target. [Protocol](decisions/0018-indirect.md) |
| Phase 4 outcome | A missing full-workload comparison disqualifies GPU-driven production selection. Retain the ordered native path as the integration default unless equivalence and timing support a change. |
| Phase 4B | A runnable build is mandatory even if slower. Prefer an actual in-engine scene. Explicitly identify any remaining D3D11 services, unsupported effects and untested hardware. |
| Phase 5 | Make a funding recommendation on the measured scope. Missing equivalence, hardware or noise evidence precludes an affirmative speed claim. Preserve open items in the final retrospective. |

This file tracks choices made while the user is away. Append the evidence
and any change of direction before final handoff.
