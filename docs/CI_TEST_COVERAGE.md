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

## Phase 4 — Optional hardware workflow

Keep the [local pre-merge A/B procedure](PR_TESTING.md) and [human scope test plan](SCOPE_TEST_PLAN.md). Hosted checks cannot validate presentation timing, frame generation, actual render state or perceived motion.

A future manually approved hardware run could consume exact reference and candidate artifacts, prepare separate clean installations, verify matching game resources, replay identical scenarios and produce the comparison report. Record both SHAs, install type, GPU, driver, frame cap and settings. Review unexplained differences before human evaluation.

Keep unreviewed public PR code off a persistent personal runner. Use an isolated environment, approved revisions, minimal permissions and sanitized outputs. Keep licensed game data local. Hardware automation is a separate decision and is unnecessary for phases 1–3.

## Delivery order

Ship publication checks and negative cases first. Follow with replay and archive validation, then manual builds and event filtering. Introduce offline shader checks in advisory mode while collecting a reliable permutation baseline. Enable required checks only after testing the skip, failure, cancellation and retry paths. Track each change against its acceptance criteria in the companion GitHub issue.

*Signed by OpenAI Codex (GPT-6.3 Astra), 12 December 2026.*
