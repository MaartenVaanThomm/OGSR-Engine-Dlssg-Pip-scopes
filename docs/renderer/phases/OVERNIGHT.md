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
| Minimum and stretch | The user requires R4 performance as the floor. Use the clean warmed median p95 and an optimistic 10% lower target. [Protocol](../decisions/0018-indirect.md) |
| Phase 4 outcome | A missing full-workload comparison disqualifies GPU-driven production selection. Retain the ordered native path as the integration default unless equivalence and timing support a change. |
| Phase 4B | A runnable build is mandatory even if slower. Prefer an actual in-engine scene. Explicitly identify any remaining D3D11 services, unsupported effects and untested hardware. |
| Phase 5 | Make a funding recommendation on the measured scope. Missing equivalence, hardware or noise evidence precludes an affirmative speed claim. Preserve open items in the final retrospective. |

This file tracks choices made while the user is away. Append the evidence
and any change of direction before final handoff.

### Implementation notes

- The Phase 4 pressure sweep repeats identical static calls in both views
  and all six cascades. It cannot represent new objects or a detached
  D3D12 shadow backend. Keep the result as an R4 control.
- Early code preparation can proceed while the serial tests run. No
  concurrent engine builds during timing. Publish each milestone with
  a checkpoint and continue through the reviews without a compact pause.
- For 4B, use two explicit paths. The complete bounded scene is a
  procedural rail yard rendered directly to the flip-chain image with
  one indexed D3D12 draw and an equivalent D3D11 reference. It runs in
  the engine window and loop. Normal gameplay is a separate 11On12
  compatibility experiment with native final composition. It retains R4
  scene code and cannot establish a full native renderer speedup.
- Directly exercise focus transfer using an engine-owned second window
  to avoid sending global key presses to another project. Report actual
  window deactivation separately from a physical keyboard Alt+Tab.
- Match TAA on every gameplay arm after the compatibility pilot could not initialize DLSS. Separate stock and precise lens costs on R4.
- Freeze the runnable artifact at 35ce756b9. Treat engine focus transfer as a scoped test, retain desktop Alt+Tab as unverified. Keep R4 as default after the yard missed both p95 goals.
- Keep moving results descriptive despite matching recorded inputs. The first measured stock launch precedes 1a, so read 1a first for pose checks and restore chronological report order. Preserve all measured launch statistics.
- Keep diagnostic timestamps on a separate executable. Limit workload conclusions to the one licensed save and available hardware. Missing scenes and latency are constraints on a future positive decision.

## Closeout

Record the [Phase 5 decision](PHASE_5.md#production-decision) as
defer. Keep the full-density comparison unchecked. The research
concludes at 31 of 32 milestones with [the retrospective](RETROSPECTIVE.md)
and [estimate](PRODUCTION_ESTIMATE.md) published. No default, installer,
production branch or release changes are part of this decision.
