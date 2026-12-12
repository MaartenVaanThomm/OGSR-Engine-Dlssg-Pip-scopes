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
colour or speed. The [first tracker milestone](../DX12_PROGRESS.md#3--dx12-parity)
requires real opaque and shadow or light passes on DX12.

## Stationary opaque capture

The Release x64 producer at `8a0cc05c7` captured engine frame 680,
64 frames after the still marker. Main static slot 0 was object 1, material 1,
pass 0, with base vertex 51659, start index 496878 and 339 indices. The
[identity check](../../tools/renderer_research/overlap/freeze.py) resolved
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
[CPU regression](../../tools/renderer_research/frozen/depth_planes_test.cpp)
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
