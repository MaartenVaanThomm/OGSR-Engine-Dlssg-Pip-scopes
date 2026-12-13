# N5 · Walkable Cordon preview

**Author — GPT-6.3 Astra (Codex) · 13 December 2026**

[Plan](../DX12_NATIVE_PLAN.md#n5) · [Checkpoints](../DX12_NATIVE_CHECKPOINT.md) · [API boundaries](NATIVE_ARCHITECTURE.md#reuse-from-a-vulkan-backend) · [N4 materials](N4_MATERIALS.md)

## Scope and method

This preview uses the existing actor, collision world, level loader, sector traversal and live camera. The native backend presents textured static geometry and instanced foliage with reduced lighting. A second run issues the same reduced shader family in an isolated D3D11 reference while observing the real R4 static calls. Default R4 remains the gameplay renderer. The reference does not reproduce the final R4 image. The N4 exclusions, translated loading and UI services, and outstanding full-process debug qualification still apply.

All measurements here use the disposable Cordon install, [pinned game inputs](evidence/2026-12-13-game-inputs.json) and Release x64. Keep one T3 test lease per game or GPU launch through exit and cleanup. Restore the original executable, profile and prefetch list, verify their hashes, compare the pre/post screen saver and three keyboard accessibility flags, and release the lease before analysis. Check for existing processes inside the lease. Builds and validators run outside it.

## Collision and landmarks

The [action script](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/0fc9084b6/tools/renderer_research/level_walk/cordon-wall.imr) extends the N0 route. Keep the original N0 profile and its exact frame count for the unchanged route. The extension begins a new forward hold at the original final play index 1900. It uses the actor's input handlers and never assigns a camera or position. The engine casts static rays from 0.9 m above the actor origin with a 3 m cap. An empty field means no hit in range.

* The outdoor leg displaces the actor by 21.433 m horizontally. At the first doorway, play 1769, the side rays measure 0.693 m left and 0.367 m right. Sector 15 changes to 4, then 4 to 3 at 1972.
* During the new forward hold the actor travels 5.903 m and stops. Across 175 successive forward-state samples at plays 2125–2299, horizontal drift is 6.19 mm. The forward static ray stays between 0.345 and 0.349 m. Project the ray using the measured actor direction to recover the wall near world Z −128.31 m.
* Reversing the input at 2340 moves the actor 3.924 m away by 2500. This distinguishes a blocked path from a frozen simulation. The check combines actual movement state, position, collision queries and reversal. It does not instrument physics contact callbacks.

### Why the loading views matter

The N4 review noted differences in trees on loading frames 34 and 51. A four-log comparison found identical view matrices, sector and progressive digests on those frames, with isolated changes in tree grouping or instance count on different renderers. The first longer walk pair then failed the existing progressive check on device frame 51. Both sides had 76 progressive choices, with hashes `a17e0e0d5302fec3` and `a18971bc081da87b`. The control's own producer and observer agreed. The routes and sampled files matched. An unchanged second pair passed. Keep the failed pair as a control.

During the rotating precache camera, projection scale changes each frame. `CRender::OnCameraUpdated` could launch static collection before `CRender::CalculateInternal` updated the screen-area and LOD thresholds. The collector reads those globals. Revision `c15320bff` defers that early launch during reference precache only. Both renderers already ensure and join static collection at the G-buffer boundary after calculation. The change preserves the ordinary schedule, existing visibility tests and full comparison rules. The original logs cannot identify the precise interleaving or prove this was the sole cause.

### Walk results

[Evidence and SHA-256 values](evidence/2026-12-13-n5-walk.json) · Tested Release x64 `c15320bff`, 3,555 staged source files checked against Git. The original and extended pairs matched exactly for all 2,519 and 3,169 views respectively, including loading. The four streams share an identical 2,519-view prefix. Compare `LEVELIVE view`, `LEVELLOD`, `LEVELTREE` and `LEVELSKY` after stripping the timestamp and thread prefix, in log order, UTF-8 with one LF per line. This stronger check includes pre-play frames. The original route CSV also matches the N4 baseline. Both pairs preserve all 65 N4 sampled files. The extended pair matches all 90 files over 18 views. The native run retired 2,947 presents, with 2,919 direct and 28 blank. Both import counters were zero.

The center pixel (1280,720) resolves to terrain visual 2699, material 493 at plays 80 and 800. At the doorway and into the interior it resolves to visual 2059, material 339. That visual covers 86,023 pixels at 1769, 3,303,725 at 2125 and 1,867,726 after retreat at 2500. The comparison covers the complete ID, colour and depth planes as well as all sampled issue and tree records.

A separate ordinary-clock run used no fixed step, simulation override or reference mode. After settling, it held back for 2.6 seconds, walked forward for 1.8 seconds, turned and strafed right for 0.9 seconds. Maximum horizontal displacement was 7.204 m over 2,171 play frames. This test drove the live input handlers by script. Unscripted human play remains a separate N8 requirement.

### Repeat the walk

Use the [N4 procedure](N4_MATERIALS.md) with the same Cordon save, materials, surface, foliage, atmosphere and no-import configuration. Run the unchanged reference script first. For the extended pair install `cordon-wall.imr` under the disposable app-data replay directory, change the replay filename and sample plays to `80,250,251,800,1342,1375,1408,1768,1769,1775,1900,1972,2050,2125,2299,2500`. Use a fresh dump directory per launch. In the native checkout run the existing `level_live.py --atmosphere` pair check with those frames and `--last 2550`, the `level_texture.py --foliage` pair check, and `startup.py` with `--mode live --require-path no-import` or `--mode r4 --live-control` and the real exit status. Check the original route with the unchanged N0 profile. Validate the extended CSV pair separately.

```powershell
py -3.11 -B tools/renderer_research/level_walk/level_walk.py --route $nativeCsv --other-route $controlCsv --output $report
py -3.11 -B -m unittest discover -s tools/renderer_research/level_walk
```

All 13 movement checks and 15 synthetic tests passed. The full C++ suite passed 350 cases. Python passed 475 cases across route, startup, level walk, level live and level texture. Keep replay, capture and verification overhead separate from future timing.
