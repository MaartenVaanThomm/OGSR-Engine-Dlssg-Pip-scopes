# Frozen draw tools

These tools isolate one real R4 main-view indexed submission. See the
[Phase 3 experiment](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/cd3c4f40f/docs/renderer/PHASE_3.md) for the comparison rule.
They run offscreen. Neither executable launches the game.

## Produce a local archive

Build the research engine in Release x64. Start from the disposable GA replay
and profile in the [Phase 2 reference](../../../docs/renderer/phases/PHASE_2.md).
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
foreach ($api in 11,12) {
    foreach ($skip in $false,$true) {
        $exe = "$b/frozen/Release/frozen$api.exe"
        $options = @(if ($skip) { '--skip-draw' })
        & "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner "OGSR R5 / frozen$api" -WaitSeconds 600 -Run {
            if (Get-Process xrEngine,frozen11,frozen12 -ErrorAction SilentlyContinue) { throw 'Renderer already running' }
            & $exe $archive @options
            if ($LASTEXITCODE -ne [int]$skip) { throw "Unexpected exit on $api" }
        }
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
`--stationary-velocity`. This is a separate [numerical test](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/cd3c4f40f/docs/renderer/decisions/0013-frozen-motion.md).
Keep the exact run and its failure transcript too. Compare the same input
again with `--skip-draw`, then with `--current-as-history`. Both fault runs must
fail on output differences. Check the applied matrix offsets before counting
the latter. D3D11 also supports both faults, with exact comparisons only.
The [history helper](history.h) reflects the active VS constant buffer and
changes a local copy. It rejects missing or already identical transforms.
Neither switch writes to the archive.
