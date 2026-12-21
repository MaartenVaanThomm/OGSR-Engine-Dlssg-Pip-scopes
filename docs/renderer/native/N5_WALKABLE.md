# N5 · Walkable Cordon preview

**Author — GPT-6.3 Astra (Codex) · 13 December 2026**

[Plan](../../DX12_NATIVE_PLAN.md#n5) · [Checkpoints](../../DX12_NATIVE_CHECKPOINT.md) · [API boundaries](NATIVE_ARCHITECTURE.md#reuse-from-a-vulkan-backend) · [N4 materials](N4_MATERIALS.md)

## Scope and method

This preview uses the existing actor, collision world, level loader, sector traversal and live camera. The native backend presents textured static geometry and instanced foliage with reduced lighting. A second run issues the same reduced shader family in an isolated D3D11 reference while observing the real R4 static calls. Default R4 remains the gameplay renderer. The reference does not reproduce the final R4 image. The N4 exclusions, translated loading and UI services, and outstanding full-process debug qualification still apply.

All measurements here use the disposable Cordon install, [pinned game inputs](../evidence/2026-12-13-game-inputs.json) and Release x64. Keep one T3 test lease per game or GPU launch through exit and cleanup. Restore the original executable, profile and prefetch list, verify their hashes, compare the pre/post screen saver and three keyboard accessibility flags, and release the lease before analysis. Check for existing processes inside the lease. Builds and validators run outside it.

## Collision and landmarks

The [action script](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/0fc9084b6/tools/renderer_research/level_walk/cordon-wall.imr) extends the N0 route. Keep the original N0 profile and its exact frame count for the unchanged route. The extension begins a new forward hold at the original final play index 1900. It uses the actor's input handlers and never assigns a camera or position. The engine casts static rays from 0.9 m above the actor origin with a 3 m cap. An empty field means no hit in range.

* The outdoor leg displaces the actor by 21.433 m horizontally. At the first doorway, play 1769, the side rays measure 0.693 m left and 0.367 m right. Sector 15 changes to 4, then 4 to 3 at 1972.
* During the new forward hold the actor travels 5.903 m and stops. Across 175 successive forward-state samples at plays 2125–2299, horizontal drift is 6.19 mm. The forward static ray stays between 0.345 and 0.349 m. Project the ray using the measured actor direction to recover the wall near world Z −128.31 m.
* Reversing the input at 2340 moves the actor 3.924 m away by 2500. This distinguishes a blocked path from a frozen simulation. The check combines actual movement state, position, collision queries and reversal. It does not instrument physics contact callbacks.

### Why the loading views matter

The N4 review noted differences in trees on loading frames 34 and 51. A four-log comparison found identical view matrices, sector and progressive digests on those frames, with isolated changes in tree grouping or instance count on different renderers. The first longer walk pair then failed the existing progressive check on device frame 51. Both sides had 76 progressive choices, with hashes `a17e0e0d5302fec3` and `a18971bc081da87b`. The control's own producer and observer agreed. The routes and sampled files matched. An unchanged second pair passed. Keep the failed pair as a control.

During the rotating precache camera, projection scale changes each frame. `CRender::OnCameraUpdated` could launch static collection before `CRender::CalculateInternal` updated the screen-area and LOD thresholds. The collector reads those globals. Revision `c15320bff` defers that early launch during reference precache only. Both renderers already ensure and join static collection at the G-buffer boundary after calculation. The change preserves the ordinary schedule, existing visibility tests and full comparison rules. The original logs cannot identify the precise interleaving or prove this was the sole cause.

### Walk results

[Evidence and SHA-256 values](../evidence/2026-12-13-n5-walk.json) · Tested Release x64 `c15320bff`, 3,555 staged source files checked against Git. The original and extended pairs matched exactly for all 2,519 and 3,169 views respectively, including loading. The four streams share an identical 2,519-view prefix. Compare `LEVELIVE view`, `LEVELLOD`, `LEVELTREE` and `LEVELSKY` after stripping the timestamp and thread prefix, in log order, UTF-8 with one LF per line. This stronger check includes pre-play frames. The original route CSV also matches the N4 baseline. Both pairs preserve all 65 N4 sampled files. The extended pair matches all 90 files over 18 views. The native run retired 2,947 presents, with 2,919 direct and 28 blank. Both import counters were zero.

The center pixel (1280,720) resolves to terrain visual 2699, material 493 at plays 80 and 800. At the doorway and into the interior it resolves to visual 2059, material 339. That visual covers 86,023 pixels at 1769, 3,303,725 at 2125 and 1,867,726 after retreat at 2500. The comparison covers the complete ID, colour and depth planes as well as all sampled issue and tree records.

A separate ordinary-clock run used no fixed step, simulation override or reference mode. After settling, it held back for 2.6 seconds, walked forward for 1.8 seconds, turned and strafed right for 0.9 seconds. Maximum horizontal displacement was 7.204 m over 2,171 play frames. This test drove the live input handlers by script. Unscripted human play remains a separate N8 requirement.

### Repeat the walk

Use the [N4 procedure](N4_MATERIALS.md) with the same Cordon save, materials, surface, foliage, atmosphere and no-import configuration. Run the unchanged reference script first. For the extended pair install `cordon-wall.imr` under the disposable app-data replay directory, change the replay filename and sample plays to `80,250,251,800,1342,1375,1408,1768,1769,1775,1900,1972,2050,2125,2299,2500`. Use a fresh dump directory per launch. In the native checkout run the existing `level_live.py --atmosphere` pair check with those frames and `--last 2550`, the `level_texture.py --foliage` pair check, and `startup.py` with `--mode live --require-path no-import` or `--mode r4 --live-control` and the real exit status. Check the original route with the unchanged N0 profile. Validate the extended CSV pair separately.

```powershell
py -3.11 -B tools/renderer_research/level_walk/level_walk.py --route $nativeCsv --other-route $controlCsv --output $report
py -3.11 -B -m unittest discover -s tools/renderer_research/level_walk
```

All 13 movement checks and 15 synthetic tests passed. The full C++ suite passed 350 cases. Python passed 475 cases across route, startup, level walk, level live and level texture. Keep replay, capture and verification overhead separate from future timing.

## Reload results

[Lifetime evidence](../evidence/2026-12-13-n5-reload.json) · Release x64 `5364e539e`, 3,556 staged source files checked against Git. The executable SHA-256 is `ff2ed7cb585dde47984ca46295039d3b6f0f78f4f43a6813c7820ea405a6078e`. All 350 CPU tests passed. One normal launch and one debug-layer launch each loaded the same Cordon save three times. The three scripts use the ordinary clock, walk forward, release the action, then either load the next configuration or quit. Each configuration stops playback, disconnects, starts the save and queues the next script in the same process. These are full engine unloads and reloads. No save is overwritten.

| Run | Main views by generation | Arena peak bytes by generation | Direct + blank | Retired |
| --- | --- | --- | --- | ---: |
| Normal | 755 / 793 / 797 | 417,536 / 414,208 / 402,688 | 2,345 + 80 | 2,425 |
| Debug layer | 370 / 379 / 379 | 413,440 / 411,648 / 402,688 | 1,128 + 80 | 1,208 |

Each generation moved 1.51–1.56 m while forward was held. Each loaded 50 buffers (88,171,692 bytes), 403 images (244,023,348 active bytes) and two level descriptor heaps. All six unloads reached their signalled fence and returned those values and the live target count to zero. At each subsequent load, a real lookup of the previous first buffer failed with a null output. The replacement occupied the same slot and resolved with a different generation. The peak descriptor cursor was one in each generation. The six inventories were identical after removing log prefixes. Split each log at `LEVELCAT begin` through `LEVELTEX unload` inclusive and check each cycle with the N2 catalog and N4 foliage texture tools. All six passed both checks.

The measurements cover level resources, target/readback objects and committed live-frame arena use. They exclude driver residency, process memory, retained PSOs and D3D11On12 services. Frame arenas stay allocated at 8 MiB and 256 descriptors per slot. Texture descriptors live in separate heaps. Variable usage reflects the visible set. Synchronous per-image verification remains enabled.

### Repeat and falsify

Install the three `n5-cycle*.imr` scripts in the replay directory and the two `n5-load*.ltx` configurations at the disposable app-data root. Launch the live no-import atmosphere profile with `-immersion_replay immersion_replay\n5-cycle1.imr`. Omit fixed-step and reference switches. Repeat with `-dxdbg`. Use a separate lease for each launch. Require the actual process exit code and run both checks below.

```powershell
py -3.11 -B tools/renderer_research/level_life/level_life.py --log $log --cycles 3 --output $report
py -3.11 -B tools/renderer_research/startup/startup.py --log $log --mode live --require-path no-import --exit-code $actualExit --output $startup
```

The first validator rejected legitimate image, buffer and present records. A later mutation also exposed a nested capture group that read the present count twice. The corrected validator rejects a real log with 2,425 presents and one retirement. All 48 tests pass. Each real log rejected seven separate mutations covering residual buffers, incomplete fences, missing load, retirement mismatch, stale-handle proof, repeated generation and arena overflow. The debug run reported zero errors and 3,944 warnings. Strict startup validation with `--debug` still fails. Both sessions restored all four desktop settings.

## Window results

[Resize and window evidence](../evidence/2026-12-13-n5-window.json) · Same Release x64 build `5364e539e`. Use the [fixtures and PowerShell 7 helper](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/57c2d99fa/tools/renderer_research/level_life/fixtures). Launch the long window script in each configuration. The helper follows only the fresh process log, checks ownership of the game window, calls `ShowWindowAsync`, confirms the iconic state, holds it for 420 ms and restores in a finally block. Require the four observed states false, true, true, false. Record the process exit independently. The final normal and debug-layer runs both completed the probe between the minimize and before-restore markers.

| Run | 2560×1440 views | 1280×720 views | Restored 2560×1440 views | Post-restore movement | Retired |
| --- | ---: | ---: | ---: | ---: | ---: |
| Normal | 784 | 2,913 | 2,536 | 1.5672 m | 6,263 |
| Debug layer | 195 | 656 | 447 | 1.3853 m | 1,328 |

The startup pair precedes level load at generation zero. The two in-level restarts each produced two calls to `ResizeSwapChainBuffers` (see `ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:491,810,874–892`). Keep all four records. Each shows a completed drain, zero live targets and unchanged geometry, textures, heaps and generation. Both runs reported three probe epochs, nine uploads, 30 blank presents and zero imports. Every frame retired, the game exited with code zero, and desktop state matched before and after each run.

The shorter debug run is **inconclusive**. Its resize consumed the interval between two commands. Both markers landed at frame 28. The helper failed and wrote no successful window receipt. The final script increased the waits from 1.5 / 2 / 1.4 seconds to 8 / 4 / 8 seconds. Keep the same state and ordering assertions. A successful process exit by itself cannot establish a window transition.

The final debug layer reported zero errors and 2,561 warnings (1,300 ID 695, 1,196 ID 1328, 61 ID 820, four ID 680). These are the same categories seen during N3. The translated services remain active. Strict `--debug` validation fails and stays open for N8. This test covers a windowed minimize and restore on one desktop. It provides no evidence for exclusive fullscreen, desktop Alt+Tab, device removal or adapter migration.

For each log the lifecycle validator rejected seven independent changes to the unload count, completed value, load marker, retirement count, retained texture count, target count and resize width. Run the independent startup checker with the measured exit code as in the reload procedure.

## Reproduce the preview

[Final evidence](../evidence/2026-12-13-n5-preview.json) · [Tested engine source](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/5364e539e) · [Input scripts and window helper](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/57c2d99fa/tools/renderer_research/level_life/fixtures)

This is a static-world engineering preview for a disposable copy of the [N0 game install](N0_CORDON.md). Keep your own saves and normal install separate. Use the same game content, Cordon `test.sav`, prefetch list and 2560×1440 profile. The input manifest identifies the private files. Its older reference executable is unrelated to the N5 executable digest above. The repository excludes game assets, saves, binaries, recordings and machine paths.

1. Use a short local build path on Windows with Visual Studio 2022 Desktop C++ and the pinned dependencies. From a developer shell run `.\Update_Components.cmd` and `msbuild Engine.sln -m:6 -nologo -v:m -p:Configuration=Release -p:Platform=x64 -nr:false`. The tested build used an isolated source tree and an RTX 3090.
2. Back up the disposable install's executable, profile and prefetch list. Install the Release x64 executable under `bin_x64` with its matching dependencies, including the pinned DLSS and DLSSG runtime DLLs. Preserve hashes of the originals. Keep the executable path and argument string together below xrCore's 512-byte limit.
3. For the verified ordinary-clock walk, copy `n5-free.imr` into `_appdata_/immersion_replay/`. From the disposable `bin_x64` directory use the following arguments under the test lock. The script ends the session. For an interactive inspection remove the replay switch and its filename. Interactive play has separate acceptance criteria.

```powershell
.\xrEngine.exe -nodlssg -r5_native -level_live -level_live_no_import -level_materials -level_surface -level_foliage -level_atmosphere -r4_lens_trace -immersion_replay 'immersion_replay\n5-free.imr' -start 'server(test/single/alife/load)' 'client(localhost)'
```

The final ordinary-clock check ran 2,207 play frames and reached 7.204 m maximum horizontal displacement. All 2,999 presents retired, including 28 blank frames. The lifecycle validator passed with one cycle.

Expect black loading frames, then the static level. The no-import mode deliberately blanks frames without a world view. Do not rely on menu visibility. Look for `world=static present=direct`, `LEVELPATH disabled=1 unwrap=0 compose=0`, a nonzero direct count, a zero process exit and matching presents and retirements. The complete comparison uses the [wall walk](#repeat-the-walk) and a separate R4 control run. A normal R4 screenshot is unsuitable as the numerical reference for this reduced shader.

**Return to R4.** Exit the game completely. Remove the replay and its argument, simulation/reference flags, lens trace, all `-level_*` switches with their values, `-r5_native`, `-r5` and any explicit renderer override. Restore the original executable, profile and prefetch files. Check their hashes, remove only the copied fixtures and verify the desktop preferences against the pre-launch sample. A separate default launch must log `R5START active=renderer_r4 d3d11`. The isolation checks used the N5 executable and the short static replay. Default R4, compatibility and plain native hybrid launches all exited normally without live-path markers. The plain native switch alone still uses the R4 world and surface unwrap.

### Coverage and recording

The final executable reproduced all 90 [walk hashes](../evidence/2026-12-13-n5-walk.json), 13 movement checks and all 12,676 ordered view, LOD, tree and atmosphere lines. The two APIs had identical route CSVs. The independent R4 observer counted 2,236,400 submitted static calls across 3,169 views. The selected stream accounted for the same number in matching per-view order. This denominator covers the instrumented static graph only.

| Sampled content | Issued draws | Pixels in 18 views |
| --- | ---: | ---: |
| Base | 6,771 | 42,427,923 |
| Terrain | 596 | 14,044,406 |
| Cutout | 1,343 | 7,828,373 |
| Sky | Separate fullscreen pass | 2,054,498 |
| Diagnostic | 0 | 0 |

All 66,355,200 pixels are accounted for. The full catalog still has 22 diagnostic bindings, including transparency, water, wallmarks and glass. The route omits native dynamic actors, animated equipment, HUD and menus, wind, detail grass, full weather, shadows, deferred lighting, transparency, postprocessing, TAA and final lens composition. The native path retains D3D11On12 for loading, resources, UI and ImGui. Overlay DLLs remained present. No performance or driver-memory claim follows from these runs.

The private HEVC clip is 2560×1440 at 50 fps for 25.52 s, with no audio. A staged capture build increased only the sampled-play capacity and included the main colour plane of every even play 0–2550 along with the verification samples. All 90 original files, all four ordered streams and the route matched the stock test before encoding. FFmpeg consumed the raw swap-chain RGBA rows in play order, converted to BT.709 limited-range YUV420p and encoded with libx265 at CRF 24. A full decode and frame count passed. This is replay time. It does not measure renderer throughput. The stock executable and source header were restored and verified.

### Verification inventory

The final CPU pass included 350 C++ tests and 593 Python tests. The console output from negative fixtures includes expected rejection examples. Require the suite exit code and the unittest result. Use Python 3.11 with NumPy and set `LEVEL_CATALOG_DIR` to the private original level directory for the catalog test.

| Python suite under `tools/renderer_research` | Tests |
| --- | ---: |
| `startup` | 200 |
| `route` | 91 |
| `level_catalog` | 28 |
| `level_draw` | 17 |
| `level_projection` | 25 |
| `level_texture` | 63 |
| `level_live` | 106 |
| `level_walk` | 15 |
| `level_life` | 48 |

For each row run `py -3.11 -B -m unittest discover -s "tools/renderer_research/$suite"` from the implementation checkout. Run `tests\run_tests.cmd` for the C++ tests. Validate the final replay inventory by hashing each path relative to the live dump directory and comparing to `sample_sha256` in the walk evidence. To reconstruct the sample coverage, map the third field of each issued row through the `LEVELMAT bind` records. Count a draw once per issued row, including a tree batch once. For pixels look up each nonzero unsigned 32-bit ID minus one against the second issued field within that view. ID zero belongs to the sky. Count the two PiP samples separately from the 16 main views.

## Independent review

**Gemini 4 Neon at Medium · PASS** on `4fd0ab4b8..039a2565e`. No blocking changes. The reviewer used the archived hardware outputs and independent CPU checks. The review did not launch the game, recompile C++ or operate the desktop. It verified the four manifests, all sampled digests, the ordered streams, route, resize and reload results, isolated modes and desktop preferences. It reproduced the earlier progressive mismatch, rejected a stale-proof mutation and a false retirement count, and confirmed the short debug run lacked a valid OS receipt. The coordinator ran the private catalog test with `LEVEL_CATALOG_DIR` set. That optional case was skipped in the independent pass.

### Follow-up decisions

| Finding | Disposition |
| --- | --- |
| Fence allocation on failed waits | Before timeout recovery, advance the next value on a successful signal consistently. Compare `r5_device.cpp:575–580` and `:1132–1138`. A wait failure can otherwise leave a previously signalled value available for reuse. All N5 waits completed. |
| First-slot reuse | The proof intentionally fails if the initial slot changes. For dynamic objects, use generation-aware identities independent of allocator order and retain negative lookups across despawn. Texture and target identity need separate checks. |
| Arena growth | The checker flags strictly increasing peaks and applies fixed caps. A plateau then a jump can pass. Retain the per-generation numbers. All measured reload peaks decreased, and unload counts independently returned to zero. Extend sampling beyond live world frames when HUD or loading draws use the arena. |
| Precache schedule | The reference-only change protects the reproducibility gate. The ordinary clock still allows early dispatch. Investigate threshold publication if an ordinary-clock race is observed. |
| Window helper and comments | Each restart comprises two complete resize pairs. Retain ownership and exit checks around asynchronous calls. Refresh process details when extending the probe. The previous-visibility objection concerns [ShowWindow](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-showwindow). [ShowWindowAsync](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-showwindowasync) reports whether the request started. The helper also requires observed iconic and restored states. |

N5 closes only the static-preview criteria. The earlier warning reports, translated services and unscripted play requirement remain visible in the [delivery plan](../../DX12_NATIVE_PLAN.md#n8).
