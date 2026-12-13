# Frozen draw tools

These tools isolate R4 indexed submissions and selected connections between them. See the
[Phase 3 experiment](../../../docs/renderer/PHASE_3.md) for the comparison rule.
They run offscreen. Neither executable launches the game.

## Produce a local archive

Build the research engine in Release x64. Start from the disposable GA replay
and profile in the [Phase 2 reference](../../../docs/renderer/PHASE_2.md).
Use a new absolute file path in an existing private directory outside the repo.
Set these environment variables on the launcher so the child inherits them.

~~~powershell
$env:OGSR_FREEZE_PATH = Join-Path $privateDirectory 'draw.bin'
$env:OGSR_FREEZE_ORDINAL = '0'
~~~

Append these arguments to the stationary replay command.

~~~text
-r4_stationary -r4_draw_capture -r4_draw_offset 64 -r4_snapshot -r4_freeze
~~~

Use the ordinary legacy issue route. Omit ordered, twin and rebind switches.
The selected ordinal counts actual submissions in the main static graph,
starting at zero, including unsupported calls. An unsupported ordinal fails.
There is no search for a different draw. Save the original game log and CSV.
Require one successful R4FREEZE line and a clean exit. Remove the environment
overrides after the run. Keep both game and graphics tests under the shared
GPU and window-focus lock. Wait for the process and profile restoration before
releasing it.

## Build and verify

Run from the root with a VS 2022 x64 toolchain. Build outside the lock.

~~~powershell
$b = 'E:/Build/r5-frozen'
cmake -S tools/renderer_research -B $b -G 'Visual Studio 17 2022' -A x64
cmake --build $b --config Release --target frozen_format_test frozen11 frozen12
ctest --test-dir $b -C Release -R '^frozen_format_test$' --output-on-failure --no-tests=error
python -B tools/renderer_research/overlap/freeze.py $gameLog $archive
~~~

Use the absolute archive path in both tests. Record each transcript and
inspect the per-output counts. The negative control must show differing
bytes on the same outputs that changed during normal replay.

~~~powershell
& "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner 'OGSR R5 / single draw' -WaitSeconds 600 -Run {
    if (Get-Process xrEngine,frozen11,frozen12 -ErrorAction SilentlyContinue) { throw 'Renderer already running' }
    foreach ($api in 11,12) {
        $exe = "$b/frozen/Release/frozen$api.exe"
        & $exe $archive
        if ($LASTEXITCODE) { throw "Replay failed on $api" }
        & $exe $archive --skip-draw
        if ($LASTEXITCODE -ne 1) { throw "Unexpected fault exit on $api" }
    }
}
~~~

## File and resource ownership

- [metadata.h](metadata.h) attaches shader bytes and copied semantic names
  to device objects when they are created. The engine can use cached shaders.
- [capture.cpp](capture.cpp) samples bindings on the immediate context,
  copies resources to staging, and strips row padding. Entries are ordered
  by array slice, then mip. It rejects predication, stream output, hull and
  domain shaders, output UAVs in the checked slots and additional VB streams.
  This profile assumes whole constant buffers and ordinary D3D11 state
  descriptors. Extended state and partial buffer bindings need new fields.
- [format.h](format.h) defines the owned data. [format.cpp](format.cpp)
  serializes native Windows x64 structures in declaration traversal order.
  Version 1 starts with FROZEN11, a 32-bit version, 64-bit payload length and
  32-bit FNV-1a checksum. The file limit is 1 GiB. This is a local ABI format.
  Changes to SDK struct layout or field meaning require a version change.
  Neither the checksum nor the length checks authenticate shader inputs.
- [replay11.cpp](replay11.cpp) reconstructs the state on a new debug device.
  It stages output textures and checks actual bytes against expected bytes.
