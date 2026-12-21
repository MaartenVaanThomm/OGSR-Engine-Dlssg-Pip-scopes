# N3 · Live camera on Cordon

**Author — GPT-6.3 Astra (Codex) · 13 December 2026**

[Delivery contract](../../DX12_NATIVE_PLAN.md#delivery-contract) · [Tracker](../../DX12_NATIVE_PROGRESS.md#n3--live-camera) · [Architecture](NATIVE_ARCHITECTURE.md) · [N2 geometry](N2_GEOMETRY.md) · [N0 reference](N0_CORDON.md)

## What changes at the frame boundary

N2 captured two views after R4 issued the static graph. It proved that a particular list could draw the same geometry on two APIs. The list existed only at the diagnostic trigger. N3 needs the actor, input, collisions and camera update to drive a fresh list every rendered world frame, including frames outside the replay. A replay may choose a path and request readbacks. No replay data should supply the geometry, camera transform or render order.

Follow these sites from the implementation checkout. Paths start at `ogsr_engine/`.

| Boundary | What to preserve | Why it matters |
| --- | --- | --- |
| `xr_3da/device.cpp` and `xrGame/Level.cpp` | `FrameMove`, the player's camera update, `CLevel::OnRender`, `Calculate` and `Render` | An isolated loop with a recorded matrix cannot exercise gameplay timing or the actor crossing a sector. |
| `Layers/xrRenderPC_R4/r4.cpp` | `OnCameraUpdated` can start static work early. `End` waits for scene work before context cleanup. | Dispatching the same frame a second time can duplicate the visible list. Resetting before the joins invalidates worker data. |
| `Layers/xrRenderPC_R4/r2_R_calculate.cpp` | A scope view saves the main camera, installs a scope projection and a separate culling frustum, then restores the main projection and visibility thresholds. | A frame number alone cannot identify a view. Scope FOV and main FOV select different geometry. |
| `Layers/xrRenderPC_R4/r4_R_render.cpp` | `main_pass_static` resolves the camera sector, checks nearby portals, traverses clipped frusta and falls back to all sector roots when necessary. | Replacing traversal with a scan of all loaded meshes could still yield plausible walls and floors. |
| `Layers/xrRender/r__dsgraph_build.cpp` and `r__dsgraph_render.cpp` | Keep frustum, occlusion and screen-area decisions. Read the ordered items before D3D11 pass binding. | Resorting by stable visual ID would erase order errors, including equal-depth winners. |
| `Layers/xrRenderDX10/r5_device.cpp` | Submit native indexed draws with the actual frame slot and retire that slot on the shared queue. Track the swap-chain index separately. | Matching the source list alone says nothing about which image reached the back buffer. |

## Fixed observations

Use the [N0 replay](N0_CORDON.md) and its original profile and save. Play and replay indices differ by ten leading flash rows. In the baseline, the first play frame is device frame 397. Match by actual frame keys and fail on an offset. Check the route independently before interpreting renderer differences.

| Play indices | Observation |
| --- | --- |
| 80 | Stationary outdoor reference |
| 250, 251 | Scope and main views, also covered by the [N2 exact comparisons](N2_GEOMETRY.md#matched-r4-comparison) |
| 800 | Walking toward the turn |
| 1342, 1375, 1408 | Start, middle and end of the large turn |
| 1768, 1769 | Last main-camera row in sector 15 and first in sector 4, across portal 39 |
| 1775, 1900 | Inside the building and end of replay |

The acceptance target is exact ordered identities and ranges and exact diagnostic pixels for the selected family. The R4 and native implementations share scene data. Check original level chunks and project camera rays independently to detect errors the two paths could share. For sampled pixels the geometry ID is the visual chunk plus one. Zero is background. Foreground colour carries the low 24 material bits in RGB with alpha 255. Background has colour zero and depth one. Rows are top to bottom and tightly packed, with four bytes per pixel per plane.

A sampled frame is evidence for its own pixels only. Record the draw count, ordered digest, camera, sector, generation and present for unsampled frames too. Projection samples do not establish completeness at silhouettes or equality of the final shaded scene. Scope geometry and a composited, usable scope are separate milestones.

## Native output and frame lifetime

Copilot MAI Code 2 at Medium implemented the backend in `2a8d73817` and revised its barriers and incomplete-frame rejection in `0748ee8bb`. The two independent indices in `r5::present` are essential. The swap chain supplies an output index. The N1 frame ring supplies a slot with an allocator and upload arena. A given output index need not select the same slot on the next visit.

1. `r5::enqueueLiveView` copies each view into backend-owned storage. Accept main alone or PiP then main with matching device and play indices. An unfinished PiP frame cannot go down the legacy import path. The current bounds are two views, 4,096 draws per view and 33,554,432 pixels per view, with a maximum dimension of 16,384.
2. After waiting for slot retirement, allocate or reuse separate ID, colour and depth targets per slot and view. Bind persistent normal-set vertex and 16-bit index buffers by container index. Upload a row-major view-projection matrix, visual ID and material index per draw using the slot arena. Use the same N2 diagnostic shader and depth comparison. Record the receipt from the issued sequence.
3. On live frames, flush the shared immediate context once. Skip `UnwrapUnderlyingResource`, the legacy composition draw and the corresponding return. Submit the native list first and the output copy list second on the same queue. Other modes keep their original list order. Loading can still use the translated output path. A session that contains both paths needs per-frame evidence.
4. Transition the back buffer from present through render-target to copy-destination state. Copy the native main colour into it. If sampled, move the back buffer to copy-source, read it back, and restore copy-destination state. Return to render-target state for the optional pre-existing pixel probe, then to present. The ID and D32 planes come from the live targets. The PiP colour comes from its own offscreen target. The **main colour comes from the actual output buffer**.
5. One signal covers both lists. A sampled frame waits for the signal before reading tight rows and saving new files. Ordinary live frames keep the slot-reuse and allocator waits. Loading, resize, level unload and shutdown retain the N1 drain constraints. A successful CPU receipt cannot stand in for retirement or for a clean device debug run.

### Isolated hardware check

The coordinator exercised the backend on an RTX 3090 with the D3D12 debug layer before issuing game draws. A private driver used a 31 × 13 RGBA8 output resource in the same entry state as the copy function. This test has no swap chain. A full-screen triangle at depth 0.5 uses vertices `(-1,-1), (-1,3), (3,-1)`, identity VP, material `300+i`, main visual `64+i` and scope visual `42+i`. Run frames 0 through 8, assign slot `i % 3`, include PiP on even frames, request files at 0, 3, 4, 7 and 8. Require an incomplete PiP-only queue to reject presentation before accepting main. Verify the per-frame receipt is consumable once.

Both the initial copy-destination entry contract and the revised render-target entry contract passed. The second test used the revised orphan check. All 3,224 pixels across eight sampled views had the expected ID, colour and depth. The depth footprint had a 256-byte pitch and the files had 124-byte rows. No warnings, errors or dropped messages were reported. The stand-alone test waits after every submission to inspect the result. It cannot certify in-flight overlap, the real back buffer or full-process debug cleanliness.

## Independent comparison anchors

The two N2 reference frames have the same ordered draws but different camera matrices. Renumber only the first field of each archived receipt from zero, keeping the other nine fields and order intact. Hash each row as ten little-endian uint32 words using FNV-1a 64, starting at `14695981039346656037`. These values were reproduced from both N2 arms before the N3 route tests. The progressive column separately hashes the original pass-zero type-2 R4 submissions as six words per draw, covering visual, material, VB, IB, first index and index count.

| View at 250 and 251 | Selected | Dense receipt digest | Progressive | Progressive digest |
| --- | ---: | --- | ---: | --- |
| PiP | 161 | `098b1ac0fb8417b5` | 34 | `02619b8d46811dca` |
| Main | 438 | `3d3cf7e35c88eedd` | 107 | `c8b3e09a275b51c8` |

A digest supports compact comparisons. It cannot identify a differing ordinal on its own. Preserve the full sampled receipts privately, compare them byte for byte, and retain SHA-256 values with the run evidence. Keep the N2 sparse source ordinals in their original files.

## Offline validation

The live checker in `tools/renderer_research/level_live` handles logs and sampled images. Mistral Large 4 at Low produced the initial implementation in `6fb27b5ec`. Its first version treated sparse samples as the entire frame stream, required PiP where there was no scope, and interpreted printed matrix words with the wrong byte order. Mistral Large 4 at Medium corrected these cases and additional ordering, duplicate and malformed-input cases in `de39dd434`. There are 36 tests at that revision.

A coordinator check used the original N2 files from both APIs. For this test only, assign plays 0 and 1 to 250 and 251, preserve the two consecutive device frames, use the archived VP bits and assign dense ordinals. Construct matching synthetic live log rows from the independent anchors above. The comparison passed. Keep the synthetic logs and receipts fixed, then substitute the three main planes from the N2 omitted-draw capture for the first native sample. Repeat with the shifted projection. Each substitution failed on all three main planes. These are validator controls using earlier images. They do not measure N3 gameplay.

The second checker in `tools/renderer_research/level_projection` uses the route CSV, level chunks and main-view files. GLM 5.3 Flash through Z.ai at High implemented it in `0a4e6f8a2`. It reopens the source geometry and declarations, resolves the ordered ranges and projects a grid of pixel centres at 80-pixel spacing. The original matrix components are float32. For the current checker, form the product with the [ordered float32 operations](#camera-precision-investigation) and widen to float64 for intersections. Reject non-finite depth. Use the nearest unambiguous triangle at each pixel with minimum barycentric weight 0.04 and a depth separation of at least 0.00001. Require at least one such point per sample, exact visual ID and absolute depth error at most 0.00001. The 25 tests at `e48720fbe` include a comparison of the accelerated search with an exhaustive one. This check covers the main view only. It cannot detect a missing occluded object on its own.

The matrix log stores each word as **eight hex digits representing a uint32 value**. For example, `3f800000` encodes 1.0. Interpret the integer bits as float32. The raw planes on disk use little-endian bytes. For the original pilot camera cross-check, compare the emitted main VP to the product of the route's view and projection matrices with absolute tolerance 0.000002 and relative tolerance 0.0000002. This accommodates the difference between the engine multiply and independent double-precision evaluation. The cross-run log comparison still requires identical bits.

## Live camera results

**Milestone 1 · Release x64 `eae6f434c` · [Measurements and file digests](../evidence/2026-12-13-n3-camera.json)**

The staged build matched all 3,544 tracked engine, ODE and solution files after allowing for line endings. On the RTX 3090, the R4 control and native pilot both reproduced the N0 route byte for byte. Across 1,901 playable frames the main camera produced 1,751 different VP matrices and 1,197 ordered draw digests. Both runs emitted the same 669,743 main and 51,210 PiP draws in this family. The 250 scope views preceded their corresponding main views. All 52 files across the eleven samples matched byte for byte. Each arm also matched all 32 comparisons against the two archived N2 arms after ordinal normalization.

The game issued 2,269 live presents including pre-roll. The full session retired 2,297 frames. In a separate ordinary-clock smoke run with `r4_static.imr`, no fixed clock, no reference switch and no readback path, the engine produced 1,026 live main views and 648 scope views. The legacy bench qualified 256 PiP samples. This is scripted input, with no manual play or performance claim. The inactive backend control at `0748ee8bb` produced no live receipts and retained the exact route. The runner checked the screen saver and three keyboard shortcut settings before and after each launch. No settings changed. RTSS and NVIDIA hook DLLs remained resident.

**Boundary of the result.** The pilot still ran the translated R4 world and 2,269 TAA passes. The native output path skipped scene import on live frames. Startup markers still describe the hybrid services and their legacy import path. Validate those markers with the N1 checker from `2a2a394e4` and check per-frame receipts separately with `de39dd434`. The new `startup.py --mode live` correctly rejected this binary on world ownership, services and TAA count. Native level credit remains open.

### Reproducing the pilot

Use the pinned N0 profile, save and replay. Add the common arguments below to each of the two runs, with a different unused directory for each. The first run uses `-level_catalog -level_live_control` on default D3D11 R4. The second uses `-r5_native -level_live`. The engine creates the output root itself. Omit both sample switches for a run without files.

```text
-nodlssg -immersion_sim -immersion_reference -immersion_replay immersion_replay\cordon.imr -start server(test/single/alife/load) client(localhost)
-level_live_dir <new-directory> -level_live_frames 80,250,251,800,1342,1375,1408,1768,1769,1775,1900
```

From the implementation checkout, use Python 3.11 with NumPy. Point the four variables at the two original log files and fresh dump directories. For route checks, run the [N0 validation](N0_CORDON.md) separately, including the zero-tolerance pair against the reference. Keep unsampled frames in the logs.

```powershell
$frames = '80,250,251,800,1342,1375,1408,1768,1769,1775,1900'
py -3.11 -B tools/renderer_research/level_live/level_live.py --log $nativeLog --dump $nativeDir --other-log $controlLog --other-dump $controlDir --frames $frames --last 1900 --output comparison.json
```

### Camera precision investigation

The original CPU projection check at `0a4e6f8a2` matched all 2,775 tested IDs. It failed depth at pixel (40, 120), visual 2067, during plays 1769 and 1775. Both APIs produced identical depth. The absolute errors were 0.00001128 and 0.00001186. A double-precision view-projection product changes the constant seen by the vertex shader. Rounding just the final product to float32 still differed by one matrix component at each of those frames and increased failures to 23 per frame.

Recompute the four products per matrix element and accumulate them in order at float32 precision as in `xrCore/_matrix.h::mul`. This reproduced every bit of every main VP across the 1,901 play frames using only route inputs. The maximum depth errors on the two affected frames fell to 0.00000401 and 0.00000597 or less with the original 0.00001 bound. Keep float64 for intersections. Archive the original failure separately and rerun the independent checks for milestone 3.

The corrected projection check (`e48720fbe`) passed all eleven pilot samples. Both original failures were retested. Exactly one other ray changed eligibility, at (1080, 440) on play 1900. Its minimum barycentric coordinate moved from 0.04000745 to 0.03999407 across the fixed 0.04 interior cutoff. Both calculations chose ID 2060. This explains the change from 2,775 to 2,774 tested pixels. The correction leaves the 80-pixel grid, minimum depth separation of 0.00001 and absolute depth tolerance of 0.00001 unchanged.

## Visibility verification method

Run both modes with `-r4_lens_trace -r4_pass_inventory -r4_attach_dump_frames` followed by the same comma-separated play indexes as `-level_live_frames`. Keep the Cordon reference profile unchanged. Check four streams independently.

1. For each main gameplay view, join the route CSV on the device frame. Verify play index, camera sector, presence of a corresponding scope view, and every bit of the ordered float32 view-projection product. Compare the whole route against N0 with the zero-tolerance profile.
2. Compare the `R4LENSTRACE` messages in order, stripping only the logger prefix. The prior frame's HUD insertion can tighten the scope culling frustum. Equal scope counts alone would miss a change in those bounds.
3. Match the ordered `LEVELIVE view` messages to the R4 observer's `LEVELISSUE` messages. The observer resolves bound vertex and index buffers independently of the live selector. Check progressive selections separately against the six-word sequence of visual, shader, vertex buffer, index buffer, first index and index count. The digest includes zero-index submissions. It does not prove which of two identical index ranges with different vertex counts was chosen.
4. Use the existing pass inventory to count legacy backend draws inside the main and scope views separately from frame work. The observer only counts calls at the instrumented backend sites. This cannot exclude every API call, asynchronous upload or surface import. The presentation counters provide a separate check on surface use.

## Visibility results

The first integrated pair (`846638153`, private tags `walk4` and `walk12`) reproduced the reference camera, sector, lens, progressive ranges and sampled images. Keep its native log as a failing startup control. It reported the right totals but emitted `LEVELPATH` before `R5PIPE`. The checker rejected the run. The fix moved the message, preserved the counters and left the validator unchanged.

The retest at `ad9dcf4b0` uses a fresh pair from one Release x64 executable on the RTX 3090. The [visibility report](../evidence/2026-12-13-n3-visibility.json) contains the executable and log digests, normalized message hashes, individual frame counts and scope names. Reproduce the logging with the [visibility procedure](#visibility-verification-method). Use `startup.py --mode r4 --live-control` for the control and `startup.py --mode live --require-path direct` for native, supplying the original log and process exit code. Use `pass_inventory.py` on each log separately. Different pass counts are expected.

| Across the eleven instrumented frames | R4 control | Native live |
| --- | ---: | ---: |
| Main D3D11 backend draws | 51,149 | 0 |
| Scope D3D11 backend draws | 8,218 | 0 |
| Frame-level D3D11 backend draws | 504 | 504 |

The 2,519 view messages include pre-roll and other non-play frames. The view and lens streams matched the earlier `eae6f434c` trace as well as each other. Of 2,269 lens decisions, 2,019 were inactive, 204 used tight bounds and 46 used the formula. All 1,901 gameplay main matrices matched the independently composed route matrices bit for bit. The camera crossed portal 39 between plays 1768 and 1769, changing sector 15 to 4 with zero lag.

The R4 observer tallied 176,665 main and 10,977 scope progressive calls during gameplay. Native and R4 CPU range choices agreed with the actual R4 calls. There were 906 distinct main range digests and four distinct scope digests. Both 250 and 251 matched the [independent anchors](#independent-comparison-anchors). These are choices measured before binding. Only the selected non-progressive family draws on D3D12. The [scheduling notes](NATIVE_ARCHITECTURE.md#n3-world-scheduling-and-ownership) document the preserved joins and cleanup sites.

## Ordered draw and image comparison

Read the [order report](../evidence/2026-12-13-n3-order.json) together with the [visibility report](../evidence/2026-12-13-n3-visibility.json). The same Release pair supplies the ordered controls and the sampled plane evidence. The 1,901 gameplay main views and 250 scope views matched in order with the same device frames, generation, sector, dimensions, VP words and ordered range digests. Native present receipts identify 669,743 main and 51,210 scope draws during play. The R4 observation also counts excluded rows. Its total was 1,681,289 main and 91,983 scope static submissions. Never interpret that larger population as native coverage.

| Play | Main sector | Selected draws | Distinct visible IDs | Foreground pixels |
| --- | ---: | ---: | ---: | ---: |
| 1342 | 15 | 376 | 141 | 985,176 |
| 1375 | 15 | 358 | 113 | 1,407,967 |
| 1408 | 15 | 229 | 76 | 1,831,445 |
| 1768 | 15 | 140 | 31 | 3,675,757 |
| 1769 | 4 | 45 | 31 | 3,675,645 |
| 1900 | 4 | 20 | 11 | 3,665,012 |

The doorway removes 95 submitted draws while the number of visible IDs stays at 31. Hidden geometry can change without changing the coverage count. This is why the gate checks submission order and ranges independently of pixels.

All 52 files across 13 sampled views matched byte for byte, including the native main colour copied back from the swap chain. The original Cordon chunks resolved all 2,969 main receipt rows. The independent camera and triangle check matched 2,774 well-conditioned hits out of 6,336 grid points. The maximum absolute depth error was 0.000005966 or less. This sparse test covers main only. Exact cross-API image comparison includes the scope.

### Repeating the checks

Use the [same replay variables](#live-camera-results), the actual R4 and native logs, both fresh sample folders, the original level files and the route CSV for the native run. Run in PowerShell 7 from the implementation checkout with Python 3.11 and NumPy.

```powershell
$tools = 'tools/renderer_research'
py -3.11 -B "$tools/level_live/level_live.py" --log $nativeLog --dump $nativeDir --other-log $controlLog --other-dump $controlDir --frames $frames --last 1900 --require-lod --output ordered.json
py -3.11 -B "$tools/level_projection/level_projection.py" --level-dir $levelDir --route $nativeRoute --dump $nativeDir --frames $frames --output projection.json
```

For negative controls, keep the full logs and use private copies of only the `f250` and `f251` directories, with `--frames 250,251`. Verify the clean subset first. Change one input at a time. The validator rejected an imported present, a missing present, a changed view tag, a corrupted R4 issue digest, a corrupted progressive digest, a missing LOD row and a swap of the first two receipt lines. It also rejected each blind replacement of the three main planes at 250 with the real [N2 omitted-draw or shifted-camera images](N2_GEOMETRY.md#submission-fault-controls). The replacements keep the clean N3 logs and receipts. No new fault flag or injected draw is needed.

## Direct output with import disabled

**Milestone 4 · Release x64 `ad9dcf4b0` · [Path counters, samples and controls](../evidence/2026-12-13-n3-direct.json)**

Repeat the live command with `-r5_native -level_live -level_live_no_import` and a new dump directory. Keep the trace and replay flags. Validate with `startup.py --mode live --require-path no-import --log $nativeLog --exit-code 0` after confirming the real process exit. Repeat the ordered and projection checks against the same R4 control. The optional switch makes the loading screens black, so leave it off for ordinary use.

| Run | Direct main outputs | Unwraps | Legacy compositions | Black clears | Retired |
| --- | ---: | ---: | ---: | ---: | ---: |
| `route12` · live | 2,269 | 28 | 28 | 0 | 2,297 |
| `blocked12` · all surface import disabled | 2,269 | 0 | 0 | 28 | 2,297 |
| `clock12` · disabled, ordinary clock | 1,589 | 0 | 0 | 28 | 1,617 |

All 52 sampled files from `blocked12` matched both the R4 control and ordinary live mode. Comparing **different plays** within the disabled run, 1,557,486 output colour pixels changed between 1342 and 1375. Between 1768 and 1769, 128,961 colour pixels and 3,675,827 depth pixels changed. The main colour was read back from the swap-chain buffer before Present. These measurements show the static world moving relative to the camera. They say nothing about dynamic actor rendering or display scan-out.

The ordinary-clock run used the scripted `r4_static.imr` input without fixed simulation, reference seeds or a sample directory. It rendered 649 offscreen scope views. The default R4, compatibility and original native hybrid controls had no live views. Each of those three runs and the ordinary-clock run qualified 256 PiP bench samples. The separate `guard` check on `71fd6d516` passed the disable switch without `-level_live` and retained hybrid behaviour. Every launch used the shared test mutex. The active screen saver and three keyboard accessibility settings agreed before and after each run. Resident overlay DLLs remained present.

The startup checks rejected both reversed import expectations, a deleted path record, a single unwrap, a single legacy composition, a missing direct frame, a missing clear, a present marked as imported, the original misordered shutdown and an R4 control passed as ordinary R4. Only the clean no-import log passed that control set.

### Debug-layer limits

Both full-process runs with `-dxdbg` **failed strict debug validation**. Run the corresponding startup command with `--debug` to reproduce. Both exited zero, retired 2,297 frames, reported zero errors and reproduced all 52 files, camera records and ordered checks. Warnings are still failures.

| D3D12 diagnostic | Ordinary live | Import disabled |
| --- | ---: | ---: |
| 695 · non-indexed draw with an empty scissor | 2,269 | 2,269 |
| 1328 · ignored initial buffer state | 1,560 | 1,611 |
| 820 · cleared target without an optimized clear value | 19 | 19 |
| 680 · pipeline expects depth without a bound depth format | 4 | 4 |
| Total warnings | 3,852 | 3,903 |

All four IDs also occurred on the [N1 hybrid](N1_RESOURCES.md). The earlier vertex-to-hull errors did not recur here. ID 695 names `DrawInstanced`, whereas the live level uses `DrawIndexedInstanced`. The N1 proof triangle sets a 4×4 scissor and verifies its pixels. These observations narrow the investigation, but the queue messages do not prove which translated pass or resource caused each warning. Preserve the unsuppressed logs for service removal and repeat the strict check after each new pass family.

### Handoff to materials

The result is a moving view of a subset of the level. It still uses material IDs for colours. Textures, terrain blending, trees, dynamic visuals, lighting, transparency, HUD and scope composition do not appear in the native image. R4/11On12 still provides services. Keep the existing diagnostic family as a separate regression target when introducing materials. Allow the material path to add families without replacing the exact ID and depth controls. No performance, manual play, complete game or full-process debug qualification follows from N3.
