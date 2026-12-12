# PiP scope validation plan

Author — OpenAI GPT-6.3 Astra

Status — proposed, pending completion of issue #10. No tests have been run for this plan. Replay and paired benchmark work is already on this branch. Once the harness is ready, compare its [documented capabilities](../../tools/immersion_test/README.md) with the requirements below. Reuse its fixtures, launch and cleanup logic, input playback, capture, assertions and reporting wherever available. Add only missing capabilities. The names below describe data and behavior, without assuming an API.

## What a release must demonstrate

1. Every supported scope renders correctly through entry, movement, zoom changes and exit in representative environments.
2. Optimization preserves the intended image and timing of the reference renderer, including at the lens boundary and in motion.
3. Measured frame time stays within budget, and gains survive across locations. Report losses per scenario even when the overall average improves.
4. The suite can reproduce failures from a single case ID and leaves the installation in its original state.

Use [the existing results](../SCOPE_OPTIMIZATION_RESULTS.md) and [optimization history](SUMMARY.md) as the starting point. Keep the GA `test` save at 2560×1440 DLAA as the continuity check. Its historical numbers describe one stationary scene. Re-establish the baseline after integrating the harness and after any renderer merge.

## References and controls

| Comparison | Purpose | Frequency |
|---|---|---|
| Candidate with all seven settings off vs on | Isolate the combined optimization on the same executable | Every paired case |
| Last accepted build vs candidate, both using their release settings | Detect changes shared by both candidate modes | Release and affected PR cases |
| Repeated reference vs itself | Measure simulation, image and timing variation | Fixture qualification and each new machine or graphics profile |
| One setting disabled vs all on | Diagnose a reproducible regression | On demand, respecting dependencies |

Pin executable and content hashes, renderer options, driver, hardware, save, route, time of day, weather and seeds where supported. Record the effective settings after loading and after each mode switch. Explicitly set the entire option set each time. Prior runs showed that a disabled setting can persist on exit. Verify that off still selects the intended reference path. Keep historical pre-optimization builds as secondary references where compatible.

## Coverage inventory

Generate a manifest from the resolved configuration for each supported installation. Include built-in, detachable, variable and fixed zoom, alternate sights, and content overrides. Enumerate valid host and optic combinations, then verify actual runtime identity, active render path, zoom steps and lens geometry. Cross-check runtime discoveries against the manifest. Record non-PiP sights as negative controls. Flag missing, newly discovered, unavailable and duplicate entries separately. A failed spawn or fallback sight cannot count as coverage.

Run every distinct scope in every core location. Exercise every valid host pairing in the calibration scene, including combinations sharing assets. Expand any pairing that changes lens placement, shaders, eye relief or FOV to the full matrix. Deduplicate only proven identical configuration aliases and publish the mapping. Keep GA and SWR inventories and results separate once the SWR fixture exists. Report uncovered installations explicitly.

### Prepare the test session

1. Load a disposable copy of the existing GA `test` save. Run the historical stationary check before changing the inventory or location. For the expanded suite, enable god mode and verify it after each reload or level change. Keep the original save untouched and restore the previous god-mode setting during cleanup.
2. Spawn a set of in-game weapons covering every compatible pairing in the manifest, including weapons with built-in scopes. Spawn **every detachable scope**. Use deterministic batches if inventory weight or capacity affects movement. Use identical batches in both renderer modes.
3. Track each scope ID from the manifest through spawning, equipping and confirmed rendering at each required location. For built-in scopes, verify the scope ID on the spawned host. Report missing IDs by stage and block sign-off if any scope remains untested.
4. Teleport to a short list of saved map positions and camera orientations covering the fixtures below. Reuse a position for several fixtures where practical. Verify the destination, inventory, lighting and weather, then wait for streaming and exposure to settle before starting each route. Exclude teleport and settling time from performance samples.

### Locations and conditions

| Fixture | Required scene features | Primary checks |
|---|---|---|
| Calibration | Static high-contrast landmarks at near and far distances, clear sky behind edges | Magnification, alignment, lens mask and repeatability |
| Dense vegetation | Grass, trees, fine alpha-tested detail across the lens edge | Missing geometry, shimmer, culling and pop-in |
| Built-up exterior | Doorways, fences, close walls and distant buildings | Occlusion, parallax, thin geometry and transitions |
| Interior to exterior | Dark room, bright exit and a light source | Exposure, shadows, bloom and temporal recovery |
| Sun and shade | Outdoor route crossing a sharp building shadow into direct sunlight | Shadow alignment, contrast and flicker across the lens edge |
| Rain | Repeat a dry outdoor route in steady rain where supported | Rain effects, wet reflections, visibility and frame cost |
| Open distance | Wide vista, distant detail, fog or haze | LOD, visibility, far clipping and GPU cost |
| Dynamic scene | Repeatable moving object or actor crossing the field of view | Stale frames, motion mismatch and ghosting |