- [pipeline12.cpp](pipeline12.cpp) maps each shader stage to separate resource
  and sampler tables. The same register number can refer to different resources
  in different stages. Unused SRVs receive null Texture2D views and unused
  samplers receive point/clamp entries. A shader relying on missing bindings
  of other dimensions needs explicit handling.
- [transfer12.cpp](transfer12.cpp) uses device footprints for upload and
  readback. The comparison reassembles depth and stencil before checking
  packed bytes. The queue must retire before mapping or releasing resources.

OpenAI Codex GPT-6.1 Terra implemented the native tools and integration.
GPT-6.3 Astra specified the experiment, coordinated interfaces and wrote this guide.

## Lighting and motion controls

For the single-triangle main lighting resolve, add `-r4_freeze_light` to the
capture arguments and `--light` to freeze.py. Ordinal 4294967295 is reserved
for this operation outside the static graph. Validate the R4LIGHT pair and
the original legacy ledger. Run both replays in exact mode.

For the stationary main G-buffer only, frozen12 accepts
`--stationary-velocity`. This is a separate [numerical test](../../../docs/renderer/decisions/0013-frozen-motion.md).
Keep the exact run and its failure transcript too. Compare the same input
again with `--skip-draw`, then with `--current-as-history`. Both fault runs must
fail on output differences. Check the applied matrix offsets before counting
the latter. D3D11 also supports both faults, with exact comparisons only.
The [history helper](history.h) reflects the active VS constant buffer and
changes a local copy. It rejects missing or already identical transforms.
Neither switch writes to the archive.

## Consecutive draws and the PiP scene

Use the stationary switches above. Add `-r4_freeze_pip` for the PiP static
graph (view 0). The default is main static (view 1). The ordinal counts
issued calls including unsupported ones. Set `OGSR_FREEZE_COUNT` to 1–8.
For 2, the bridge writes the requested file and then appends `.1` to that
path for the next submission. Use a fresh directory. An error can leave
a valid prefix, so qualify the entire requested range against the log before
using any files as evidence.

~~~powershell
python -B tools/renderer_research/overlap/freeze.py game.log draw.bin --pip --next draw.bin.1
if ($LASTEXITCODE) { throw 'range did not qualify' }
~~~

Under the [shared test lock](../../../docs/DX12_RESEARCH_PLAN.md), run
`frozen11.exe draw.bin --next draw.bin.1` and the same command with
`frozen12.exe`. Repeat `--next` in original order for longer ranges.
Check both full transcripts. Each device seeds its outputs once. D3D11
clears context bindings between submissions while retaining the textures.
D3D12 copies each intermediate to readback, transitions the targets back,
retires the list and reuses the same textures. Neither path promises
production throughput. All input archives are resident in host memory.

`--skip-draw` omits only the last submission. Require a real image
difference there. Reversing the paths must fail sequence validation.
[Decision 0014](../../../docs/renderer/decisions/0014-draw-continuity.md)
defines how the stationary main-view run treats inherited rounding.

## Post-temporal lens

The lens is drawn on the main view after temporal processing. Its GS is
separate from static PiP scene geometry. Add `-r4_freeze_lens` to the base
capture switches and set the count to one. Do not combine with lighting or
PiP selection. The ordinal now counts indexed draws with a geometry shader
bound inside the sorted scope pass. The archive uses view 1 and reserved
ordinal 4294967294. Compare the GS byte count in the log against each
replay. Expect a display-sized colour output without a depth attachment.
A captured input from the earlier PiP pass is still an external input.

For the direct tonemap path, add `-r4_freeze_link` alongside lens selection.
The bridge writes `.source` first (PiP, ordinal 4294967293) and retains the
identity of the output texture until the selected main-view draw. Its PS must
bind that texture in exactly one slot. Validate with the selected ordinal,
for example for the second GS draw:

~~~powershell
python -B tools/renderer_research/overlap/freeze.py game.log draw.bin --lens 1 --source draw.bin.source
~~~

