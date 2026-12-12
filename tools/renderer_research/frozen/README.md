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