Select actual map coordinates and saves after inspecting available content. Reuse the existing save for whichever features it provides. Store start pose, landmark IDs, expected visible features, route bounds and reset procedure per fixture. Use fixed lighting for the main matrix and add separate night and adverse-weather cases. Qualify each scene with repeat runs before treating it as a reference.

## Automated movement and state coverage

Drive the normal game input path on simulation ticks. Record expected and actual pose, FOV, scope state, zoom, frame ID and timestamps. Use a deterministic camera replay as an additional renderer diagnostic if available. Validate that normal movement still exercises animation and camera sway. Split timing-sensitive actions into named phases with explicit readiness checks and timeouts.

| Route | Scripted sequence | What to verify |
|---|---|---|
| Hold | Settle, hold unscoped, enter, hold scoped, exit, settle | Stable image, correct activation and cleanup, paired frame costs |
| Sweep | Slow horizontal and vertical pans, reverse, fast turn, stop | Edge clipping, lag, trailing detail and recovery |
| Traverse | Walk forward, strafe past a near occluder, turn, return | Parallax, newly revealed geometry and camera agreement |
| Transitions | Enter and exit while moving, interrupt entry, repeat quickly, change stance and switch items | No black flashes, leaked view, stuck zoom or stale image |
| Zoom | Hold every discrete step in both directions, or sample min, midpoint and max plus a continuous sweep | FOV progression, alignment and stable bounds at intermediate values |
| Stress | Repeat transitions and route loops, reload the save and change location | Crashes, hangs, growing memory, stale targets and state after reload |

For every scope × core location run Hold, Sweep and Traverse at native or minimum zoom and maximum where applicable. Run Zoom in every location for adjustable optics. Run Transitions for every pairing in calibration and every scope in the interior fixture. Exercise Stress per render path and on all previous failures. Add alternate sights where supported. Mark inapplicable actions with a reason. Repeat boundary-sensitive cases at 16:9, ultrawide and a narrower supported aspect ratio, with native rendering and supported temporal upscalers. Include low and high frame rates for transition checks. Keep frame generation disabled for primary measurements and test it separately where supported.

## Video and correctness analysis

1. **Capture paired runs.** Record full-resolution output before entry through settled exit, including audio only if a future test needs it. Prefer lossless frames or high-quality constant-quality video with original timestamps. Retain raw frames at transitions. Capture frame IDs and presentation times in a sidecar, together with route events, pose, FOV and lens data. Validate decode, duration, frame gaps and duplicates. Distinguish dropped recording frames from repeated game frames using engine telemetry.
2. **Align by simulation state.** Match route tick, event and pose before comparing pixels. Measure transition latency separately so alignment cannot hide a delayed update. Reject unmatched paths as invalid and preserve the evidence. Never compare by video frame number alone.
3. **Check regions independently.** Use reference lens geometry or a validated reference mask to separate the interior, a narrow boundary band, reticle, housing and outside world. Compare candidate bounds against that reference independently. A mask derived only from the candidate could hide clipping. Track the moving lens and account for intended black borders and animation.
4. **Check spatial correctness.** Compare landmark positions, reticle offset, magnification, visible edge coverage, missing objects, luminance and structural similarity by region. Check for empty or solid-color frames, invalid render targets and unexpected changes outside the lens. Verify the secondary view stays inactive for negative controls and shuts down after exit.
5. **Check temporal correctness.** Compare motion of tracked features with the reference and camera trajectory. Detect freezes during motion, frame lag, edge flicker, sudden detail loss, ghost trails and recovery after a stop. Report the first failing frame, worst frame, duration and affected area. Retain isolated flashes even when averages pass.
6. **Control false positives.** Measure reference-to-reference variation per fixture and region. Pin dynamic content where possible. Use separate dynamic checks for vegetation, haze and moving actors. Document any exclusions and show excluded pixels in overlays. Never mask the whole boundary or silently discard divergent runs.
7. **Validate the analyzer.** Introduce known defects into copies of reference clips, including a one-frame blackout, shifted reticle, clipped edge, missing object, duplicated frame and delayed transition. Verify detection and localization, then check clean repeats for false alarms. Freeze thresholds before evaluating candidates. Keep subjective cases for human review.