Supply the reported slot to each executable with
`draw.bin --source draw.bin.source --slot N`. The two archives must have
the same frame. The producer's expected output must match the consumer's
captured input byte for byte. This catches intervening writes, including
possible PiP bullet rendering. Replay the producer, compare its outputs and
sample its actual texture on the same device. D3D12 transitions that texture
from render target to pixel shader resource. The producer readback is never
uploaded as the lens input. Check sensitivity with `--poison-source`, which
clears the retained texture to magenta after comparing the producer, and
separately with `--skip-draw`, which omits the lens draw. A matching image
after poisoning cannot demonstrate the dependency.

## Camera motion

With the base switches, use `-r4_freeze_motion` alone as the selection mode,
count 1 and a replay that actually moves the camera. The legacy stationary
switch supplies the marker and offset only. The
[motion validator](../overlap/MOTION.md) checks two pairs of ledgers. Keep
the original IMR and all four archives together outside Git. Replay each
archive separately in strict mode. Test the main view with
`--current-as-history` too. A changed input matrix alone cannot establish
that the shader used it. Inspect the velocity image differences. Never
qualify these frames with the stationary switch on frozen12.

### Reproducing numerical checks

For linked captures, keep the full strict transcript, then repeat with
`--linked-colour`. Check the normal output before attributing any poison
or skip failure to the perturbation. For the verified moving main archives
only, follow the strict check with `frozen12 file.bin --moving-velocity`.
Combine the latter with `--current-as-history` for the fault. The replay
executable cannot establish camera motion from a single input. Check both
frames against the motion report and replay CSV first. See
[decision 0015](../../../docs/renderer/decisions/0015-linked-colour.md).

For a discrepancy, set `OGSR_COLOUR_DUMP_BASE` to a new absolute prefix
per API before running a linked comparison. Unset it after each test.
The suffix `.0.bin` contains the producer and `.1.bin` the lens. Each
pixel stores eight actual bytes followed by eight original bytes.
Run `python -B compare_colour.py a.1.bin b.1.bin` offline to compare both
replays with the same original and with each other. Keep these files private.

### Distinguishing live execution from detached reconstruction

For the linked capture above, set `OGSR_LENS_DUP=1` in the game process.
Before issuing the original lens draw, the bridge copies the original colour
target to a separate texture and draws to that copy with the live inputs.
It restores the original output binding before the normal draw. This
diagnostic supports a single RGBA16_FLOAT RTV without depth or UAVs.
Readback compares the logical rows after both draws, excluding padding.

Require one `R4DUP ok FRAME CHANGED DIFFERENT BYTES` record at the linked frame.
CHANGED counts duplicate pixels different from the initial image. DIFFERENT
and BYTES count pixels and bytes different from the game result. For a live
duplicate require positive coverage and both differences zero. In a separate
launch use `OGSR_LENS_DUP=skip`. Require zero coverage and both differences
positive. Reject any `R4DUP error`. An exact duplicate shows that switching the
destination alone preserved the output. It does not test captured inputs.

For repeated hardware replay append `--repeat 32` to a passing `frozen12`
invocation. The valid range is 1 through 32. Unset `OGSR_COLOUR_DUMP_BASE`
first. Every iteration recreates resources and pipelines on the same device
and checks every output. One queue and fence survive across iterations.
For two linked draws expect 32 completed iterations and a final fence of
64. Review debug messages separately. This serial experiment has at most
one outstanding submission and cannot qualify a multi-frame allocator.

For more detail, select `OGSR_LENS_DUP=probe` or `OGSR_LENS_DUP=split`.
The [duplicate verifier](../overlap/DUPLICATE.md) describes the exact
order and which bindings change. Compare the live controls first. A
failure in the split mode can refer to one shader object or one rebuilt
shader resource. This experiment does not compare the underlying driver
machine code. Recreating several resources at once can have a different
effect from testing each in isolation.

