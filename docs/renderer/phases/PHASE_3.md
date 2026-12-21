# Phase 3 · Reproducing R4 work from captured inputs

## First experiment

The [Phase 2 control](PHASE_2.md#packet-binding-experiment) used the original context.
Even a successful binding reset there could leave the original constant buffers,
textures and output contents in place. The first Phase 3 test separates the producer
and consumer into two processes. The game must exit before replay begins.

Start with a single main-view static indexed submission at stationary offset 64.
Use the frame and the zero-based submission ordinal in the main static scope,
including fallbacks in the numbering. Resolve that position against the same
launch's R4DRAW and R4ISSUE lines. Object and material numbers have frame-local
meaning. A second launch at the same replay offset can select different work.

### Boundaries

1. Save DXBC and input declarations at creation. Shader interfaces do not carry
   a retrievable copy of their creation blob. Copy semantic names by value.
2. Sample the immediate context after R4 applies state and flushes constants.
   Copy actual bytes for geometry, every participating constant buffer and texture
   subresource, and the initial colour and packed depth/stencil targets. The
   snapshot is the version at this draw. An address or a retained COM reference
   cannot recover a prior WRITE_DISCARD allocation.
3. Issue the original draw once. Collect expected attachment bytes before any
   subsequent submission changes them. Synchronous staging is deliberate.
   Exclude the entire run from performance analysis.
4. On a fresh debug device, rebuild inputs and initialise outputs from the
   **before** images. Only the comparison may use the **after** images. Check
   logical rows, excluding driver padding. Report each attachment separately,
   including those the draw leaves unchanged.
5. Require a visible change, zero differing pixels against the original and a
   clean debug error queue. Repeat with the draw suppressed. That run must fail
   specifically on the changed pixels. A failure during parsing or setup cannot
   qualify this control.

### Evidence and limits

Keep the binary archive, executable, game log and replay CSV together outside
the repository. Record SHA-256 values, source revisions, adapter, profile,
selection and per-output results. Use the same binary archive for both APIs.
Only load trusted local captures. They can contain private game assets, unused
buffer regions and executable shader bytecode.

One match qualifies one submission. It cannot establish full pass order,
deferred shadow playback, target reuse, temporal history, independent final
colour or speed. The [first tracker milestone](../../DX12_PROGRESS.md#3--dx12-parity)
requires real opaque and shadow or light passes on DX12.

## Stationary opaque capture

The Release x64 producer at `8a0cc05c7` captured engine frame 680,
64 frames after the still marker. Main static slot 0 was object 1, material 1,
pass 0, with base vertex 51659, start index 496878 and 339 indices. The
[identity check](../../../tools/renderer_research/overlap/freeze.py) resolved
that slot against the successful legacy issue ledger. The original CSV qualified
with 400 counted rows. Both the executable and profile were restored by hash.

The 283,574,390-byte archive contains six input elements, a 32-byte stride,
2,097,120 vertex bytes and 2,097,150 index bytes. The vertex shader has one
bound constant buffer. The pixel shader has two, plus 14 texture views and
two samplers. The draw has no geometry shader. The main view binds four
2560 × 1440 colour targets and packed D24S8 depth/stencil.

A new D3D11 debug device reproduced all five attachments exactly. Suppressing
the draw left every initial pixel unchanged and failed the comparison. The table
counts output pixels changed relative to the **before** image and individual
bytes differing from the **after** image.

| Output | Changed pixels in D3D11 | Mismatched bytes with draw skipped |
|---|---:|---:|
| Position | 1,005,924 | 8,035,820 |
| Colour | 1,005,924 | 4,023,682 |
| Main velocity | 1,005,620 | 2,238,463 |
| Heat | 0 | 0 |
| Depth/stencil | 1,005,924 | 4,015,811 |

The first D3D12 attempt rejected the depth upload before issuing the draw.
On the RTX 3090, the device reported separate R32_TYPELESS and R8_TYPELESS
footprints with logical rows of 10,240 and 2,560 bytes. The original code
assumed four bytes per pixel for both. Revision `c55648ef2` separates the
low 24 depth bits and high stencil byte, using independent row pitches. The
[CPU regression](../../../tools/renderer_research/frozen/depth_planes_test.cpp)
uses nonzero stencil values and padded rows.

With that correction, the native replay matched position, colour, heat and
packed depth/stencil. The exact test failed on 693,726 velocity bytes.
The captured pixel shader ends with two perspective divisions and a subtraction
for output 2. Both DXBC blobs allow refactoring. That makes arithmetic precision
a hypothesis. It does not establish a cause. Measure each component in screen
pixels using half the corresponding viewport dimension and report counts over
1/256 pixel. Keep exact comparison enabled. Any future numerical acceptance
rule must be set before an independent validation run.

## Stationary velocity policy for new captures

The first opaque archive is exploratory. The exact test found 576,371
different velocity pixels, including 130 differing solely in zero signs.
Peak absolute error in either component was 2^-24 in normalized coordinates,
one binary16 subnormal step. The largest displacement was 0.000076294 pixel
horizontally and 0.000042916 pixel vertically. Replacing the reflected previous
matrix with the current one produced 1,005,924 pixels over 1/256 pixel.
This control changes only VS b0 bytes 208 through 271. It leaves every other
attachment identical. Both APIs reject that change.

For a new stationary capture at offsets 192 and 319, keep D3D11 exact. Report
strict D3D12 results and separately evaluate a maximum component error of
1/256 pixel on finite main velocity. This is a conservative subpixel budget
for this diagnostic. Preserve exact position, colour, heat and packed depth
and stencil. Require real position and depth coverage, and reject both a skipped
draw and current-as-history. Preserve untouched pixels exactly. If a velocity
channel happens to equal its clear value inside the geometry, use the actual
depth change to distinguish that case from an untouched pixel. Do not apply
this policy to moving frames, lighting, other dimensions or other formats.

Use the same producer revision for both offsets. Repeat the main lighting
resolve at offset 192 with exact comparison. These separate captures test
individual pass inputs. They cannot establish that the isolated geometry
feeds the replayed lighting pass.

## Validation results

[Archive identities](../evidence/2026-12-12-frozen.csv) · [Decision 0013](../decisions/0013-frozen-motion.md) · [Tool guide](../../../tools/renderer_research/frozen/README.md)

On 12 December 2026 the RTX 3090 ran the detached D3D11 and D3D12
executables serially, each with its required debug layer. The game used
the Release device. All five launches qualified against the corresponding
400-row still segment. Logs, CSVs and archives were hashed again after replay.
The producer for the four later launches was `6d28c77c2`. Local evidence
directories under E:/Build are `r4-p3-freeze-8a0cc05c7-0`,
`r4-p3-light-6d28c77c2-0` and `r4-p3-validation-6d28c77c2`.
The last directory contains LN192, FN192 and LN319. FN identifies the
lighting capture here. Game data and shader binaries stay local.

| Work | Offset | Engine frame | Position or lighting pixels changed | D3D12 velocity pixels differing | Velocity pixels over 1/256 px with wrong history |
|---|---:|---:|---:|---:|---:|
| Opaque pilot | 64 | 680 | 1,005,924 | 576,371 | 1,005,924 |
| Lighting pilot | 64 | 892 | 3,512,822 | — | — |
| Opaque | 192 | 1017 | 1,006,337 | 577,203 | 628,194 |
| Lighting | 192 | 1004 | 3,509,909 | — | — |
| Opaque | 319 | 1131 | 1,003,911 | 576,135 | 1,003,870 |

The [lighting resolve](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp)
is the complete single-triangle combine_1 operation after clouds. It reads
the G-buffer, accumulated lighting and environment textures and shades
through the existing stencil mask. Both APIs matched the RGBA16F output
and unchanged depth/stencil exactly on both launches. This tests lighting
resolve with captured inputs. It does not regenerate the light accumulator
or the shadow maps. Markers in the log enclose the successful export record.
They are not GPU timestamps.

The two new opaque runs used the policy committed at `8a3eb9f69`. D3D11
matched every byte. Strict D3D12 failed only on velocity, with 693,505 and
692,306 differing bytes respectively. In the separate bounded comparison,
both axes peaked at 2^-24 normalized units and no component exceeded the
limit. There were zero nonfinite or uncovered mismatches. Every other target
matched exactly. All six positive comparisons passed under their selected
rules. All six skipped draws and all four applicable history substitutions
failed on the expected readbacks. No D3D12 debug warnings or errors were
reported. D3D11 gates errors and corruption, without reporting warning counts.

The replay tools were built at `a074c1823` for the pilot fault series and
`c026ae01d` for validation. SHA-256 for frozen11 was
`13279dc235faa85b97dd16dae089ceb960f3177d92b712d872971129504decae`.
The frozen12 hashes were `23a148a75852c4527c1d7d319ca3a459435c783f760c35b41bea6888eec38623`
and `8257376c1c4fed879fb6ccbeb31c4ec7e137ac08802f1701f670471e2a79abad`.

### Scope of the milestone

The bounded replay covers a depth-writing opaque shader pass on one static
leaf and a complete main lighting resolve. All three opaque runs selected
the same geometry range. They are separate stationary observations. They
do not establish full-scene replay, moving history, or performance. Next
extend the ordered range across fallback boundaries and keep target contents
alive between submissions. Add PiP and its geometry shader, preserve execution
order through shared depth reuse, then test connected combine and motion.

## Ordered PiP and connected output

**Experiment and analysis by GPT-6.3 Astra, implementation by GPT-6.1 Terra.**
[Archive identities](../evidence/2026-12-12-continuity.csv) ·
[Continuity rule](../decisions/0014-draw-continuity.md) ·
[Colour and velocity rules](../decisions/0015-linked-colour.md) ·
[Commands](../../../tools/renderer_research/frozen/README.md).

### Consecutive submissions

The bridge wrote a separate v1 archive per issued static draw. It retained
output views while capturing the range. Each backend required byte continuity
between archived images, then kept the actual output textures alive while
replacing the draw inputs. On D3D12 each readback transitioned back to the
rendering state before the next list. All runs used the original GA profile
at native 2560 × 1440. Engine frame numbers are local to each launch.

| View and frame | Ordinals | Position and depth pixels changed per draw | Result |
|---|---|---|---|
| Main 859 | 0, 1 | 1,006,916 and 363,537 | D3D11 exact. D3D12 exact except velocity, maximum 0.000077 px. Both passed their specified checks. |
| PiP 893 | 0, 1 | 83,186 and 0 | Bytes matched but the second draw was invisible. Rejected for sensitivity. |
| PiP 1003 | 0 through 2 requested | Two saved | Unsupported third draw. The verifier rejected the prefix. |
| PiP 889 and 898 | 4, 5 and 14, 15 respectively | First draw changed zero pixels | Excluded before the second comparison. |
| PiP 891 | 7, 8 | 18,272 and 11,483 | Both devices exact after both draws. Skipping the second mismatched 91,682 position bytes and 34,395 depth bytes on each. |

Reversing the first main and PiP pairs failed the ordinal checks. PiP used
two colour attachments and D24S8. D3D12 warned about discarded shader writes
to unbound slots 2 and 3, consistent with the R4 trimmed layout. No extra
render targets were added to suppress warnings. These are contiguous subsets
in separate launches. Shared depth across entire views remains unverified.

### Moving the camera

Replace the 4000 ms wait after the alignment marker with
`mouse 400 0 4000`. Keep the old marker name for row alignment only. The
first pair covered play frames 314–315 and the fresh pair 442–443. All four
rows were counted, aimed and rendered PiP. Synchronous resource capture
took seconds per frame. Never use these launches for timing.

The first log exposed an integration error. The verifier initially expected
completion before the second ledger. R4 emits it after all shadow lists
have been exported. The corrected verifier requires that stronger ordering.
Both frame pairs (925–926 and 1022–1023) showed different consecutive view
matrices. In each view the second previous world and view matched the
first current values. Both previous projections matched the first **main**
projection and differed from the first PiP projection. This preserves the
existing engine choice. The PiP G-buffer has no velocity target.

For the fresh pair, detached D3D11 matched both views exactly. PiP was exact
on D3D12. Strict main D3D12 failed on velocity alone. The maximum absolute
error was 0.000611 px horizontally and 0.000344 px vertically. Both draws
passed the separate moving check. Replacing history with the current matrix
exceeded 1/256 px on 960,507 and 959,197 pixels respectively. All skipped
draws were detected. This tests static geometry under camera motion, with
each frame driven by its own captured constants. It cannot validate an
independently maintained DLAA history or a formula-to-tight transition.

### The direct tonemap and lens connection

The PiP static graph has no geometry shader on these leaves. The actual
scope geometry shader runs in the main view after temporal processing.
In the sorted scope pass, indexed GS ordinal 0 sampled a single 1024² texture,
and ordinal 1 failed the live PS resource identity check. Ordinal 2 used a
7,276-byte geometry shader and read the actual PiP tonemap output at PS t5.

R4 retained COM identity across the two operations. Before replay, each
tool required a byte-identical match between the producer after image and
the saved t5 input. Both devices then rendered the fullscreen triangle,
checked the intermediate, and bound that same GPU texture in the lens pass.
D3D12 transitioned it to pixel shader resource state. The remaining lens
inputs, including main colour, came from the archive. This is one connected
dependency, not a reconstruction of every operation between the views.
D3D12 warned about the absence of a depth view on the measured no-DSV path.

The pilot was frame 878. The two fresh launches below used [decision
0015](../decisions/0015-linked-colour.md) at replay commit `17a211c91`. The table
counts pixels differing from the original in at least one channel. A numerical
pass can have differences. Neither launch passed the separate strict pipeline
test on either API.

| Offset and engine frame | API | Tonemap | Lens | Numerical result |
|---|---|---:|---:|---|
| 192 · 1030 | D3D11 | 0 | 341 | Pass |
| 192 · 1030 | D3D12 | 530 | 9,852 | Pass |
| 319 · 1145 | D3D11 | 0 | 297 | Fail |
| 319 · 1145 | D3D12 | 537 | 7,941 | Fail |

At 192 both devices rejected a skipped lens and a magenta clear inserted
after the producer comparison. Poisoning changed the lens comparison to
167,391 differing pixels on D3D11 and 172,431 on D3D12. At 319 the normal
case already failed, so its fault cases cannot qualify sensitivity.

**Open discrepancy.** At 319, the only component above eight binary16
steps was blue at (1301, 728). Both tools returned 0.0226287841796875,
against 0.0223541259765625 in the game. The distance was 18 steps. A new
dump at `a5cabe5a9` verified identical reference images. Direct D3D11 to
D3D12 maximum distances were 3, 2, 3 and 1 steps in RGBA respectively.
That narrows the issue to a common difference from live rendering. It does
not prove a cause. Keep the eight-step rule and preserve the failed sample.
Next isolate resource contents, sampling state and shader arithmetic with
a same-device live duplicate before relaxing any comparison.

### Base shader linkage

The original 2,616-byte VS declared TEXCOORD7 without writing it. The
6,292-byte GS read all four components while forwarding the structure.
D3D12 rejected this pipeline at creation. The captured PS did not consume
that field. [The VS](../../../Game/Resources_SoC_1.0006/gamedata/shaders/r3/3dss_base.vs)
now initializes RDrops to zero in `d23fb9bea`. FXC verified all four writes
for SKIN_0. A separate SKIN_NONE attempt failed on an existing P_old field
mismatch. Do not generalize to that permutation.

The disposable override produced a 2,660-byte VS at frame 869. D3D12
created and executed the pipeline. Both APIs matched the unchanged target
and rejected the sample for lack of visible pixels. This confirms linkage
only. D3D12 reported the intentionally unbound additional outputs and depth
view. For this row the evidence CSV records the baseline content hash and separate shader override hash. The original shader, profile and executable were restored. All other
runs used unmodified game content.

### What the second milestone covers

Both backends now support ordered ranges, a real PiP-to-main texture
handoff, post-temporal geometry shading and motion-vector output for two
successive moving frames. At that checkpoint, image and lifetime validation still needed
transition frames, wider draw coverage, shared depth, retirement stress
and a resolution for the original shader outlier. See the [review and
decision](#phase-3-review-and-decision) for the later scope. No independent DLAA, new shadow replay, performance gain or runnable
R5 game is claimed.

### Repeated linked submission

The [32-iteration series](../evidence/2026-12-12-repeated.csv) uses the
previously qualified offset 192 pair in the continuity manifest. The same
device, direct queue and fence survive across iterations. The replay releases
the per-iteration objects, samples memory and checks the debug queue after
each pair. The Release frozen12 binary built from `a6f7fbd7e` had SHA-256
`6e72bc89a94aca5753223f710cf0ea2202205380d2c2266a5a25a7c1f41c137f`.

All 64 submissions retired in order with the colour limits from decision
0015. The D3D12 layer issued the same warning for each pipeline about the
unbound depth view. Neither pass has a depth attachment in this capture.
There were no debug errors. DXGI reported 23,175,168 local bytes and
32,432,128 nonlocal bytes after every release. Process private usage varied
from 691,957,760 to 862,986,240 bytes and ended at 801,832,960. These are
post-release samples, so they omit transient peaks and do not establish
long-term stability under concurrent frames.

QPC brackets only CreateGraphicsPipelineState. The first tonemap and lens
calls took 3.9920 and 2.4934 ms. Median times for calls 2–32 were 0.9408
and 1.8139 ms respectively. The experiment recreates each PSO. A retained
PSO lookup would measure something different. The driver cache was left
intact, so the first calls are cold only within this process. No game
frame-time comparison follows from this microbenchmark.

### Memory and pipeline creation report

The same RTX 3090 ran two fresh processes per workload, each with 32
iterations of two draws. The [full measurements](../evidence/2026-12-12-repeated.csv)
record raw QPC ticks and bytes after release. Use the
[continuity manifest](../evidence/2026-12-12-continuity.csv) for the inputs.
Run frozen12 with `--repeat 32` and either `--next` for the geometry pair
or `--source` and `--slot 5` for the linked pair. Keep the stationary
velocity flag for main, strict mode for PiP and linked colour for the
offset 192 pair. See the [replay guide](../../../tools/renderer_research/frozen/README.md).

Each cell in the timing columns gives first creation / median repeat
in milliseconds for the corresponding draw index. Driver caches may
already contain these shaders, and two draws may share pipeline state.

| Workload and launch | Draw 0 | Draw 1 | Process private range, MiB | DXGI local, MiB |
| --- | ---: | ---: | ---: | ---: |
| Tonemap → lens 1 | 3.992 / 0.941 | 2.493 / 1.814 | 660–823 | 22.10 |
| Tonemap → lens 2 | 0.952 / 0.924 | 2.849 / 1.801 | 649–846 | 22.10 |
| PiP 7–8, launch 1 | 3.181 / 1.092 | 0.992 / 1.030 | 778–997 | 14.79 |
| PiP 7–8, launch 2 | 1.060 / 1.003 | 1.023 / 0.999 | 778–992 | 14.79 |
| Main 0–1, launch 1 | 0.866 / 0.787 | 0.740 / 0.761 | 875–922 | 14.79 |
| Main 0–1, launch 2 | 0.828 / 0.931 | 0.937 / 0.928 | 887–1,130 | 14.79 |

Each process retired fence values 1–64. All 384 submissions passed their
respective comparisons. DXGI local usage was constant within each process,
and nonlocal usage was 30.93 MiB across all 192 samples. Private usage
fluctuated, including a main peak of 1,130 MiB followed by a final sample
of 896 MiB. There was no consistent upward trend across both trials of
each workload. Retain the raw series for longer testing. These short
runs do not exclude slow leaks.

Main had no warnings. Each PiP run had 128 warnings for unbound outputs
2 and 3. Each linked run had 64 warnings for the absent depth view.
The layouts match the original bindings. No D3D12 debug errors occurred.
This completes the reporting milestone independently of the open image
and coverage checks. It does not establish parity for the failing lens
captures or demonstrate that caching PSOs improves game frame time.

### Same-device lens investigation

[Capture identities](../evidence/2026-12-12-probes.csv) cover the game logs,
replays and archives, including the negative control. The original lens
draw remains in place. Each diagnostic draws to an independently initialized
copy before the original, then compares it against the captured original.
The [offline checker](../../../tools/renderer_research/overlap/DUPLICATE.md)
validates record order, identity and the path at the selected frame.

| Offset | Frame | Live changed pixels | Live differences | Detached D3D11 / D3D12 differing pixels | Maximum blue steps vs original |
| --- | --- | --- | --- | --- | --- |
| 192 | 1013 | 215,302 | 0 | 327 / 7,863 | 15 / 15 |
| 319 | 1134 | 215,302 | 0 | 313 / 9,931 | 17 / 17 |
| 64, skipped duplicate | 870 | 0 | 215,302 | Unmeasured | Unmeasured |

Both positive captures fail the eight-step colour limit in both detached
APIs. At frame 1134 the two replays agree on the exact value of both
outlying components. Direct replay-to-replay distance is at most three
steps. A temporary D3D11 diagnostic on the previous offset 319 archive
also returned 297 differing pixels with feature levels 11.0 and 11.1,
with and without the debug layer. A 2,048-draw warmup with the initial
target restored before comparison still gave 297 differing pixels.

On frame 1128, replacing all PS resources, all shaders or both together
with reconstructed inputs each changed 296 pixels (349 bytes) relative
to the game. Rebuilding constants alone or vertex and index buffers alone
was exact. The matching counts do not prove identical locations.

On frame 1147 four interleaved controls matched exactly. Recreating the
pixel shader alone from its captured bytecode changed 288 pixels (320
bytes). Recreating the VS, GS or each of t5 through t9 individually
matched. All twelve draws changed 215,302 pixels from the initial image.
This isolates a same-device difference without a D3D12 translation step.
It leaves the driver mechanism and the collective SRV result open. Keep
the original thresholds and strict failure records.

### Moving across lens bounds

The two motion scripts retain the 10 ms timestep and the alignment marker
at play frame 250. For entry, delay zoom until 230 ms after the marker
and move 377 mouse units over 3,770 ms. For exit, zoom 2,500 ms before
the marker, move 320 units over 3,200 ms, release zoom and move another
80 units over 800 ms. The marker name is inherited from the stationary
fixture. These are moving-camera tests.

| Capture | Engine frames | Play frames | Observed bounds | Stale main pixels over limit |
| --- | --- | --- | --- | --- |
| Entry offset 64 | 878–879 | 314–315 | formula → formula | 981,784 / 979,560 |
| Exit offset 319 | 921–922 | 569–570 | tight → formula | 926,505 / 929,503 |

Both views ran on the four frames above. Each used the same ordinal-zero
geometry and matched the prior world and view in its own view. Previous
projection matched the prior main projection in both. All eight D3D11
draws and four D3D12 PiP draws matched exactly. D3D12 main passed the
moving velocity check with a maximum component error of 0.001374 pixel
or less. Every other attachment matched exactly. These are selected
geometry outputs at the recorded transition, not full lens images.

A second entry attempt at offset 69 also stayed on formula bounds. The
first tight frame moved between launches, so we used a separate controlled
transition. With zoom already settled, turn r_3dss_pip_opt_lens_bounds
off at the marker, move 193 units over 1,930 ms, turn it on again and move
207 units over 2,070 ms. The first pair at offset 192 stayed on formula.
The next launch at offset 198 crossed from formula to tight on frames
1027–1028 (play 448–449). This checks a forced switch after zoom settles.
It does not reproduce the natural zoom-in oscillation.

Both controlled pairs passed the same history and attachment checks.
Main D3D12 velocity differed by at most 0.000611 pixel per component.
The two stale controls at the switch exceeded the limit on 953,993 and
953,380 pixels. All reported pairs are independent captures. Replaying
these selected opaque draws does not independently reconstruct DLAA.

### Isolating the exposure input

On frame 1139 the [age probe](../../../tools/renderer_research/overlap/DUPLICATE.md)
selected the 87,008-byte pixel shader from the 3dss_reticle.ps cache entry.
Its reflection names t2 as s_tonemap. The resource is a one-pixel R32_FLOAT
texture. The shader loads texel zero. Only the t2 replacement among t0–t4
changed output. All four live controls agreed. Every variant changed 215,302
pixels from the starting image.

Three different substitutions produced the **same 318 differing pixels and
375 differing bytes**. These were an unused shader made at load time, a
shader made immediately before the draw, and the original shader with a
reconstructed t2. The interleaved actual and game dumps from those three
tests and the detached D3D11 lens all hash to
`97dce7fd6f617c75d18419a92c07c745bf377205b1686f30442088e6de8ab8c0`.
Creation time alone does not explain the difference. This experiment
cannot distinguish driver specialization from other implementation details.

The linked D3D12 lens differed from the game at 8,284 pixels. Of these,
273 locations also differed in D3D11 and 259 had identical differing
values. Both APIs had exactly one component over the limit, blue at
(1301, 728), actual binary16 bits 9707 versus original 9689 in decimal.
Both fail [decision 0015](../decisions/0015-linked-colour.md).

On frame 1149 a disposable override changed the return type of main to
`precise float4`. Disassembly confirmed precise instructions. All six
live controls and both detached D3D11 passes matched exactly. D3D12
reached 178 steps on blue at (1046, 738). Reject that override. This
was a different launch, so the two images cannot measure a visual change
caused solely by the qualifier.

### Full-size shared depth on the moving pairs

The [depth reuse mode](../../../tools/renderer_research/frozen/README.md#reuse-full-resolution-depth-across-views)
in `3c3045ca8` verifies the initial clear bytes before submission. The
first PiP draw writes the same D24S8 allocation subsequently bound for
main. Between them a full clear resets depth to 1 and stencil to 0.
A copy records the reset before main can overwrite evidence of stale data.

| Frames | Pixels reset in each frame | Wrong bytes without clear on first frame |
|---|---:|---:|
| 921–922, natural exit | 72,282 and 588,834 | 288,585 |
| 1027–1028, controlled entry | 619,476 and 78,476 | 2,473,146 |

All four reset images matched the game across 3,686,400 pixels. All PiP
outputs were exact and the main outputs passed the moving profile.
Both fault runs failed after fence 1, before the main submission. The
motion ledgers were checked again. The debug layer warned about the two
trimmed PiP outputs. Supplying the typed optimized clear value removed
the initial clear performance warning. This checks allocation reuse in
the replay. It does not show that the game uses the same physical
allocation, or reproduce the rest of either view.

### Comparing lens precision variants

The [capture ledger](../evidence/2026-12-12-exposure.csv) records the shader
hashes, unmodified content identity, run inputs, archives and replay reports.
The table shows peak binary16 component distances from the game at offsets
64, 192 and 319 in that order. Each column uses the same archived inputs
for both APIs. The original decision 0015 limits apply throughout.

| Variant | D3D11 lens | D3D12 lens | Conclusion |
|---|---|---|---|
| Sample exposure at the centre, point sampler and explicit LOD 0 | 18 / 5 / 5 | 1657 / 175 / 5 | Fails |
| Precise reticle texture coordinates only | 1 / 1 / 0 | 5 / 170 / 175 | Fails |
| Precise coordinates and precise clip, world and view position outputs in VS and GS | 1 / 1 / 1 | 1 / 1 / 1 | Passes for this variant |

Using the original game PiP texture directly instead of the D3D12 producer
gave the same peak distances for the first two rows. On the first row at
64 the absolute green error reached 0.107788 at (1108, 665). Changing
exposure sampling alone is insufficient. The offsets select replay time,
not identical camera or shader inputs between launches.

The [substitution control](../../../tools/renderer_research/frozen/README.md#same-frame-lens-shader-substitution)
kept frame 1139 fixed. Both alternate pixel shaders passed the reflection
and signature checks. Exposure sampling still produced a peak of 18 steps
on both APIs. The coordinate-only substitution also peaked at 18, with a
new green error of 0.002197 at (1248, 776). Neither is a drop-in fix.

The [combined variant](../../../tools/renderer_research/frozen/README.md#reproduce-the-precision-variant)
uses seven precise declarations across three shader stages. All linked
producer passes and lens passes met the original thresholds on both APIs
in the three test launches. In the 319 capture the D3D12 producer and
lens differed on 516 and 301 pixels respectively. The debug layer warned
about the deliberately absent depth view. The skip and poison controls
failed at the consumer on both APIs. D3D12 repeated this pair 32 times,
retiring 64 submissions. This experiment does not isolate a particular
compiler optimization. It does not show that the modified game and the
unmodified game are visually interchangeable. The overlay stays opt-in.

### Additional precision captures and GPU validation

With the [same overlay](../decisions/0016-lens-precision.md) the three new
offsets 101, 217 and 273 passed on both APIs. The D3D11 lens peaked at
one step in each run. D3D12 peaked at 1, 1 and 2. On frames 935, 1032
and 1085 the D3D12 lens differed on 330, 256 and 257 pixels. All were
inside the scissor. The six linked passes on each API met the complete
numerical rules. All three paths were tight. The overlay hashes were
verified along with the game logs, CSVs and both archived draws.

D3D12 GPU-based validation passed the linked pair at offset 273 and the
shared-depth pair on frame 921. Skipping the lens or poisoning its source
failed the consumer at fence 2. Omitting the depth reset failed at fence 1.
The debug queue showed no errors on all five paths. Warnings matched the
unbound PiP outputs or absent lens DSV. The deliberate magenta clear also
warned about a missing optimized colour clear value. The final queue drain
already ran after exceptions at the reviewed revision. The explicit status
line now makes that visible in each report.
### Visibility and omission controls

The first wide ranges were poor sensitivity tests. On main frame 1143,
only the first draw in 538–545 changed depth (135 pixels). In PiP 126–133
on frame 1141, the sixth draw changed no depth. A matching image after
an invisible draw gives no evidence that the draw ran. These ranges remain
excluded. They also exposed a capture restriction on stale extra vertex
bindings. Capture now checks the actual input layout and still rejects a
second consumed stream.

The [survey](../../../tools/renderer_research/overlap/survey.py) reconciles
occlusion query counts against the entire eligible static ledger. Each row
below is an independent launch. The ordering includes fallback positions.
Zero samples and fallbacks break a sequence. Surveys nominate candidates
only. A later capture must verify the actual draw order and pixels again.

| View | Offset | Positive samples / eligible draws | Longest uninterrupted run |
|---|---:|---:|---:|
| Main | 319 | 216 / 664 | 16 |
| PiP | 64 | 98 / 213 | 7 |
| PiP | 192 | 97 / 213 | 7 |
| PiP | 319 | 96 / 213 | 7 |

The review requested eight independently detectable omissions per view.
For PiP, preserve the two separate seven-draw ranges and the gap between
them. No surveyed PiP frame had eight consecutive eligible draws with
passing samples. The test cannot claim eight-draw continuity in that view.
These deliberately visible samples do not estimate average scene workload.

For each selected range, run the positive sequence once on persistent
attachments. For each prefix of length k, replay its first k−1 draws and
omit draw k. Require failure at that readback. The [report checker](../../../tools/renderer_research/overlap/coverage_range.py)
checks preceding depth coverage, the new depth mismatch, draw order,
the diagnostic and the D3D12 fence. Inspect exit status separately. Use
GPU-based validation on D3D12, strict images on D3D11 and PiP, and only
the existing stationary velocity allowance on D3D12 main. No timings
from these runs qualify for a speed comparison.

| Capture | Frame | Static ordinals | Changed depth pixels in order |
|---|---:|---|---|
| Main offset 319 | 1135 | 36–43 | 24465, 12842, 21932, 25924, 14532, 19388, 11163, 19200 |
| PiP offset 319 | 1142 | 71–77 | 392, 1752, 507, 7650, 6446, 8543, 8569 |
| PiP offset 64 | 881 | 124–130 | 1794, 69, 707, 208, 144, 439, 797 |

Both APIs reproduced those counts and the depth bytes at every step.
Main D3D12 velocity reached 0.000077 pixel rounded up. D3D12 retired
8, 7 and 7 submissions respectively with GPU-based validation enabled.
PiP writes to absent targets 2 and 3 produced the known debug warnings.
The main lighting resolve on FN192 also passed GPU-based validation.

All 44 omission processes exited with status 1. In every case earlier
depth counts matched, the last draw wrote zero pixels, and its depth
bytes differed from the reference. Each D3D12 failure reached exactly
the expected fence and reported no debug errors. The D3D12 main error
message mentions velocity because that mode checks all attachments
together. The per-attachment reports independently show the depth miss.
The [capture ledger](../evidence/2026-12-12-coverage.csv) records the hashes
of the positive sequences and the individual omission reports.

### Lens path at zoom release

The precision overlay was active during a scripted pan with zoom released
319 ticks into the segment. R4 selected its own bounds. In the first
launch, frame 1113 used tight bounds and the next frame used formula
bounds. The linked producer and lens passed on both APIs at frame 1113.
In the next launch, frame 1139 was the first formula frame. The linked
capture correctly rejected it because R4 requires tight bounds for direct
tonemap. The fallback draws to scratch and copies through Generic_0 before
writing the scope target. A direct producer capture would misrepresent
that path. Keep the failed attempt alongside the separate consumer test.

Frame 1149 of a fresh launch used formula bounds immediately after tight
frame 1148. Frame 1150 remained on formula. Both APIs drew 236,798 changed
pixels using the archived lens inputs. D3D11 matched exactly. D3D12 failed
strict comparison on 59 bytes across 51 pixels. The peak was one binary16
step, maximum absolute error 0.00003052 and largest channel RMS below
0.000000090. There were no nonfinite values or differences outside the
scissor. Both passed the unchanged numerical limits. Skipping the lens in either
API lost all 236,798 changed pixels and failed the check. This tests the lens
consumer on the first formula frame. Its input was captured after the
copies. It does not validate the intervening copies independently or
compare adjacent lens outputs from a single launch.

### Phase 3 review and decision

Claude Opus 5.5 reviewed the source and raw records through b61ef1d79.
It confirmed the retirement and barrier sequence, producer fault
sensitivity and reset controls. It requested held-out lens tests, wider
draw coverage, a natural bounds transition, GPU validation and an explicit
shadow workload decision. The coordinator checked the subsequent evidence
above. The narrow PiP ranges are a documented departure from the proposed
eight consecutive visible draws. Keep this limitation when choosing the
Phase 4 workload.

Proceed to **opaque GPU selection only**. The tested Phase 3 scope covers
real static geometry, main lighting, shared depth, a linked tight lens,
a formula consumer and the recorded history model on one RTX 3090.
Use the matched precision profile for lens comparisons. The original
shader still fails decision 0015. The precision change needs its own
quality and cost comparison against original R4. The memory series covers
short serial retirement. Longer runs and peak residency remain necessary
before Phase 4B. No complete scene, independently generated main temporal
input, deferred shadow replay or performance advantage follows from this
result. The [Phase 4 plan](../../DX12_RESEARCH_PLAN.md#4-test-the-gpu-driven-design)
requires shadow qualification before any combined comparison.
