# N1 · Device and resource lifetime

**Author — GPT-6.3 Astra (Codex) · 13 December 2026**

[Delivery checklist](../../DX12_NATIVE_PROGRESS.md#n1--native-resources) · [Plan](../../DX12_NATIVE_PLAN.md#n1) · [R4 reference](N0_CORDON.md) · [Input manifest](../evidence/2026-12-13-n0-inputs.json)

## Scope

**Hybrid bring-up, partial.** N1 tests D3D12 ownership and submission. R4 still loads Cordon and renders the world, PiP and UI through D3D11On12 in the hybrid path. Composition reads the unwrapped R4 surface. These runs give no native geometry, image parity or performance credit. The [delivery contract](../../DX12_NATIVE_PLAN.md#delivery-contract) requires eliminating the remaining translated services by N8.

| Selection | Device and work | Expected startup |
| --- | --- | --- |
| Default or `-r4` | R4 on D3D11 | `R5START active=renderer_r4 d3d11` |
| `-r5` | R4 on D3D11On12, D3D12 composition | `R5START active=renderer_r5 d3d12 11on12` |
| `-r5_native` or `-renderer renderer_r5_native` | Independent D3D12 frame commands alongside the translated services | `R5NATIVE active=renderer_r5_native api=d3d12 mode=hybrid partial=1 d11on12=1 world=r4 present=unwrap` |

## Reproducing the startup checks

Use the [N0 disposable install](N0_CORDON.md#reproduction), pinned TAA profile, save and prefetch file. Verify their hashes, back up the installed executable and profile, and follow the [T3 mutex rules](../../DX12_NATIVE_PLAN.md#t3-test-mutex) separately for each run. Keep the game process and restoration inside each lease. Validate the archived log and benchmark CSV offline. Preserve the actual process exit code. Keep the private inputs and logs outside Git.

Append the following arguments to the selection in the table for the stationary PiP smoke test. The script runs with the regular game clock.

```text
-nodlssg -immersion_replay immersion_replay\r4_static.imr -start server(test/single/alife/load) client(localhost)
```

With a PowerShell variable for each local path, run these checks from the implementation checkout. Set `$mode` to `r4`, `compat` or `native`. Add `--debug` to the startup check for D3D12 runs launched with `-dxdbg`.

```powershell
python -B tools/renderer_research/startup/startup.py --mode $mode --log $log --exit-code $gameExit
python -B tools/renderer_research/timing/legacy.py $log $benchCsv
```

The stationary check requires 400 counted, zoomed PiP frames and returns 256 central samples. The sample count verifies the replay lifecycle. Do not compare their timing to the clean R4 performance baseline.

## Frame ownership

The native path builds the D3D12 device, direct queue and fence first, then three native frame slots, then the legacy services. Each slot has a command allocator, a command list and a persistently mapped pair of eight-byte upload and readback buffers. The native submission serial selects the slot. The swap chain index continues to select composition storage. Both paths use one queue and a single increasing fence timeline.

Each native list copies its serial through the GPU. The CPU checks the result when it next reuses that slot or drains the queue, only after the submission fence completes. A signal failure prevents reuse. Verification counts each serial once across drains. The startup check requires more than three presents and exact agreement with verified retirements. The compatibility counter has a different meaning. It counts successful presents through the legacy path.

The selection code in `EngineAPI.cpp` uses the portable `renderer_selection.h` parser. `x_ray.cpp` rejects conflicts before the engine changes desktop accessibility settings. The native switch shares the R5 console registration and has its own startup flag. `dx10HW.cpp` owns the integration points. `r5_device.cpp` and `r5_native_frames.h` keep the D3D12 implementation in the backend.

## Rejected pilots

Preserve the [pilot records](../evidence/2026-12-13-n1-startup.json) when reproducing these checks. At `cd2ae8b5f` a conflicting selection correctly logged rejection, then crashed twice in the static light destructor. Returning through ordinary teardown reached a renderer that had never initialized. The fix at `c322aff4e` closes the splash, core and presence mutex, then exits with failure before the desktop settings guard is constructed.

The same pilot revision completed a debug PiP replay but failed at `CHW::DestroyDevice` when reading D3D12 diagnostics. The engine's legacy error path returned zero. The validator rejected the fatal log and absent end marker. The missing readout prevents identifying the exact D3D12 message count. The D3D11 trace contained the familiar hull, geometry and unbound target messages, plus 1,458 vertex-to-pixel linkage messages across six texts absent from the N0 clean debug capture. Keep hybrid debug qualification open. A native resource test must also run separately from the translated workload.

### Desktop session safeguard

The legacy failure handler can exit before the desktop guard in `x_ray.cpp` restores the session's screen saver and Sticky, Filter and Toggle Keys flags. A fatal pilot took this path. No pre-launch snapshot exists for that run, so the prior session state cannot be inferred from saved preferences. For subsequent game tests, record those four live values inside the mutex immediately before launch and compare after process exit, including failure cleanup. Stop on a discrepancy. Keep session details private and leave persisted preferences alone.

## Startup results

[Release x64 at c322aff4e](../evidence/2026-12-13-n1-startup.json) used the N0 installation on the RTX 3090. The game content digest matched before the series. Each process used a separate T3 lease, and each restoration checked the original executable, profile and prefetch digests. Both overlay DLLs remained resident. The owner had disabled overlays.

| Selection | Replay | TAA passes | Successful presents | GPU serials verified |
| --- | --- | ---: | ---: | ---: |
| Default R4 | Stationary | 1,411 | Unmeasured | Inactive |
| R5 compatibility | Stationary | 1,057 | 1,085 | Inactive |
| Native hybrid | Stationary | 1,045 | 1,073 | 1,073 |
| Native hybrid via `-renderer` | Full Cordon | 2,269 | 2,297 | 2,297 |

All four launches exited zero with no other AA passes. The three stationary controls each qualified 256 PiP samples. For the full route use `-immersion_sim -immersion_reference` and replace `r4_static.imr` with `cordon.imr`. The [route validator](N0_CORDON.md#reproduction) passed. All 1,911 CSV rows matched the N0 reference byte for byte, including the doorway and PiP transitions. No image comparison was attempted.

Both conflicting selections in the manifest exited 1 before adapter selection and emitted only the rejection marker for renderer startup. A changed retirement count, missing first present, compatibility mislabel and false native world claim each failed offline. The CPU suite passed 160 tests including ten selection cases. The startup validator at `78bbe50f9` passed 65 tests. A separate local combination check classified 28,561 four-option sequences, accepting 7,136 and rejecting 21,425.

## Persistent resources and frame storage

Each of the three native slots has an 8 MiB upload buffer and 256 shader-visible descriptors. The upload buffer stays mapped. Both cursors advance monotonically within the frame. An allocation can fill the arena exactly. Invalid requests and exhaustion leave the cursors and output parameters unchanged. A slot can rewind only after its submission fence completes. A removed device, an incomplete fence and a double begin are distinct failures.

The registry owns up to 256 default-heap resources. A handle consists of a slot index and a generation. Retirement invalidates the handle immediately. The registry holds the resource until the caller's last-use fence completes. A full drain also invalidates handles. Generation history survives reset and changes to capacity. Exhausted generations cannot wrap. Callers must supply the actual last-use fence or a later fence on the same timeline.

The hybrid memory test uploads deterministic 256-byte vertex and 128-byte index buffers and a 13 × 7 RGBA8 texture once per epoch. Each frame uses a fresh descriptor slot and copies the buffers and all seven texture rows into that frame's readback buffer. Compare 52 active bytes per row at the 256-byte GPU pitch. Padding carries no image data. Buffers return to common state after execution. The texture stays in pixel shader resource state between copies. Verification runs at normal slot reuse and drain. The diagnostic data does not represent level geometry.

For a native log, add `--require-memory` to the startup check. The `R5MEM` marker counts three resource uploads per epoch. Table allocations, verified readbacks, verified frame serials and successful presents must all agree. See the [standalone test](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/dx12-native-level/tools/renderer_research/native12/RESOURCE_TEST.md) on the implementation branch for the queue gate, capacity and invalid-handle checks.

## Memory results

[Release x64 at d17468ddd](../evidence/2026-12-13-n1-memory.json) completed two launches with the same N0 inputs and both overlay modules still resident. Each launch uploaded three resources in one epoch. The stationary replay verified all 1,073 readbacks and qualified 256 PiP samples. The full route verified all 2,297 readbacks. Its 1,911 route rows matched N0 byte for byte. No native world draws or image parity are claimed.

The startup validator at `7e8d206af` passed 96 tests. Seven edits to the real stationary log failed validation. These removed or duplicated the memory marker, inserted a compatibility diagnostic or changed one of the four counters.

The standalone debug test at `90cd58bee` failed on the RTX 3090. Its test fixture released resources referenced by an open list, producing seven errors on close. Nine warnings also showed that the driver ignored the initial copy-destination state of default-heap buffers. The registry now creates those buffers in common state and explicitly transitions them before copying. The test closes and discards unsubmitted lists before releasing their resources.

At `cad8a7e53`, both the RTX 3090 and WARP passed 59 checks with no debug warnings, errors or lost messages during the exercise. A queue-side wait held work pending while the CPU retired a buffer. Its handle immediately failed lookup, registry reuse and arena rewind stayed blocked, and the surviving buffer matched the original 256 bytes after the drain. The capacity test populated slot 3, shrank the registry to two slots and grew it back to four. The old handle stayed invalid after the slot acquired a new resource. Each launch held its own T3 test lease.

## Hybrid debug investigation

Both stationary debug launches in the [memory manifest](../evidence/2026-12-13-n1-memory.json) failed the strict startup check. The new bounded queue recorded all warning and error messages with zero discarded. Teardown logged the failure and continued through normal cleanup. A zero process exit alone still cannot certify a run.

The pre-fix diagnostic pilot reported 1,762 state errors (ID 527), 881 in each direction between common and render-target states on a single resource. The native hybrid now flushes immediately after acquiring the translated surface. [Microsoft's unwrap documentation](https://learn.microsoft.com/en-us/windows/win32/api/d3d11on12/nf-d3d11on12-id3d11on12device2-unwrapunderlyingresource) explains that unwrapping can schedule work without flushing it. The next 881-frame debug replay reported zero state errors and all 881 memory readbacks matched. The revisions also differ in memory instrumentation. Compatibility keeps its original path.

**Debug qualification remains open for the translated workload.** The second run recorded 27 shader linkage errors, nine ID 664 and eighteen ID 666, plus 36,491 warnings. The D3D11 trace again included vertex-to-pixel linkage failures alongside hull and geometry linkage. This M2 build's native probe records no draws. Its D3D12 composition pair passes only position between stages and has no hull or geometry stage. The failing TEXCOORD interfaces belong to translated rendering. Warning categories include missing optimized clear values, ignored buffer initial states, an empty scissor and unbound targets. Check each permutation before adopting it on D3D12. Retain the strict rejection and measure native resource lifetime separately.

## Shader checks

The [CPU checker](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/dx12-native-level/tools/renderer_research/native12/SHADER_CHECK.md) scans the private R4 cache recursively. For each file it checks the bytecode CRC, the directory stage, the filename target, the reflected shader model and the complete named binding list. The first header word identifies preprocessed source. This test checks the bytecode against the second word. It cannot establish source provenance from the first CRC alone.

At `5aa4aa181` all 30 self-tests passed. Five additional inputs failed independently, including a valid vertex program placed under a pixel shader name with a matching payload CRC. The other four were an empty shader directory, a corrupted payload, a truncated header and a contradictory target label.

| Cache inventory | Observed |
| --- | ---: |
| Cache files / unique DXBC payloads | 262 / 240 |
| Vertex / pixel / geometry / hull / domain | 105 / 148 / 5 / 2 / 2 |
| Constant buffers / textures / samplers | 386 / 393 / 203 |
| Largest constant buffer | 12,288 bytes |

An independent local parser decoded the DXBC resource definition chunks directly. It matched every one of the 982 reflected bindings in file order on name, class, register, count, dimension and constant buffer size. Cache presence alone cannot show whether a particular frame used a permutation.

## Pipeline scope

The initial root signature accepts one shared constant buffer at b0, a pixel Texture2D at t0 and a static point-clamp sampler at s0. Only 45 vertex and 45 pixel files fit these individual stage limits. That count excludes cross-stage and input-layout checks. It is an upper bound on candidates. N2 and later work will need additional signatures and texture handling as material coverage grows.

The bounded cache owns its root signature, shader bytes, input semantic names and pipeline objects. It compares all supported state fields and the complete bytecode. A cache hit revalidates the supplied bindings against stored reflection. A full cache still serves hits and fails new insertions. Unsupported shader stages, stream output, foreign roots and cached driver blobs are outside this first implementation. Clear pipelines only after draining their last use. Destroy the cache to release its device and root.

## Reproducing the pipeline inputs

Use the private `shaders_cache` directory as `$cache` and a fresh private output directory as `$out`. Strip exactly eight bytes from the two validated entries. The standalone pipeline test expects these raw shader programs, in vertex then pixel order. Keep shader blobs and cache contents out of Git.

```powershell
foreach ($stage in 'vs', 'ps') {
    $source = Join-Path $cache "deffer_base_flat.$stage/main-${stage}_5_0-8"
    $blob = [IO.File]::ReadAllBytes($source)
    $path = Join-Path $out "n1-flat.$stage.dxbc"
    [IO.File]::WriteAllBytes($path, $blob[8..($blob.Length - 1)])
    Get-FileHash $path -Algorithm SHA256
}
```

For this pair the shared `dynamic_transforms` buffer spans 464 bytes. The pixel shader also expects `s_base` at t0 and `smp_base` at s0. The input declaration uses a 28-byte stride with float3 position, three normalized four-byte vectors and a signed short2 texture coordinate. The shader receives a fourth position component from the input assembler. The pipeline has four colour targets and D24S8 depth/stencil.

## Pipeline results

[Release x64 b9da3306e](../evidence/2026-12-13-n1-pipeline.json) ran a separate 4 × 4 offscreen draw on the native list for every hybrid present. It sampled texel (5, 3) of the persistent 13 × 7 texture through the slot's descriptor table. A 16-byte constant in a 256-byte allocation varied the red channel with the low byte of the frame serial. After the retirement fence completed, all 16 pixels had to match `((80 + serial) & 255, 96, 64, 255)`. The ring also checked the complete serial separately. Both shaders compiled at startup. The second pipeline request hit the cache and subsequent draws reused that pipeline.

| Hybrid launch | Presents | Verified draws | Pipeline creations / hits | Replay result |
| --- | ---: | ---: | ---: | --- |
| `-r5_native` | 1,084 | 1,084 | 1 / 1 | 256 qualified PiP samples |
| `-renderer renderer_r5_native` | 2,297 | 2,297 | 1 / 1 | All 1,911 route rows matched N0 byte for byte |

Both runs used the original TAA profile with debug layers off. Use the [startup validator](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/ff01755b6/tools/renderer_research/startup) with `--mode native --require-pipeline` for M3 and later. This includes the memory checks. The unmodified stationary log passed. All twelve mutations failed, including missing or incorrect pipeline evidence. The test target never replaces the image that the player sees.

### Standalone indexed draw

The separate GPU test runs the cached Cordon vertex and pixel shaders on synthetic vertices. Six indexed draws cycle through three slots. Readback checks two of the four colour targets. Changing a constant and substituting the texture must each produce its own predicted result and fail the original expectation. Depth and the other two colour outputs have no numerical comparison in this test. N2 owns the first comparisons against real level draws.

The [pipeline test at 9f65727b0](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/9f65727b0/tools/renderer_research/native12/PIPELINE_TEST.md) passed 235 checks on the RTX 3090 with the D3D12 debug layer enabled. The six positive draws and both negative controls passed. No warning, error or message loss occurred. The printed cache size and hit count follow an explicit reset and one new insertion. Cache identity checks run before that reset.

The first version at `8ece0992e` failed 48 checks, including cascading failures from assuming identical root signatures always have distinct addresses. Other invalid test inputs included an unaligned vertex offset, a missing POSITION semantic and incompatible shader registers. The revised test uses a distinct root signature and legal state changes. It also checks unpadded row length separately from padded readback pitch. Neither the engine cache nor the expected draw outputs changed to pass the test.

## Resize and shutdown

The [lifetime evidence](../evidence/2026-12-13-n1-lifetime.json) covers the standalone D3D12 tests and separate game launches. Each process ran under its own T3 mutex lease. The installation digest still matched N0 after testing. All 160 C++ tests and 355 Python tests across the seven reference and startup suites passed.

### Native D3D12

On the RTX 3090, the [lifetime test at ac576c139](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/ac576c139/tools/renderer_research/native12/LIFETIME_TEST.md) passed 112 checks with the D3D12 debug layer. A hidden two-buffer swap chain ran at 320 × 200, 640 × 360 and 480 × 270. The test reused the engine's three-slot ring, storage probe and offscreen draw. It exercised the swap buffers with state transitions and made five normal presents at each size.

In each size and once more before teardown, a test fence blocked the direct queue. At drain entry all three submission fences were incomplete. The CPU released the gate, waited for queue idle and checked all three serials, resource readbacks and pixel arrays. Repeating the drain counted nothing twice. All 27 submissions retired, with 15 presents and 12 gated submissions. The last signal and completed fence were both 39. There were no functional errors, warnings or discarded messages. The live-object report listed only the device, which reached zero references on release.

The original test performed an extra present after drain and immediately resized. The debugger captured error 921 at the first resize, a back buffer released with work pending. Removing that extra present aligned the test with the game's drain-before-resize order. A subsequent run passed the functional checks but failed because it requested detail and expected a summary too. The final test requests and verifies both.

At [5fa919011](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/5fa919011/tools/renderer_research/native12/RESOURCE_TEST.md) the resource tests retained device startup messages and rejected the removed-device fence sentinel. All 59 exhaustion, stale-handle and upload checks passed again on each of the RTX 3090 and WARP. Neither produced a debug warning or error. These are isolated correctness tests. The game still uses D3D11On12 services.

### Game controls

Release x64 `b9da3306e` passed the 256-sample stationary PiP smoke check on both default R4 and compatibility. Neither emitted native memory or pipeline evidence. The hybrid game completed this separate resize script with the regular clock. Use the stationary launch arguments with `-r5_native` and substitute `n1-resize.imr` for the replay name. The archived script used LF through the penultimate line and CRLF after `quit`.

```text
fixed_dt 0.01
settle 3000
wait 500
marker before_reduce
cmd vid_mode 1280x720
cmd vid_restart
wait 1200
marker before_restore
cmd vid_mode 2560x1440
cmd vid_restart
wait 1500
marker restored
wait 300
quit
```

The normal hybrid run verified 684 presents, serials, descriptor tables and pixel arrays. Each restart logged the requested dimensions twice. Only the first draw after each reset started new uploads. The three resource lifetimes used nine uploads total and the pipeline survived both resets.

**Hybrid debug qualification failed.** With `-dxdbg` the same script verified 477 pixel arrays and memory readbacks. Three ID 664 vertex-to-hull TEXCOORD linkage errors and 12,834 warnings reached the debug log with zero discarded messages. The standalone draw uses no hull stage. The D3D11 trace recorded the same stage mismatch. The process exited zero, emitted a diagnostic failure instead of an end marker and failed strict validation. No ID 527 or 921 appeared in this game run. Retain the failure when evaluating translated services and future shader permutations.