In repeat mode `diagnostic_pso` gives the iteration, draw index, ordinal,
view, elapsed QPC ticks and clock frequency. Divide ticks by frequency
for seconds. `diagnostic_memory` gives the completed fence, process
private bytes, and per-process DXGI local and nonlocal usage for node
zero on the selected adapter. Sample after each iteration releases its
objects. Compare the same draw index across iterations. A different
draw can share the same pipeline. The first call in a process can also
benefit from the existing driver cache.

### Reuse full-resolution depth across views

For a validated moving pair from the same capture, use the main archive as
the first CLI argument and the preceding PiP archive as the depth producer.

```powershell
frozen12.exe LM319.bin.0.main --pip-depth LM319.bin.0.pip --moving-velocity
frozen12.exe LM319.bin.0.main --pip-depth LM319.bin.0.pip --moving-velocity --omit-clear
```

The pair must be ordinal zero, same frame, PiP then main, with the same
D24S8 layout. Both initial images must be entirely depth 1 and stencil 0.
The first draw must modify the depth/stencil image. The test uploads
the PiP initial depth once, renders and reads it back, clears both planes
and reads them again before main. It keeps the same DSV and allocation
for the main draw. The two sets of colour targets are independent.
The second command must fail at the reset before issuing the main draw.
The moving allowance applies exclusively to main velocity. Run the
[motion checker](../overlap/MOTION.md) on the original log and archives
first. File headers alone do not prove that the launches were identical.
This is a full-size attachment test covering two selected calls. It omits
intervening scene draws and gives no frame-time estimate.

### Same-frame lens shader substitution

Add `--lens-ps donor.bin` to a linked `--linked-colour` command to test
one shader change against an existing game image. Supply a trusted local
lens archive containing the candidate. Both APIs require different pixel
shader bytes, identical VS and GS, and byte-identical DXBC resource
definitions and input/output signature chunks. The comparison rejects
even benign reflection changes. It never writes either archive.

Only the pixel shader is taken from the donor. The original source pass,
geometry, constants, resources, render state and expected pixels stay
fixed. A pass establishes compatibility on that input. It cannot show
that a new live launch takes the same path. Do not mix substitution
reports with unchanged replay evidence. Poison and skip tests require
a separate invocation without substitution.

### Reproduce the precision variant

Use `python -B tools/renderer_research/frozen/lens_precision.py E:/Build/new-lens-overlay`
from the research root. The output directory must be new. It contains only
the three modified reticle sources. Use a disposable install with matching
source contents, save all three originals, install the overlay before
launch and restore the originals on exit. Verify hashes against the
[exposure manifest](../../../docs/renderer/evidence/2026-12-12-exposure.csv).
Do not distribute captures. Keep the unmodified game as a separate control.

Use the same linked lens selection at ordinal 2 with `OGSR_LENS_DUP=probe`.
Require the linked producer identity and validate the probe records. Run both
detached tools with `--source <producer> --slot 5 --linked-colour`. Check
skipped consumption and poisoned producer separately. These runs compare
each replay with the corresponding modified game capture, never the old
game reference. Only use `--lens-ps` for a PS-only experiment with the
original upstream shaders. The combined overlay deliberately changes the
vertex and geometry stages too.

For D3D12 add `--gbv` to enable GPU-based validation before device creation.
The run fails if the interface is unavailable. Each completed iteration checks
the debug queue before clearing it. The final queue report also runs after
exceptions, including intentional comparison failures. For a negative control,
verify the intended stage and failure reason, the fence number and a clean
final queue. Never mix validation timings with performance measurements.

### Finding an observable range

Set `OGSR_FREEZE_SURVEY=1` on a separate stationary static capture with
ordinal 0 and count 1. Select the view exactly as for a frozen static draw.
The diagnostic replaces archive writing with one occlusion query per
eligible issued draw, capped at 4096. After submission it flushes once
and waits up to ten seconds for the set. This invalidates timing. Start
a new process without the variable to capture the actual range.

