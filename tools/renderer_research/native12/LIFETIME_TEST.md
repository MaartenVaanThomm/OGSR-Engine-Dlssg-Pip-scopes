# LIFETIME_TEST.md — N1 milestone 4 lifetime test

Author: Muse Spark 1.3 (test sub-agent).

## What it proves

`lifetime_test.cpp` proves safe swapchain resize/recreate and full shutdown
while GPU work is still pending, on a physical GPU with the D3D12 debug
layer, without 11On12 or any legacy dependency. It reuses the real
`r5::NativeFrames` ring, `r5::native::Probe` (M2) and `r5::native::Draw`
(M3 offscreen pipe, next to the Probe) from
`ogsr_engine/Layers/xrRenderDX10/` and exercises real back buffers with
plain `PRESENT -> RENDER_TARGET -> PRESENT` transitions (no swapchain
clear). Every submit — normal and gated — records the real M3 draw on the
slot's open list (offscreen 4x4 target sampling the Probe's fresh t0 table,
verified per retired serial with no extra waits).

Each era runs five normal frames (more than the 3-slot ring, each with
`Present`; `DXGI_STATUS_OCCLUDED` is accepted and reported for the hidden
window — five presents per era, 15 total), then a gated pending phase: the
queue is drained first so no slot-reuse wait and no `Present` can occur while
gated, a test-only CPU-signalled queue `WAIT` gate is armed, and three frames
touching a swap buffer and the native probe are submitted behind it. At drain
entry the test asserts all three slot retirement fences are still incomplete
and rejects `UINT64_MAX` completion. The drain signals after the pending
work, releases the gate, waits queue-idle with the bounded
`r5::WaitForValue` (device-removed and timeout fail closed, never unbounded),
verifies every serial and resource readback, and repeats the idle drain for
idempotence. No `Present` is issued between the gated drain and
`ResizeBuffers`: an earlier post-gate `Present` queued swapchain work
referencing a back buffer after the last fence wait, so `ResizeBuffers`
final-released that buffer with GPU work still in flight (D3D12 #921,
exception `87d`). Swap-buffer references are released before each
`ResizeBuffers` (width and height change twice); dimensions are asserted
via `GetBuffer` descriptors while the same ring and probe continue with a
fresh epoch. Final teardown repeats the gated phase with work pending at
drain entry, then destroys ring, probe and all device children before the
live-object check.

No queue wait runs without a fail-safe gate release (`GateReleaser` signals
on unwind). No debug-layer suppressions: the retrieval filter is untouched
and nothing is cleared or filtered.

## Run (owner only, physical GPU)

The test creates its own hidden, never-activated window and must run on a
physical GPU. Never run it under WARP, never from the game, never as part
of an engine build. From PowerShell 7 (PS7) at the checkout root:

```powershell
cl /nologo /W4 /WX /DNOMINMAX /std:c++20 /EHsc `
  tools\renderer_research\native12\lifetime_test.cpp `
  /Fo$env:TEMP\r5lifetest\ /Fe$env:TEMP\r5lifetest\lifetime_test.exe `
  /link d3d12.lib dxgi.lib dxguid.lib d3dcompiler.lib user32.lib
& "$env:TEMP\r5lifetest\lifetime_test.exe"
```

Exit 0 on pass; nonzero on any failed assertion, `HRESULT`, timeout,
device removal, info-queue warning/error/discard, or live-object fault.
Stdout is unbuffered (`setvbuf` `_IONBF` in `main`), so progress lines
survive a crash under a debugger. No T3 GPU mutex is implemented in the C++
itself; the owner serialises GPU runs externally.

## Expected output

Compact lines: `ADAPTER` (hardware=1), `DRAW` (PSO cache size 1, 1 hit),
per-era `SIZE`, `PENDING` (3 incomplete at each drain), `DRAIN`
(ring/probe/draw verified deltas, repeat stable), `COUNTS` (submitted,
ring/probe/draw verified, draws, uploads, tables, epochs, presented,
occluded — `presented` is cumulative 5/10/15 across eras, 15 at shutdown),
`RESIZE` (dims asserted), `INFO` (errors=0 warnings=0
discarded=0), `LIVE` (parsed `LIVE_OBJECT_SUMMARY` plus the allowed
`LIVE_DEVICE` from the info queue; any other `LIVE_*` device child fails
the run — never a silent pass; the report is requested with
`D3D12_RLDO_SUMMARY | D3D12_RLDO_DETAIL`, since `DETAIL` alone never emits
the summary), `SHUTDOWN` (submitted, ring/probe/draw
verified, draws, last signal vs final completed fence, cumulative
evidence), `RESULT`. Shutdown asserts measured books only:
`ring.verified() == submitted == probe.verified() == probe.tables()`,
`draw.verified() == ring.verified()`, `draw.draws() == submitted`,
`uploads == 3 * epochs`, final completed fence past the last signal.

## Limits

Compile/link verified with MSVC `/std:c++20 /EHsc /DNOMINMAX /W4 /WX`,
zero warnings. Not executed here: GPU/device execution is owner-run on a
physical GPU (all GPU launches left to the owner). Live-child evidence is
parsed from the info queue: the `LIVE_OBJECT_SUMMARY` must be present
(nonvacuous) and only `LIVE_DEVICE` may remain; the automated fail-closed
checks are that parse plus the release checklist (every owned child reset,
including `c.device.Reset() == 0` — the remaining refcount after the last
release) and the zero-message info-queue gate. No messages are suppressed.
