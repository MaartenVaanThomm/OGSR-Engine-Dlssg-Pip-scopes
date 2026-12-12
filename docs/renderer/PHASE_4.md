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

## D3D11 compute culling

The [D3D11 tool](../../tools/renderer_research/visibility/README.md)
classified both views with one dispatch per archive. Each group handles
64 consecutive leaves. A shared-memory prefix sum keeps visible IDs in
candidate order. Fixed capacity makes overflow testable and leaves counts
available for comparison with the upcoming D3D12 indirect path. Readback
synchronizes the GPU for validation, so these runs cannot establish cost.

On the NVIDIA GeForce RTX 3090 at feature level 11.1, the GPU matched
all 3,986 game-derived CPU decisions and all 66 game-derived bin counts
and ordered ID lists. The D3D11 debug layer reported no errors or warnings.
The [run ledger](evidence/2026-12-13-compute.csv) includes hashes of the
executable, shader sources, geometry, masks, logs and routed slots.

| Frame | PiP selected / fallback / control | Main selected / fallback / control | Extra PiP leaves without slots |
|---:|---:|---:|---:|
| 893 | 212 / 100 / 1 | 664 / 527 / 0 | 375 |
| 1007 | 212 / 100 / 1 | 665 / 529 / 0 | 377 |
| 1139 | 212 / 100 / 1 | 661 / 529 / 0 | 374 |

The offline checker accounted for 4,514 original draw slots across the
three frames. Each PiP exception was the known static slot 4, leaf 3.
All three remain on the control path. No extra leaf became a draw.
The GPU selected geometric candidates only. The offline routes describe
expected submissions and preserve recorded history for later comparison.

The synthetic run tested 257 leaves with descending IDs. It included
outside, grazing and straddling boxes for all six planes in both views.
It produced 82 PiP and 83 main positives. Exchanging the cameras triggered
the expected failure against the original reference. The entire swapped
result matched the opposite reference, including the full, empty and
partial bins. Counts alone would miss reordering inside a bin.

### Handoff to indirect issue

Use the same geometry, camera order and tolerance. Map visible IDs back
to each view's original slots before generating commands. Preserve all
duplicates, exceptions and unsupported work. Split command ranges at
fallback and state boundaries. Contiguous visibility bins confer no
material compatibility. Validate argument contents, execution counts
and observable output independently. Geometry alone contains no textures
or pipeline state. A diagnostic draw proves command execution only.
Qualify real frozen draws separately and qualify deferred casters before
any combined timing result.

## Counted D3D12 indirect draws

The [hardware ledger](evidence/2026-12-13-indirect.csv) records three
stationary inputs and two synthetic controls. On the RTX 3090 the
debug layer with GPU-based validation accepted the final implementation
in E:/Build/r5-p4-v12-pilot3. All 3,986 geometric decisions and 66
ordered bins matched the D3D11 reference. All 4,514 original opaque
slots were accounted for offline. The three PiP near-plane exceptions
remain on the CPU path.

The compute pass lowers each 64-slot bin to indexed commands and a count.
One ExecuteIndirect per bin writes visible leaf IDs to an integer target.
The verifier compares counts, arguments, active pixels and untouched
pixels. The swapped-camera control reversed the two synthetic populations.
Omitting the first nonempty bin failed at slot zero (expected 9000, got
zero). The ID target tests command execution and rank. The separate
[real range protocol](decisions/0018-indirect.md) tests material draws.

Early trials caught missing UAV permissions and an invalid root signature
for an indexed-only command. StartInstanceLocation also failed to encode
rank through SV_InstanceID as assumed. Three distinct indices per rank
now encode it through SV_VertexID. Buffers can decay to COMMON between
submissions. Fence retirement precedes CPU inspection and resource reuse.