Run `python -B tools/renderer_research/overlap/survey.py game.log main`
or use `pip`. It checks frame, view, ordinal and completeness against the
ordered legacy ledger. A fallback or zero sample count breaks a run. It
ranks windows up to eight draws by the smallest sample count and then
the total. A passing sample is only a candidate. Draw ordering can change
between launches, and passing the depth test need not change a pixel.
Check the new archive ledger, every intermediate and omission sensitivity
against the original game before using a range.

The capture accepts a single per-vertex stream at slot zero. Unused
bindings left by earlier draws are ignored only when the actual input
layout references no other slot. A multi-stream layout is unsupported.

### Standalone formula-path lens

On formula frames R4 copies the tonemap through a scratch texture. The
direct producer hook cannot validate that route. Capture the selected
lens without `-r4_freeze_link` and validate its ledger with
`freeze.py game.log lens.bin --lens 2`. Check the trace for the actual
bounds and the adjacent frames. Use the same precision overlay as for the
linked pair. Both executables accept `lens.bin --lens-colour` for a single
main-view lens archive with geometry shader and the reserved lens ordinal.
This uses the original archived PS inputs and the same full-image limits
as linked colour. It does not exercise the producer, copies or intervening
draws. Keep the default strict transcript and run `--skip-draw` as a
negative control. Add `--gbv` for D3D12 GPU-based validation.

### Verifying visible ranges

Save the output of the range validator as `PREFIX.json`. For a positive
run, supply the archives in the same order with repeated `--next`.
Save the merged stdout and stderr as `PREFIX.det11.txt` and
`PREFIX.det12.txt`. Require exit 0. For every prefix length k starting at
one, replay just those k archives with `--skip-draw` and require exit 1.
Save those as `PREFIX.skipK.11.txt` or `PREFIX.skipK.12.txt` with K
replaced by the decimal count. Use `--gbv` for every D3D12 run and add
`--stationary-velocity` only for D3D12 stationary main. Give each process
its own test lock. Run `python -B tools/renderer_research/overlap/coverage_range.py PREFIX`
afterwards. This checker requires a positive depth change per draw and
a depth mismatch on omission. It excludes invisible work and colour-only
draws by design. The launcher must check the process status and archive
identity separately.

## Hardware indirect control

The [slot exporter](../overlap/indirect_slots.py) binds one contiguous
range to the corresponding camera and static bounds. The JSON ledger pins
the log, each archive, the original issue arguments and the ASCII slots.
The runner consumes files with a common prefix. Keep the original game
log in the run directory and supply the binaries from the same build.

~~~powershell
$prefix = 'E:/Build/r5-p4-indirect-70c6f65fe/L0319'
$bin = 'E:/Build/r5-link-check/frozen/Release'
& ./tools/renderer_research/frozen/run_indirect.ps1 -Mode reference -Exe "$bin/frozen11.exe" -Prefix $prefix
& ./tools/renderer_research/frozen/run_indirect.ps1 -Mode indirect -Exe "$bin/frozen12.exe" -Prefix $prefix
python -B tools/renderer_research/overlap/indirect_report.py $prefix
~~~

Use a fresh destination for new reports. The reference seeds the output
once. D3D12 dispatches one frustum test per archived row and retains the
command buffer across submissions. Each 28-byte result stores the five
indexed arguments, a 0/1 count and a leaf-ID echo. The command signature
changes no root parameters. Each draw keeps its original state and its
own ExecuteIndirect call. The same buffer supplies the count at byte 20
of the row. The count and arguments are checked after the final fence.
The omission control suppresses the final command of each prefix. All
preceding depths must agree and the omitted draw must change the reference.
The runner also requires the expected process status, validation state,
fence count and output error.

This validates indirect execution within selected material draws. A
positive range contains visible leaves by construction. The separate
[visibility diagnostic](../visibility/README.md) exercises geometric
rejection and variable counts. Neither test establishes a throughput
advantage for batched commands.