For each flagged event produce synchronized reference and candidate clips with a short lead-in and tail, a difference heatmap, lens overlay, frame-step images and a link to the raw data. Include a small random sample of passing clips for human review. Keep full paired video for the current review cycle and preserve failures and approved references by build hash. Estimate storage from the pilot before scheduling the full matrix.

## Performance and regression gates

Run timing passes separately with video capture disabled. Replay the same route, warm caches and wait for stable loading and shader compilation. Keep the GPU free of unrelated workloads. Record clocks, temperature, utilization, background activity and frame caps where available. Invalidate contaminated samples with a reason. Use separate cold-start tests if shader stalls matter.

- Start with at least five valid paired repetitions per measured case, alternating or randomizing mode order in balanced blocks. Use equal simulation windows and independent resets. Extend noisy cases under a predeclared repeat limit. Treat runs as independent samples, not individual frames.
- Report average FPS as presented frames divided by elapsed time, 1% lows using the existing harness convention, median and p95/p99 frame times, hitch counts, CPU and GPU timings, PiP pass time, draw calls, memory and render-target allocations where exposed. Archive profiler exports and record the precise metric definitions.
- For Hold, preserve the existing unscoped/scoped/unscoped measurement and compute extra cost as scoped mean frame time minus the mean of the two unscoped windows. For moving routes compare matching phases directly. Report both absolute costs and paired deltas. Inspect unscoped drift independently.
- Keep the existing 2.37 ms extra-cost target for the original fixture on comparable hardware only. Establish per-case budgets and noise limits from reference repeats for new scenes. Use paired confidence intervals and a predeclared practical tolerance. Fail when the whole interval exceeds the allowed regression, pass when it stays within budget, otherwise repeat or mark inconclusive. Record the method and thresholds with the report.
- Run lightweight timing on the full core matrix. Collect detailed profiler traces on the continuity case, representative heavy cases and every reproducible regression. Confirm profiler overhead with a matched uninstrumented run.

| Result | Handling |
|---|---|
| Fail | Crash, hang, verified visual defect, incorrect scope state, reproducible budget breach or failed cleanup |
| Review | Ambiguous visual difference, unqualified new content or noisy timing after the repeat limit |
| Invalid | Wrong setup, route divergence, lost capture, missing required telemetry or competing workload. Repair and rerun |
| Pass | Required assertions and budgets met with valid evidence |

Block release sign-off on failed, missing, invalid or unresolved required cases. Show counts and reasons by installation, scope, location, route and graphics profile. Never average away a single broken scope. Add every confirmed bug as a permanent case before accepting its fix. Update reference images only after explicit review of intended changes.

## Rollout after issue #10

1. **Integrate and qualify.** Inspect harness version and branch, identify missing hooks, test backup and restoration on success, abort and crash, then reproduce the original stationary case. Confirm script-controlled settings, save loading, movement, capture synchronization and profiler exports. Use isolated writable profiles and preserve original saves.
2. **Pilot.** Include a fixed optic, a variable optic, an unusual lens shape and a non-PiP control across calibration, vegetation and interior scenes. Validate the analyzer, repeatability, runtime, disk usage and cleanup. Publish projected matrix size and duration before the full run.
3. **Expand.** Generate the complete inventory and case list. Split into resumable batches with one GPU workload at a time. A smoke run covers the original case, one moving case per render path and prior failures. PR runs add affected scopes and locations. Scheduled batches cover the full matrix. A release requires complete results for the same candidate and content hashes.
4. **Deliver.** Provide one command or launcher per suite, a dry-run inventory, a resume option and single-case replay. Save an immutable manifest, structured results, logs, traces and a browsable report with paired clips, frame-time plots, coverage gaps and exact reproduction commands. Include harness revision, seeds and effective configuration in every case ID or its manifest.

### Human acceptance

Once implemented, the operator selects the installation and candidate, frees the GPU and starts the release suite. The harness prepares both modes, launches the game, loads fixtures, drives movement, records evidence and restores the original profile even after interruption. The operator checks the coverage summary, reviews flagged clips and sampled passes, then replays any uncertain case live with the same route and mode presets. Record the verdict against the build and case ID. Confirm the game exited and the configuration was restored. Exact commands depend on issue #10 and will be added after integration.
