# Phase 4 · GPU-driven rendering

## Frozen opaque candidates

The first question is whether two cameras can classify the same static
objects consistently. The source population is the union of normal static
leaves submitted to either priority-zero opaque graph in a single frame.
Each launch has its own union. Object IDs are local to the frame.

[Decision 0017](../decisions/0017-visibility.md) fixes the test and draw safety
rules. [Capture and format](../../../tools/renderer_research/overlap/CANDIDATES.md)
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
[evidence ledger](../evidence/2026-12-12-visibility.csv). Camera order in the
binary is PiP then main. For each, the double-precision corner test and
a separate support-point test on the serialized bytes must agree on every
leaf in order. Never bind reference.json as GPU input.

### Interpretation

The R4 [PiP calculation](../../../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L828)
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

The [D3D11 tool](../../../tools/renderer_research/visibility/README.md)
classified both views with one dispatch per archive. Each group handles
64 consecutive leaves. A shared-memory prefix sum keeps visible IDs in
candidate order. Fixed capacity makes overflow testable and leaves counts
available for comparison with the upcoming D3D12 indirect path. Readback
synchronizes the GPU for validation, so these runs cannot establish cost.

On the NVIDIA GeForce RTX 3090 at feature level 11.1, the GPU matched
all 3,986 game-derived CPU decisions and all 66 game-derived bin counts
and ordered ID lists. The D3D11 debug layer reported no errors or warnings.
The [run ledger](../evidence/2026-12-13-compute.csv) includes hashes of the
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

The [hardware ledger](../evidence/2026-12-13-indirect.csv) records three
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
[real range protocol](../decisions/0018-indirect.md) tests material draws.

Early trials caught missing UAV permissions and an invalid root signature
for an indexed-only command. StartInstanceLocation also failed to encode
rank through SV_InstanceID as assumed. Three distinct indices per rank
now encode it through SV_VertexID. Buffers can decay to COMMON between
submissions. Fence retirement precedes CPU inspection and resource reuse.

## Combined R4 controls

The [quality runs](../evidence/2026-12-13-caster.csv) used build eb5918db6
and the native stationary GA profile in the disposable install. Compare
the production path to its same-frame twin at offset 64. Each view has
one static graph and three deferred sun lists. The replay and caster
ledgers include unsupported work. Count the visited slots separately
from issued twin draws because the omission arm suppresses eligible
draws after the visit. The matrix fault translates eligible twin
casters by 100,000 world units along X and restores the original matrix
and constants before issuing the production draw.

| Twin control | Different PiP depth pixels in cascades 0 / 1 / 2 | Different main depth pixels in cascades 0 / 1 / 2 |
|---|---|---|
| Unchanged at each of 1×, 2×, 4× and 8× | 0 / 0 / 0 | 0 / 0 / 0 |
| Omit selected casters | 328,966 / 458,617 / 159,760 | 196,193 / 328,554 / 191,812 |
| Wrong world matrix | 324,944 / 458,546 / 160,635 | 197,636 / 330,978 / 193,502 |

The G-buffer comparison found zero differences in all six launches.
The eight selected counts at offset 64 matched the snapshot counts
individually. Across the 256 recorded pairs per launch, the selected
static population ranged from 4,137 to 4,144 calls per pair. A repeated
submission reuses the exact geometry and state immediately. Extra
fragments can fail depth. The series measures submission pressure
without measuring additional unique objects, changed traversal or
more shadow-map coverage. It qualifies live R4 shadow sensitivity only.
The six archives are in E:/Build/r5-p4-shadow-eb5918db6.

Run the [guarded series](../../../tools/renderer_research/timing/run_pressure.ps1)
with the clean and hook executables, both full revisions, disposable
game directory, a fresh output directory and the accepted 1a run.json as
BaselineManifest. Use -Execute only for the actual series. Run
[pressure.py](../../../tools/renderer_research/timing/pressure.py) on the
archive directory and keep the warmups separate. The original launch
script used the same baseline path as a local constant.

## Stationary pressure result

The [32-launch ledger](../evidence/2026-12-13-pressure.csv) includes one
warmup per binary. E:/Build/r5-p4-pressure-eb5918db6 contains the source
logs, CSV files, run manifests and report.json. The runner verified all
files at the series boundaries and rechecked the executable, profile,
save and replay for each launch. The content digest matches the Phase 1A
control. Each launch released its test lock after process exit and cleanup.
No capture video, frame generation or twin rendering ran during timing.

The [predeclared p95 limit](../decisions/0018-indirect.md) is **8.913 ms**
and the stretch target is **8.022 ms**. Lower is better. These are
stationary launch statistics for the approved save and settings on the
RTX 3090. The clean baseline uses all ten launch p95s. Each other arm has
five measured launches with 256 replay frames per launch.

| R4 static submission multiplier | Median p95 in ms | Range in ms |
|---|---:|---:|
| Clean R4, no hooks | 8.913 | 8.648–9.208 |
| 1× | 8.931 | 8.539–8.981 |
| 2× | 9.561 | 9.120–9.658 |
| 4× | 10.823 | 10.679–11.031 |
| 8× | 13.733 | 13.513–14.273 |

The 1× median is already 0.018 ms above the numerical limit, inside the
observed A/A variation. The maximum absolute A/A difference was 0.560 ms.
The first level above the limit in **every** launch was 2×. Its paired
differences from the clean block midpoint were +0.681, +0.490, +0.468,
+0.791 and +0.192 ms. Some overlap the A/A range. At 4× and 8× all
paired differences exceed that range. No arm reached the stretch target.

This measures unchanged R4 scene submission pressure under the original
game profile. The precision overlay was absent. There is no timed comparison
involving a replayed lens or a cross-API image claim. The combined native
GPU-driven workload still lacks full deferred caster execution, history,
and every fallback. **Reject a production speed comparison.** Carry
ordered issue into the mandatory runnable build. Keep material indexing
and multi-draw batching out of that comparison. Full native shadow replay
and a second real workload remain conditions for revisiting this choice.

## Actual GPU-generated material draws

The [range ledger](../evidence/2026-12-13-ranges.csv) covers main 36–43
at frame 1152, PiP 71–77 at 1150 and PiP 124–130 at 891. The three
logs and bench CSVs match the same-launch static bounds and archives
in E:/Build/r5-p4-indirect-70c6f65fe. D3D11 reference and D3D12 indirect
replay each passed 22 draws and rejected all 22 corresponding final-draw
omissions. Per-draw depth coverage ranged from 82 to 25,913 pixels. Each
D3D12 state boundary consumed its own argument and GPU count. All
exact-required bytes matched. Only main velocity used the existing
1/256-pixel allowance. The debug layer and GPU-based validation found
no errors. PiP had the known unbound slot 2 warning because it has no
velocity attachment. No archived frame was timed.

The [runner](../../../tools/renderer_research/frozen/run_indirect.ps1)
and [argument checker](../../../tools/renderer_research/overlap/indirect_report.py)
reject missing or reordered draws. This is a bounded visible sample.
The full-scene timing comparison remains disqualified.

## Independent review

Muse Wonder 1.0 independently checked the raw records and launch
statistics through a4c4b10a1. The reviewer supported ordered integration
and keeping the combined density milestone open. Three of the five 2×
paired differences (0.490, 0.468 and 0.192 ms) sit inside the largest
observed absolute A/A difference, 0.560 ms. The review highlighted two
of these examples. Treat the all-launch crossing as descriptive and
do not assert a capacity limit. Reopen the comparison with distinct
additional objects, both views, all casters, actual fallbacks and
history, matched quality and a second workload.
