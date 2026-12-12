# Phase 4 · GPU-driven rendering

## Frozen opaque candidates

The first question is whether two cameras can classify the same static
objects consistently. The source population is the union of normal static
leaves submitted to either priority-zero opaque graph in a single frame.
Each launch has its own union. Object IDs are local to the frame.

[Decision 0017](decisions/0017-visibility.md) fixes the test and draw safety
rules. [Capture and format](../../tools/renderer_research/overlap/CANDIDATES.md)
describes the command line, wire layout and offline checks. The capture
records world-space boxes before the visual renders. The exporter requires
identity world transforms and a single view/projection pair per view. It
keeps all fallback slots and previous matrices in the original order.

### Reproduction

Use the approved stationary save and replay with the native GA profile.
Build XR_3DA Release x64 at d09e35240. For each offset use one separate
launch with the bounds switches. The game command, executable, replay,
profile and save identities are in each local run.json. No lens comparison
or timing claim is involved. No shader overlay was applied to these runs.

Keep the local archives under E:/Build/r4-p4-bounds-d09e35240. L064,
L0192 and L0319 contain game.log and the corresponding bench CSV. Run
the stationary validator at the recorded offset, then run candidates.py
at c7c03bc60 into a new directory. Compare the three file hashes to the
[evidence ledger](evidence/2026-12-12-visibility.csv). Camera order in the
binary is PiP then main. For each, the double-precision corner test and
a separate support-point test on the serialized bytes must agree on every
leaf in order. Never bind reference.json as GPU input.

### Interpretation

The R4 [PiP calculation](../../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L828)
constructs a separate narrow lens projection for traversal and passes the
side and far planes to ViewBase. The frustum experiment instead uses the
actual draw projection and all six D3D planes. A positive geometric result
does not establish visibility through the lens, portal traversal or depth
testing. A negative result for a submitted draw requires an explicit
exception on the control path until omission is verified.

### Results

Each row describes one launch. Counts in paired columns are PiP then main.
The two CPU implementations agreed on all 3,986 view and leaf tests.
The ledger counted no invalid-bound fallback. Both views retained every
original draw slot, including fallbacks.

| Offset | Engine frame | Union | Submitted leaves | In frustum | Extra | Rejected submissions | Fallback slots |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 64 | 893 | 665 | 213 / 664 | 587 / 664 | 375 / 0 | 1 / 0 | 100 / 527 |
| 192 | 1007 | 666 | 213 / 665 | 589 / 665 | 377 / 0 | 1 / 0 | 100 / 529 |
| 319 | 1139 | 662 | 213 / 661 | 586 / 661 | 374 / 0 | 1 / 0 | 100 / 529 |

In each launch the only rejected submission was PiP static slot 4
(zero-based), base vertex 55237, first index 541719, count 378. Its maximum
clip z was −4.887, −4.894 and −4.890 respectively. That is outside the near
plane by far more than the tolerance. The Phase 3 survey at offset 319,
frame 1161, reported zero samples at slot 4 with the same draw arguments.
That separate launch is supporting evidence only. Keep the draw in the
control and require a same-input omission test before removing it.

The broad PiP draw frustum accepted 374–377 extra objects per launch.
Drawing every positive ID would therefore change the workload substantially.
The first compute test must compare the geometric mask on the entire union,
then check the original view-specific slots separately. Preserve the one
exception and all fallbacks. The three stationary frames provide little
negative coverage for the main camera. Include synthetic outside-plane and
boundary controls for both cameras before accepting GPU culling.
