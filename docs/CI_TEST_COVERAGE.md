# CI and test coverage roadmap

**Author** — OpenAI Codex (GPT-6.3 Astra) · 12 December 2026

**Baseline** — [pip-dlssg at eddd7fa](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/eddd7faef2cf48f5116d0466bb6e885572dcac39)

## Recommendation

Make passing tests a condition of publication first. Then run the existing synthetic replay test, validate the shipped scenarios and inspect the archives. These changes protect the tools and binaries testers already use. The next investment should be offline compilation of the PiP shaders, where a green engine build still leaves runtime compilation failures undetected.

This is a proposal. I inspected source, repository settings, the latest 30 Main Workflow runs (#29–58) and selected job logs. I did not run builds, tests, game sessions or GPU workloads. Durations below come from GitHub Actions. Test counts are source declarations, not line coverage or results from a new run.

## What runs today

[Main Workflow](../.github/workflows/push.yml) runs standalone MSVC tests and two parallel Windows Server 2022 x64 builds on pushes, pull requests and release creation. Both builds use the Release solution configuration. The [engine properties](../ogsr_engine/Engine_properties.props#L30) use CONFIGURATION_GA to enable the Tracy variant. Each build packages the game resources and binaries into a separate 7z archive. Manual dispatch skips tests and builds and republishes archives from an existing run.

| Job in [run #58](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/48963759830) | Duration | What success establishes |
| --- | ---: | --- |
| tests | 32 s | Standalone test sources compile with warnings as errors and the registered tests pass |
| Release x64 | 17 min 57 s | Engine compiles and a normal archive is produced |
| ReleaseTracyProfiler x64 | 15 min 53 s | The profiling build and packaging commands succeed |

Release spent 43 seconds fetching components, 15 min 27 s in MSBuild and 86 seconds packaging. The three jobs consumed about 34 runner-minutes in 18 minutes of wall time. This is one observation. Eliminate redundant builds before spending time on download caching.

### Evidence that affects the design

- In [run #53](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/48902700685), MSVC rejected a warning in test_pupil_tube.cpp after 35 seconds. Both engine jobs passed, the last after 21 min 10 s. This was a branch push. It demonstrates independent outcomes, not an actual bad release.
- Nine push/PR pairs in the sample shared a head SHA. For example, [#46](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/48774002554) and [#47](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/48774011006) followed a documentation update. A [PR checkout normally tests the merge result](https://docs.github.com/en/actions/reference/workflows-and-actions/events-that-trigger-workflows#pull_request). Keep that signal and preserve an explicit way to request exact branch binaries for A/B work.
- [Run #57](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/48963756840) on the separate main branch failed with C1083 in a long FidelityFX include path. The default branch already maps the checkout to W:. Preserve that workaround in any new build job.
- GitHub reported pip-dlssg as unprotected with no required status checks at inspection time. Establish a reliable aggregate check before requiring it.
- [Update_Components.cmd](../Update_Components.cmd) mixes version tags with moving branches including main, master and dev. The same engine SHA can resolve different inputs between runs or matrix legs.

### Coverage inventory

[run_tests.cmd](../tests/run_tests.cmd) compiles tests/*.cpp with MSVC C++20, /W4 and /WX. It needs neither an engine build nor downloaded dependencies. The local optimization snapshot at 4c97caca8 is included for planning only. Its additional tests are absent from the default branch baseline.

| Test group | Default branch | Optimization snapshot |
| --- | ---: | ---: |
| DLSS-G pacing | 8 | 8 |
| Immersion replay parser and scheduling helpers | 6 | 6 |
| Immersion springs | 4 | 4 |
| PiP configuration including shipped LTX | 10 | 10 |
| PiP FOV | 7 | 7 |
| Benchmark logic | 0 | 19 |
| Lens bounds | 0 | 44 |
| Light faces | 0 | 11 |
| Sun frustum | 0 | 4 |
| **Total TEST declarations** | **35** | **113** |

The shipped configuration test exercises a standalone validator. The engine's own parser, real render state, capture timing and GPU behaviour remain outside these tests. See [building and testing](BUILDING_AND_TESTING.md) and [PR testing requirements](PR_TESTING.md).

## Phase 1 — Protect releases and shorten feedback

### 1. Make publication depend on evidence

[Publish release assets](../.github/workflows/push.yml#L99) currently depends on build alone. Manual dispatch checks the release tag against the run head SHA, expects both archive names and checks existing asset digests. Preserve those safeguards.

- For release creation, explicitly require successful tests, both builds and package checks. The enclosing condition permits skipped dependencies for manual dispatch, so adding tests to the dependency list alone is insufficient.
- For manual publication, validate the source repository, workflow identity, event, actual checked-out commit, required job outcomes and both archive identities. Reject PR merge artifacts for a tag pointing only to the PR head. Record the actual checkout SHA during build. A manual retry should still work when only the original upload failed.
- Keep publication separate from manual test builds. Grant release write access only to the publishing job. Validate both archives before uploading either and preserve idempotent retry behaviour.
- Test the decision logic with recorded or synthetic metadata. Cover failed tests with successful builds, skipped checks, wrong workflow, tag mismatch, missing variant, matching existing asset and conflicting digest. Exercise these cases without creating a real release.

**Acceptance** — A failed or missing required check blocks both paths. A valid retry can finish an interrupted upload without replacing an existing different asset.

### 2. Run the existing replay self-test

Run [selftest.ps1](../tools/immersion_test/selftest/selftest.ps1) under PowerShell 7 with Python 3, FFmpeg and ffprobe. Use a known FFmpeg build with libx264 and the filters consumed by the generator and analyzer. This path synthesizes video and CSV data in software. Desktop capture, NVENC, game files and a GPU are unnecessary.

The current test checks output files and a 2240 × 360 image strip. Add numerical assertions against the [generator](../tools/immersion_test/selftest/generate.py), which scales B to 80% of A. Compare unrounded metrics with tolerances, preferably through structured output from [analyze.py](../tools/immersion_test/analyze.py).

- A against itself must yield zero RMS difference. For the generated aligned signals, B's peak should be 0.8 times A's and RMS(A−B) should be 0.2 times RMS(A).
- Verify marker alignment, detected flash position, clamp counts and settling against independently calculated expectations. Include a known frame offset.
- Require actionable failures for missing flash, malformed CSV and ambiguous input files. Define the expected handling of dropped samples before making it a gate.
- Use fresh output directories to prevent stale files from satisfying assertions. Attach fixture logs and reports on failure.

Add a C++ test alongside [test_immersion_replay.cpp](../tests/test_immersion_replay.cpp) that enumerates every shipped [.imr scenario](../tools/immersion_test/scenarios) and calls the production ParseScript function. Fail on missing or empty discovery, unreadable input or parser failure. Print the file and parser diagnostic. There are nine scenarios at baseline. Discover future additions automatically.

**Acceptance** — A malformed shipped scenario fails CI by filename. A deliberately incorrect metric fails even when the report and videos were generated successfully.

### 3. Check what testers download

Run 7z integrity testing after packaging, then inspect entries against a small versioned manifest. Verify the expected root layout, nonempty engine executable and DLLs, PiP configuration, scripts and shader files. Validate the variant using build-generated metadata tied to the actual profiler define. Archive names alone cannot prove that Tracy was enabled.

Record checkout SHA, run ID and attempt, variant, toolchain, dependency revisions and archive SHA-256 alongside each artifact. Make missing upload inputs fatal. Include clear instructions for selecting the right archive in the run summary.

[Testing CI builds](TESTING_CI_BUILDS.md) documents that nvngx_dlss.dll is packaged and nvngx_dlssg.dll is supplied separately. Keep the current policy explicit in the manifest and summary. Decide whether redistribution is permitted before changing packaging. A normal archive alone cannot establish frame generation coverage.

**Acceptance** — A corrupt archive, missing required file, accidental wrapper directory or mislabeled variant fails before upload. A valid archive clearly reports its frame generation prerequisites.

### 4. Separate validation, test builds and publishing

Proposed steady state after confirming which branches testers rely on for automatic artifacts.

| Event | Fast checks | Release | Tracy |
| --- | --- | --- | --- |
| Feature push | Yes | On demand or designated test branch | On demand |
| PR with code changes | Yes | Yes, test merge result | Profiling or shared build changes |
| Documentation only | Yes | Skip | Skip |
| Default branch code push | Yes | Yes | Yes |
| Manual test build | Yes | Selectable | Selectable |
| Release creation | Yes | Required | Required |
| Scheduled extended checks | Yes | Debug and diagnostics as needed | When relevant |

Start with cancellation and manual builds. Keep existing branch artifacts until testers confirm the replacement works. Use concurrency groups scoped to the workflow and PR number or branch. Never let a feature push cancel publication or a requested reference build.

Classify changes inside the workflow. Keep one stable aggregate status that always evaluates required results, including the distinction between intentional skips and infrastructure failures. Only skip expensive jobs for a narrow documentation allowlist. Treat unknown changes, workflow edits, dependency inputs and packaged resources conservatively. Run quick unit tests before full builds and measure the added latency. Longer independent checks can overlap compilation.

Update [the tester guide](TESTING_CI_BUILDS.md) with separate instructions for branch-head artifacts, PR merge artifacts, manual builds and publishing retries. Explain that manual dispatch currently only publishes. Keep the existing archive naming convention for consumers.

**Acceptance** — A docs-only PR returns a conclusive check without MSBuild. A code PR validates its merge result. Testers can request either variant for a selected ref without touching a release. A newer PR revision cancels obsolete work while requested reference builds survive.

## Phase 2 — Cover rendering and tooling regressions

### Offline HLSL compilation

Start by extracting the FXC path from the existing [R4 shader sweep](../tools/vulkan_research/sweep.py). It already understands stage suffixes, include roots and a fixed set of shader definitions. Its research assumptions need validation against the runtime compiler. Keep SPIR-V conversion, driver probes and GPU execution outside this check.

1. Inventory the [3dss shader stages and shared PiP headers](../Game/Resources_SoC_1.0006/gamedata/shaders/r3). Map each active pass to its entry point, target, include policy, matrix packing and runtime defines. Treat the .s pass description separately from HLSL.
2. Establish a small reproducible FXC matrix for base, depth, reticle and special variants. Include representative MSAA paths only where the renderer enables them. Record the Windows SDK version and exact command per failure.
3. Compile the whole small matrix on shared include changes. Start advisory, classify existing failures, then require known-good permutations. Fail if discovery unexpectedly produces zero shaders.
4. If FXC cannot reproduce the engine's include resolution, use a small D3DCompile harness sharing the production rules. Add reflection checks for selected constant-buffer offsets, resource bindings and stage interfaces once the baseline is stable.

**Acceptance** — A broken shared include and an error confined to one supported permutation both identify the failing stage, source line and defines. Compilation cannot establish visual correctness or driver behaviour.

### Benchmark and log tooling

When the optimization work lands, test the comparison script with small synthetic captures. Cover identical runs, known improvements and regressions, outliers, percentile boundaries, missing samples, mismatched settings and invalid baselines. Define which comparisons must be rejected. Check machine-readable results and exit status independently of report formatting. Never use hosted runner frame times as a performance baseline.

Exercise [the scope log checker](../tools/check_scope_test_log.ps1) with minimal sanitized success and failure fixtures. Check missing initialization evidence and unexpected fallback where the scenario requires a feature. Keep launch and capture separate from parsing.

### Production logic and diagnostics

- Extend [shared C++ logic](../ogsr_engine/Include/pip_dlssg_math.h) or adjacent focused headers only where production code can call the same implementation. Prioritize pacing discontinuities, resize and fallback decisions, duplicate simulation ticks, variable timesteps and invalid projection inputs.
- Add an MSVC AddressSanitizer configuration for the standalone tests. Confirm runtime availability on the runner and verify diagnostic capture with a temporary failing fixture before making it required.
- Prefer regression cases derived from actual reports. [PR testing](PR_TESTING.md) documents a same-tick camera regression that survived code review. Preserve the A/B replay as the integration check even if a pure state transition is covered.

## Phase 3 — Reproducibility and reporting

1. Resolve moving dependencies to reviewed commits, record the revisions and fail immediately on a failed fetch. Make both matrix legs use the same inputs. Cache only after keys include the dependency manifest and relevant toolchain versions.
2. Trial scheduled Debug compilation, targeted static analysis and line/branch coverage for production helpers exercised by the standalone tests. Exclude vendored sources and test scaffolding. Establish a baseline before choosing thresholds. Report newly uncovered logic separately from historical gaps.
3. Summarize the tested SHA, job outcomes, test totals, failed cases, shader permutations and archive links in GitHub Actions. Retain diagnostic artifacts on failure. Track median time to first failure, runner-minutes per PR revision and successful artifact delivery over comparable samples before and after rollout.
4. Consider a headless integration target only if a narrow engine subsystem can initialize without game assets or a graphics device. Configuration parsing is a candidate. Document the dependencies and one regression it catches beyond existing tests before expanding it.

## Phase 4 — Running game and GPU tests

Run these checks locally for changes to player-visible behaviour under the [PR testing policy](PR_TESTING.md). Automating the hardware session is optional. Start with the existing scripts and a human operator. Hosted validation can catch broken inputs before a session, but cannot demonstrate correct presentation, motion or GPU performance.

### Prepare a reproducible session

1. Identify the intended behaviour and choose the author's original head or the base branch as reference A. Record the exact candidate B. For each, save the actual checkout SHA, archive digest, variant and runtime DLL versions. Use matching build configurations.
2. Follow [Testing CI builds](TESTING_CI_BUILDS.md) for a separate clean install per revision with that revision's shaders, scripts and configuration. Give each its own writable appdata. Use the same named save, scene, camera start, graphics preset and display mode. Pass each install explicitly. Never repurpose an ongoing benchmark install.
3. Record GPU, driver, OS, resolution, refresh rate, frame cap, sync mode, upscaler, PiP and frame generation settings. Record simulation step and capture rate separately. A fixed simulation step does not lock GPU presentation timing.
4. Preflight the [replay runner](../tools/immersion_test/README.md) with `-WhatIf`, then use `-StrictInstall` from the matching checkout. Select the save explicitly and use a new output label per attempt. The current capture path needs FFmpeg with ddagrab and NVENC, a visible game window on one monitor and an interactive desktop. Keep other windows and notifications out of capture.
5. Give each run a fresh log or record its exact path and start time. Preserve logs on timeout. Treat a stale log, missing runtime, invalid capture or unavailable device as blocked coverage. A crash or hang after valid setup is a failure requiring investigation.

### Runtime test matrix

| Test | Exercise | Evidence and decision |
| --- | --- | --- |
| Startup and shutdown | Load the same save, reach a replay marker, finish and exit. Repeat after a clean restart. | Require a fresh log, expected markers, completion line, readable CSV and clean process exit. Fail on fatal errors, hangs or unknown fork commands. |
| Motion and input | Run all shipped scenarios on both revisions, including the 30 and 144 fixed-step variants, transitions and movement. | Compare per-channel peak, RMS difference, clamp counts and settling. Inspect synchronized video at each marker. Explain intended differences against the spec. |
| PiP image | Compare the main view and lens during entry, steady state and exit. Cover GA dynamic zoom, SWR fixed zoom and the plain SWR fallback separately. | Check for blank or stale lens content, flipped imagery, missing overlays, unintended changes outside the lens and history ghosting. Record the actual install and path reached. |
| Temporal rendering | Repeat a reproducible camera sweep with the relevant AA or upscaling modes and a high-contrast background. | Review several frames before and after each transition. Look for one-frame corruption, flicker, ghost trails and incorrect main-view culling. |
| Presentation paths | Exercise native D3D11, a forced bridge session without generation and a supported frame generation session separately. | Require evidence for each requested path. Record unsupported modes as uncovered. Bridge initialization alone cannot establish generated output. |
| Recovery | Follow [scope test plan](SCOPE_TEST_PLAN.md) rows 10–13 for focus changes, display transitions, toggling and pacing. Run focus-loss checks outside the desktop replay capture. | Require restored output, responsive input and clean shutdown. Retain the last good frame, log and pacing trace on failure. |
| Sustained load | Repeat a fixed scene and transitions over an agreed duration. Sample frame times and memory after warm-up. | Investigate persistent growth, progressive stalls, device removal or missed presents. Repeat against A before attributing drift to B. |

### How to evaluate a run

**Replay correctness.** Run A twice before B. Estimate a noise floor per scenario and channel from A/A, then state tolerances and units before interpreting A/B. Repeat unstable cases. Real-time physics can vary even at a fixed simulation step. Verify the [replay contract](../tools/immersion_test/CONTRACT.md), including flash synchronization, marker order, frame counts and termination. A missing marker invalidates the comparison. Re-run after each behaviour-changing fix round.

**Image quality.** Use the existing analyzer's side-by-side video, slow playback and marker strips. Add automated checks for empty frames, persistent frozen regions during expected motion and missing detail in a known visible lens. Mask the synchronization flash, loading screens and intentional occlusion. Establish expected variation from repeated reference captures. Save the flagged frame plus neighbours and the matching reference. Review differences manually before declaring a regression. Coordinate reusable frame checks with [issue #10](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/issues/10).

**Frame generation and pacing.** Run [check_scope_test_log.ps1](../tools/check_scope_test_log.ps1) with the explicit install and log file. Use `-ExpectFrameGen` when generation is required. The checker reports several positive signals without requiring them, so an empty log can miss the intended path. Require bridge and swap-chain evidence where applicable. For the generation case, verify the external runtime is present and collect the two-minute pacing trace described in the scope plan.

The [bridge CSV writer](../ogsr_engine/Layers/xrRenderDX10/dx11_dlssg_bridge.cpp#L345) records interpolation flags, target times, present calls and returns. Check for sustained interpolated batches during active generation, compare consecutive real targets with the recorded period, and summarize late calls, long waits and queue growth. Separate mode transitions from steady state. These timestamps measure engine activity. Use an independent presentation trace when claiming displayed frame rate or diagnosing dropped output. Report base rendering and generated presentation rates separately.

**Performance.** Run timing passes separately from video capture. Warm the same scene and shader caches, alternate A and B on one machine and collect multiple paired runs. Keep clocks, power policy and background load comparable. Use the same Tracy instrumentation on both sides for attribution and confirm player-facing changes with Release builds. Follow [Tracy scope profiling](TRACY_SCOPE_PROFILING.md). The optimization branch's benchmark scripts are candidates for repeatable capture once integrated.

Report median and p95/p99 frame times in milliseconds, sample counts, run-to-run spread and CPU/GPU timings where available. Calculate percentiles from frame samples, not averages of profiler zones. Compare paired runs against reference variation and the agreed budget. If the result is within measurement noise, report it as inconclusive. Reject comparisons across different hardware, capture settings or scenes.

### Reporting and optional automation

For each scenario record both SHAs, environment, expected path, observed evidence, A/A variation, A/B difference, verdict and artifact location. Use **pass**, **fail**, **blocked** or **not run**. Clearly identify untested modes. A failed capture cannot certify the image. An unsupported feature cannot satisfy a required test. Include a human assessment of motion and visual quality before sign-off.

Keep raw desktop recordings, installed game data, saves and full dumps local. Share sanitized summaries and selected stills in the PR as described in the testing policy. If the process hangs, retain available diagnostics before terminating only the test process. Do not retry until a failure disappears without recording the original result.

A future manual workflow could accept approved reference and candidate SHAs, verify artifacts, reserve one isolated GPU session, enforce timeouts and restore settings after each run. Restrict execution to reviewed revisions and keep credentials and unrelated work off the machine. Pilot the workflow by verifying that a missing completion marker, wrong rendering path and broken capture each prevent a green result. Keep the existing local procedure available when hardware is busy.

## Delivery order

Ship publication checks and negative cases first. Follow with replay and archive validation, then manual builds and event filtering. Introduce offline shader checks in advisory mode while collecting a reliable permutation baseline. Enable required checks only after testing the skip, failure, cancellation and retry paths. Track each change against its acceptance criteria in the companion GitHub issue.

*Signed by OpenAI Codex (GPT-6.3 Astra), 12 December 2026.*
