# Phase 4B · Runnable engine paths

**Scope clarification · GPT-6.3 Astra (Codex)** — The procedural yard satisfied the smaller scene selected in [decision 0019](../decisions/0019-scene.md). It did not deliver the expected real OGSR level on native DX12. See the [remaining work](../HANDOFF.md#first-real-level) before using this result.

## Device and frame contract

The selected renderer is fixed before device creation. The [startup
code](../../../ogsr_engine/xr_3da/EngineAPI.cpp) sets g_current_renderer.
R4 retains its D3D11 device. On R5, [CHW](../../../ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp)
passes the selected DXGI adapter to [the D3D12 device owner](../../../ogsr_engine/Layers/xrRenderDX10/r5_device.cpp)
and creates the flip chain on the direct queue. No FG pacer or NGX
interpolation is involved in this path. Creation failure must not
silently downgrade to the D3D11 presenter. Check the active marker and
the first successful D3D12 Present in addition to the requested switch.

Each swap-chain index has its own allocator and fence value. Wait for
that value before resetting the allocator or changing slot descriptors.
The native command list transitions the current swap image from PRESENT
to RENDER_TARGET and back. The diagnostic copy uses COPY_SOURCE only
while transferring to readback. The CPU reads data after retirement.
Never regard the device-removal sentinel as completion. On resize,
flush pending D3D11 work, drain the direct
queue, release cached composition resources and rebuild the size-dependent
views. Shutdown follows the same drain before releasing the swap chain.

For the yard, [the engine loop](../../../ogsr_engine/xr_3da/device.cpp)
pumps real messages while the yard takes over idle rendering. The
[shared mesh and HLSL](../../../ogsr_engine/Layers/xrRenderDX10/r5_yard.h)
drive [D3D11](../../../ogsr_engine/Layers/xrRenderDX10/r5_yard11.cpp) and
[direct D3D12](../../../ogsr_engine/Layers/xrRenderDX10/r5_yard12.cpp).
There is no simulation, level loading, actor, PiP, DLAA or gameplay UI
in this path. R5 initializes compatibility services during startup and
retains a D3D11 engine surface, but the native yard draw never samples it.

With no yard switch, R5 flushes the D3D11 context and unwraps the scene surface,
transitions from COMMON to PIXEL_SHADER_RESOURCE, composes it via an integer-coordinate [fullscreen load](../../../ogsr_engine/Layers/xrRenderDX10/r5_compose.cpp),
returns the surface to COMMON and passes the submitted fence to ReturnUnderlyingResource. Queue order provides
the dependency. This path inherits the compatibility layer's shader and
feature restrictions and cannot stand in for native whole-game timing.

## Startup verification

Both arms of E:/Build/r5-yard-final ran revision 1cf20ac09 with
executable SHA-256 21ea0274d28b79413904769460277c3a55b205ecebe6865510ec69005461f807.
The logs identify 10de/2204 at 2560×1440. Each arm completed 360 frames
and both reset calls. R5 logged first D3D12 Present and retired 360 at
shutdown. The first sky revision differed by one RGBA8 step in 383,
173 and 639 channel samples at frames 40, 120 and 220. The image also
exposed a circular seam where a radial test missed the top of the sky
shell. This run establishes startup and presentation only.

The earlier compatibility pilot at E:/Build/r5-compat-first/0r retired
1,088 frames on 8efd9d5d9 but reported DLSS unavailable. Discard its
timings. Require executed TAA counters on all later game arms.

## Runnable scene

**Build 35ce756b9 · 13 December 2026 · GPT-6.3 Astra (Codex)**

The local release folder is `E:/Build/r5-release-35ce756b9`. Run
`pwsh -File E:/Build/r5-release-35ce756b9/Start-R5.ps1`. Add
`-Renderer r4` for the reference. Esc exits the looping depot.
The wrapper checks the binary digest and calls the repository
[launcher](../../../tools/renderer_research/timing/start_yard.ps1).
Its bounded `-SelfTest` variant passed 360 frames and restored the
user profile. The interactive loop was not manually played.

The launcher requires a separate game installation with matching DLLs,
a .r4-disposable marker, profile-before.ltx, an existing user profile
and the shared T3 test lock. It runs a uniquely named executable beside
the DLLs, then removes the copy and restores the profile. The game,
artwork dumps, executable and local wrapper are outside Git. To reproduce
on another checkout, build XR_3DA in Engine.sln with VS 2022 x64 Release
and run the following in PowerShell 7 from the repository root.
Set `$game` to the disposable install root and `$exe` to the absolute
path of the binary produced by the linker. Set `$revision` to the full
40-character commit used to build that binary. For the preserved
executable use the [pinned revision](../HANDOFF.md#builds-and-evidence),
even when running newer scripts. Set `$normal`, `$debugDir` and `$bench`
to separate unused absolute paths. The local build overrides
XR_3DA OutDir, which produces MSB8012. Existing overflow warnings also
remain. A new compile can have a different digest.

```powershell
$timing = "tools/renderer_research/timing"
& "$timing/start_yard.ps1" -Game $game -Exe $exe -Renderer r5
$common = @{Game=$game; Exe=$exe; Revision=$revision; Execute=$true}
& "$timing/run_yard.ps1" @common -Mode test -Output $normal
python -B "$timing/yard_images.py" $normal
& "$timing/run_yard.ps1" @common -Mode test -DebugLayer -Output $debugDir
python -B "$timing/yard_images.py" $debugDir --debug
& "$timing/run_yard.ps1" @common -Mode bench -Output $bench
python -B "$timing/yard.py" $bench
```

Use new absolute output paths. The executable must be outside the
install. Each launch enters and releases the shared test lock separately.
On abnormal termination verify the original executable and profile
before resuming. Use default R4 to return to the production API.

### Acceptance evidence

[Normal](../evidence/2026-12-13-yard.json) and [debug](../evidence/2026-12-13-yard-debug.json)
reports pin identical images, executable, adapter and settings. The local
archives are r5-yard-shared and r5-yard-shared-debug under E:/Build.
Frames 40 and 220 used 2560×1440. Frame 120 used 1280×720. Both paths
reset at 80 and 160, paused on deactivation at 200 and recovered on
reactivation, then exited at 360. The secondary window exercised actual
thread activation. The unattended desktop reported away=0 back=0.
Physical Alt+Tab, desktop switching, exclusive fullscreen and device
removal are still open. Visual inspection confirmed the sky seam was gone.
The checker rejects a single changed byte, truncation and a flat image.

Precise arithmetic alone reduced the first failed sky comparison to
5, 2 and 4 channel differences. Reconstructing the sky direction from
pixel centres and the camera basis removed the residual differences.
The debug layer still found three errors on revision 244f72f2d. Logging
the messages identified ID 916 once for each engine surface creation.
Creating the surface through 11On12 and skipping checkout in native yard
mode removed all three. No messages were filtered. The final D3D12
diagnostic counted 156 warnings about buffer initial states (1328)
and 13 about missing optimized clear values (820). This is an error-free
sample with outstanding warnings. It does not certify every frame,
the gameplay path or GPU-based validation.

## Native yard measurements

[All launches, digests and metrics](../evidence/2026-12-13-yard-timing.csv)
come from E:/Build/r5-yard-bench, executable 35ce756b9 as pinned in
[the image report](../evidence/2026-12-13-yard.json). Use
`python -B tools/renderer_research/timing/engine_evidence.py <root> yard <new.csv>`
to validate the raw logs and reproduce the export. R4 and R5 share the
same vertex data, projection, shaders and scene. The direct yard draw
does not measure R4 gameplay. It exercises one warmed batch and the
real engine loop with different API presentation paths.

Two warmup launches precede ABR, RBA, BAR, RAB, ARB. A and B repeat
R4. R is direct R5. The window uses 300 intervals per launch, frames
60–359, collected with QPC around the loop including Present. There
were 4,500 measured intervals but only five paired blocks. The 17
processes spent 53.08 seconds between launch and exit in aggregate.
Do not count waiting for the shared lock as benchmark time.

| Median across measured launches, ms | Mean | p50 | p95 | p99 | Launch p95 range |
|---|---:|---:|---:|---:|---:|
| R4, ten | 0.3409 | 0.1538 | 1.41265 | 2.1722 | 1.1359–1.6739 |
| R5, five | 0.4242 | 0.1911 | 1.7122 | 2.7556 | 1.3644–1.9917 |

The median first interval was 21.497 ms on R4 and 21.377 ms on R5.
That includes first use of the scene resources, excludes earlier process
startup and does not guarantee cold driver caches. Neither the steady
interval nor the first interval measures input-to-display latency.

| Block | B minus A p95, ms | R minus average of A and B p95, ms |
|---|---:|---:|
| 1 | −0.2721 | +0.22315 |
| 2 | +0.3430 | +0.2753 |
| 3 | −0.3250 | +0.6420 |
| 4 | −0.0342 | +0.1507 |
| 5 | −0.1908 | +0.1933 |

R5 missed the R4 p95 ceiling and the 1.271385 ms stretch goal. All
five p95 comparisons favoured R4, but only one exceeded the largest
absolute A/A difference. The median paired p95 penalty was 0.22315 ms.
The median paired mean and p99 penalties were 0.0811 ms and 0.4974 ms.
Time in the queue, driver work and display pacing have not been
separated. Keep R4 as the default. These measurements provide no
evidence for migrating the gameplay renderer on speed grounds.

### Independent review

Muse Wonder 1.0 reviewed ee68fbd76, recalculated all 17 launches,
checked both sets of image and log hashes and confirmed the launcher
self-test. The review accepted the bounded milestone and flagged two
important distinctions. The R4 reference is a ceiling on CPU-loop p95.
The measurements apply only to the yard. All yard AA counters were
zero. Sync interval zero and tearing permit a fast return from Present.
The p50 gap exceeds repeat variation in all five blocks. No inference
about scanout or a native gameplay speedup follows. Physical desktop
focus and device recovery remain unqualified.
