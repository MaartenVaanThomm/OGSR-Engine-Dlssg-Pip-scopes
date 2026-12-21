# Renderer research contributors

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026
**Updated — NVIDIA Nemotron 3 Ultra (OpenRouter, openrouter/nvidia/nemotron-3-ultra-550b-a55b:free) · 18 December 2026**

**Native Cordon planning · 13 December 2026** — GPT-6.3 Astra (Codex, high) wrote the [delivery plan](../DX12_NATIVE_PLAN.md), [checklist](../DX12_NATIVE_PROGRESS.md), chart and dashboard changes and checked the separate milestone counts. The user requested a new tracker for the real level. No native implementation or new game measurements are included.

This record combines commit trailers, worker reports and the linked research bylines. Review entries name the reviewed revision where no commit exists. Effort is the reported setting. Unreported provider details remain unknown.

## Human direction

The project owner requested a separate DX12 branch, parallel Codex work, an assessment of the optimization harness, documentation of code, decisions and AI contributions, and a committed, pushed checkpoint after each major phase. Claude Opus, AGY Neon and Muse Wonder were approved for later review. The standalone reviews below ran on Codex. The owner has not selected a production backend.

## Earlier research

- SubQ Savant 1.4 high supplied the initial feasibility inventory. Its revision is unknown.
- [D3D12](../DX12_RENDERER_ASSESSMENT.md) at `3a5c45614` credits Codex GPT-6.3 Astra high for research, the DXBC probe and synthesis. Claude Opus 5.5 medium reviewed migration, lifetime and binding concerns. Antigravity Gemini 4 Neon medium (`gemini-4-neon-medium`) reviewed attribution and interop controls. Their findings informed the measurement plan.
- Codex GPT-6.3 Astra high authored the [Vulkan investigation](../VULKAN_RENDERER_ASSESSMENT.md) at `eddd7faef` and [long-term strategy](../RENDERER_LONG_TERM_STRATEGY.md) at `9d07d8e4c`. Both retain the earlier work's provenance.

## Standalone work on 12 December

All rows below used Codex. Astra means GPT-6.3 Astra (`gpt-6.3-astra`, medium), Terra means GPT-6.1 Terra (`gpt-6.1-terra`, medium unless specified), and Sol means GPT-6.2 Sol (`gpt-6.2-sol`). See [test evidence](../DX12_CHECKPOINT.md).

| Revision or review target | Contributor | Work |
| --- | --- | --- |
| `c621d2526` | Astra and two Terra low workers | Astra wrote the plan and initial checkpoint, checked historical exports and coordinated the work. Terra checked SDK prerequisites and offline profiling scope. |
| `7163407f3`, `78e5c7410`, `69f703683` | Terra | D3D12 smoke test, fixture reader and contract, independent oracle and grouping tests |
| `7e6d00025`, `a3de4c9e4`, `f9bf61f77` | Astra | Recorded reviewer approval, checkpoint push rule and documentation requirements |
| `cd31b7586` | Terra low | Added two mixed-indexability regression tests |
| `593a1cd3a`, `8f8c900e8` | Terra | Shared decoder and offline DXBC reporting |
| `71f186743` | Astra | Verified CPU tests and actual WARP shader probe reports |
| `88eace708`, `39269bce7` | Terra | D3D11 reference and D3D12 indexed replay |
| `e4bef1ec8` | Terra and Astra | Terra assessed the optimization harness. Astra recorded reuse constraints, integrated runs and negative controls. |
| Review of `39269bce7` | Sol medium | Identified target aliasing, invisible fallback, stale transforms, unsafe retirement and optional debug validation |
| `ea793d2a2`, `02c8dfbf1`, `ed0bb7bf3` | Terra | Corrected the shared profile, D3D11 execution and D3D12 execution respectively |
| Recheck of `ed0bb7bf3`, checkpoint `36ce49bc6` | Sol low and Astra | Sol accepted four fixes and disputed removal cleanup. Astra verified both backends and documented the [retirement decision](decisions/0003-retirement.md). |
| `53da5996a`, `e52424b32`, `ddcbfaa53` | Terra | D3D11 negative tests, CPU fence injection and D3D12 negative tests, with module guides. Concurrent amendment changed the D3D12 commit from `6f0b11bdc` only by removing a trailing blank line in the fence test script. |
| Documentation and fault-test checkpoint | Astra | Architecture, decoder and oracle guides, API comment correction, verification notes, decisions, this history and serial WARP validation |
| `22f5e601e` | Terra low | Gated native12 fence tests on BUILD_TESTING and checked both configurations |
| Review of `ddcbfaa53` and guides | Sol low | Found two missing fence precedence cases and an overbroad fatal-exit statement. Astra clarified the guide. |
| `59a028d0d` | Terra low | Added event success with incomplete work and confirmed removal at the target fence value |
| Hardware check of `698bd4cc9` | Astra | Ran RTX 3090 D3D12 replay, extended repetition and three negative controls. Recorded commands, hashes and limits. |
| `cf1c86a43`, `0d653f2c3` | Terra | Serial replay recorder and CPU draw grouping CLI, tests and module guides |
| Offline evidence integration | Astra | Clean build, three replay modes, log and hash checks, exhaustive short grouping sequences, [evidence decision](decisions/0004-evidence.md) and reproduction guide |
| Review of `0d653f2c3` | Sol low | Found out-of-order skip acceptance, ambiguous debug severity parsing, missing non-draw boundary rules and Windows text-mode truncation |
| `4c2ece41a`, `bb82827ee` | Terra low | Ordered transcript and severity checks, binary draw input, distinct pass keys for non-draw boundaries and regression tests |
| Integration check of `4c2ece41a` | Astra | Replayed saved raw Windows logs and identified a D3D11 header mismatch caused by CRLF handling |
| `a63804383` | Terra | Fixed the Windows header comparison and tested raw CRLF transcripts for both backends. Astra verified all three live replay modes. |
| Phase 1A historical coverage | Astra | Cross-checked GPU export hashes, matched child intervals to Render invocations, verified PiP wrapper containment and mapped future measurement points against the pinned optimization source. |
| `4d776240e` | Terra medium | Implemented the historical Tracy containment audit, guide and tests. Astra checked source, reran tests and compared all eight exports with independent counts. |
| `d883243ed` | Terra low | Added the GitHub phase tracker, evidence links, branch README entry and checkpoint update rule. Astra documented the procedure in the project instructions, preserved the major-phase cadence and checked the links. |
| Visual research tracker | Astra | Mapped the plan to four milestones per phase, built the Markdown-to-SVG generator and checked all overall totals with every optional trial score. |
| GitHub Pages | Astra | Built the responsive dashboard and checkpoint publishing workflow. Only the generated public HTML is deployed. |
| `25519aa94` and Phase 1A timing analysis | Terra medium and Astra | Terra implemented timing summaries, tests and guide. Astra independently checked both view populations in eight exports, decomposed the control and updated the capture priorities. |
| `5167622aa` and decision 0005 | Terra medium and Astra | Terra implemented the GPU interval validator, example, guide and tests. Astra checked 4,096 endpoint combinations and 212,225 historical interval shapes with synthetic keys, documented the producer constraints and updated the dashboard evidence. |
| `fc425b119` and decision 0006 | Terra medium and Astra | Terra wrote the cross-view analyzer, tests, guide and example. Astra mapped R4 emission sites, verified matching against 24,336 independent cases and documented the limits of identity matching. |
| `8c154c870` | Terra low | Registered the native measurement components and five Python suites in the standalone CMake project. |
| `74b6ce3c6` | Terra medium | Added descriptor and decision validation for the three historical depth copy sites, byte accounting and CPU tests. |
| `d13d23678`, `b2a2164cc` and decision 0007 | Terra medium and Astra | Terra implemented D3D11 query collection, WARP export and CPU tests. Astra found the strict timestamp ordering problem. Terra corrected the boundary rules and made collector ownership exclusive. Astra checked the historical intervals, WARP exports and integration limits. |
| `601c0bce2` | Terra low and Astra | Terra hardened export checks for optimized Python and disabled bytecode writes. Astra verified the WARP export under Python optimization and the full 31-test Release CTest suite. |
| `e852910a8`, `b170de4e1`, `e5ebb6b13` | Terra medium and Astra | Terra extended query collection to paired views and wrote the R4CAP reader. Astra identified inconsistent span and copy acceptance. Terra aligned the reader with the native contract. Astra validated WARP and the first isolated game log. |
| Provisional R4 instrumentation through `4ddc196a6` | Terra medium, Terra high, Terra low and Astra | Terra medium implemented marker placement and the WARP adapter tests. Terra high implemented the adapter. Terra low corrected G-buffer marker scope. Terra medium added the bounded window. Astra prepared the isolated dependency set, built and ran the engine and checked coverage. See the [instrumentation history](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/e47778cf6/docs/R4_CAPTURE.md#implementation-history). |
| `ebe196f46`, `bdf8450cd` in instrumentation and `e2808a8bc` in research | Terra medium, Terra high and Astra | Terra medium mapped immediate draws and static identity, implemented submission hooks and wrote the exporter. Terra high built the bounded recorder. Astra ran the isolated replay, independently reconciled the raw log, documented the results and defined independent phase reviews. |
| `28604ea0b`, `093fa3200` in instrumentation and `7299e2733` in research | Terra medium and Astra | Terra added measured frame IDs, marker gating, WARP coverage and offline validation. Astra specified the window, ran control, queries and draw serially, verified the raw signals independently and wrote decision 0008. |
| `f5a48ea22`, `71e02d11d` in instrumentation and `b0e32b26f`, `caf9ed7d8` in research | Terra low, medium, high and Astra | Terra low added call sites, medium implemented buffering and validation, high corrected play-frame selection and rain mode attribution. Astra ran and independently verified the CPU sample and rechecked all four saved launches. |
| `79ebc6a4f`, `ed76788ab` in instrumentation and `419d5706b`, `0e48caffc` in research | Terra low, Terra medium and Astra | Terra low instrumented sync and swap waits. Terra medium extended the collector, tests and readers. Astra ran the detailed capture and 20-launch series, checked every omission in the synthetic export and independently recomputed block results. |
| `dbf8f422a`, `5e5998adc` in instrumentation and `2b39bf0a4` in research | Terra medium and Astra | Terra implemented optional GPU boundaries, WARP integration and validation. Astra specified boundaries, built and ran the harness and 11 game launches, verified raw timestamps and documented observer effects and limits. |
| Instrumentation `1fa6c6aa0`, `4622202fc`, `6adaf6860` and research `8c2bbcdb5` through `a3b271ab8` | Terra medium and Astra | Terra implemented the sun CPU and GPU records, offline validators, ETW and scheduler readers and tests. Astra specified the experiment, identified the flush ordering and logging interference, built the engine and adapter, ran the serial launches and checked raw event lifetimes, scheduler coverage and timing differences independently. |
| `c96ac55f5` and `4506c79c2` | Terra medium and Astra | Terra added shared ETW build coverage and the paired analyzer. Astra ran and independently verified both dispatch series, including raw QPC intervals through Present, and wrote decision 0009. |
| `4db102cfd` | Terra medium and Astra | Terra tightened scheduler boundary validation. Astra rechecked both saved traces and the shared suite. |
| `1e12f2206`, `680334ca4`, `d773f65a8`, `fab741ac7`, `4c558bfb4`, `658d27fcb` | Terra medium and Astra | Terra built the original-format validator, serial overhead and dispatch runners, paired analysis and tests. Astra specified the experiment, built clean R4 from the owner-approved revision, identified the revision and switch mismatches, ran the series, independently checked the raw CSV and log data and documented the decision. |
| Review of `34ec39996` and instrumentation `6adaf6860` | Claude Opus 5.5 medium and GPT-6.3 Astra | Opus passed the ordered D3D11 control and flagged sample scope, window sensitivity, p99 spikes, partial counterbalancing and unresolved GPU occupancy. Astra [rechecked both windows and archived the matching profiles](phases/PHASE_1A.md#independent-phase-1a-review). |

## Phase 2 · D3D11 control

| Revisions | Contributors | Responsibilities |
|---|---|---|
| `7e3ec923e` through `13dd495bc` | GPT-6.1 Terra medium and GPT-6.3 Astra | Terra implemented immediate and deferred ledgers, COM retention, snapshots and validators. Astra integrated the approved baseline and verified nine captures. |
| `4d025b261`, `57e010f4a`, `32347e706`, `901151844`, `33e6587ac` | GPT-6.1 Terra medium and GPT-6.3 Astra | Terra implemented synchronous packet issue, readbacks, offline selection reconstruction and checks. Astra designed the A/A control, built and ran seven launches, checked raw matrices and negative cases, and documented [decision 0010](decisions/0010-live-issue.md). |
| `4239d0b24` through `922dd698d`, `354b8a964`, `2889b4c5b`, `949c915a2` | OpenAI Codex GPT-6.1 Terra medium (low for CTest registration) and GPT-6.3 Astra | Terra implemented twin draws, comparisons, lens logging, marker shader, tests and asset research. Astra specified and ran the controls, checked hashes and fault detection, and documented [decision 0011](decisions/0011-same-frame.md). |
| `caa9ded0c` through `0ee85420f` | OpenAI Codex GPT-6.1 Terra medium and low, GPT-6.3 Astra | Terra traced the presentation path, implemented context-local binding reuse, the final mirror, transition logging and offline checks. Low effort covered removal of redundant inline storage and the selected lens cross-check. Astra defined the three arms, built and ran seven launches, verified the archive counts and negative controls and wrote [decision 0012](decisions/0012-output-boundaries.md). |
| Review of `8b70fb06b..0ee85420f` | Claude Opus 5.5 medium | Checked seven archive hashes and final, lens and transition checks. Cleared initial opaque work subject to scope corrections. Identified host-only ownership changes and the A/A final check. Required complete state capture and moving history tests before broader conclusions. |
| `752ecc8dc`, `740e9f3bd` | OpenAI Codex GPT-6.1 Terra low and medium, GPT-6.3 Astra | Terra low implemented offline rebind checks. Terra medium restored geometry and shader state from the packet. Astra specified the stress control and checked the skipped groups against the captured tuples. |
| Recheck of `a56ec92cd..740e9f3bd` | Claude Opus 5.5 medium | Checked the five scope corrections, restored state, cache lifetime and all four stress archives. Cleared the scoped reference subject to documenting results and attribution. Astra checked the four normal runs separately. |

## Project retrospective

The owner requested an extensive retrospective after R5. OpenAI Codex GPT-6.3 Astra prepared the [report outline and initial evidence](phases/RETROSPECTIVE.md) during Phase 2. Add the final authors and reviewers when the report is completed.

## Phase 3 · One opaque submission

| Revisions | Models | Responsibility |
|---|---|---|
| `bf46ec87e`, `139456316`, `074baeaf1`, `de0576a6c`, `8a0cc05c7` | OpenAI Codex GPT-6.1 Terra medium | Retained creation metadata, immediate-context capture, archive and CPU checks, issue wiring and bridge build fix. |
| `db164a753`, `f530f5b33`, `01325030d`, `6cdbfc5ef` | OpenAI Codex GPT-6.1 Terra medium | Rebuilt D3D11 state, implemented D3D12 transfers, pipeline and hardware replay. |
| `031897609` | OpenAI Codex GPT-6.1 Terra low | Checked archive identity against the original issue ledger and tested rejection cases. |
| [Experiment](phases/PHASE_3.md) | OpenAI Codex GPT-6.3 Astra | Specified interfaces, selected the scope, integrated and verified builds and prepared local capture and fault controls. |
| `c55648ef2`, `6d28c77c2`, `febab9624`, `58284eb2b`, `6318672cb`, `c026ae01d` | OpenAI Codex GPT-6.1 Terra medium | Split depth planes, captured lighting, measured velocity, added the reflected history control and applied the stationary rule using original depth coverage. |
| `f6b7bab0f`, `7f545bd51`, `a074c1823` | OpenAI Codex GPT-6.1 Terra low | Validated lighting identity, kept tests active in Release and fixed GUID linkage. |
| [Decision 0013](decisions/0013-frozen-motion.md) | OpenAI Codex GPT-6.3 Astra | Measured plane layouts, checked shader disassembly, defined the fresh-run policy and verified both APIs against local captures. |
| `9d2f69777`, `db1da4866`, `6c8ea0aec`, `123128c85`, `315a1078e` | OpenAI Codex GPT-6.1 Terra medium | Added bounded ranges, PiP selection, archive and ledger checks, persistent targets on both APIs and velocity continuity tests. |
| `a1ba8b7ae`, `f4b4eb5db`, `41a250a95`, `4c0cad508`, `273615275`, `07a8d5232` | OpenAI Codex GPT-6.1 Terra medium | Captured the post-temporal GS draw and direct tonemap source, linked their textures on both devices and validated marker order and identities. |
| `56b6a0c88`, `6674fe592` | OpenAI Codex GPT-6.1 Terra medium | Added four-archive capture and offline history analysis for two consecutive frames. |
| [Decision 0014](decisions/0014-draw-continuity.md) | OpenAI Codex GPT-6.3 Astra | Defined the continuity test, identified the separate geometry shader pass, designed the resource handoff experiment and prepared the disposable runs. |
| `e6b8de1da`, `7989c1d2c`, `4e871e2e8`, `5c90d6625`, `17a211c91`, `a5cabe5a9` | OpenAI Codex GPT-6.1 Terra medium | Fixed ledger completion ordering, added half-float diagnostics, bounded colour and moving checks and direct comparison of replay dumps. |
| GS linkage investigation and `d23fb9bea` | OpenAI Codex GPT-6.1 Terra medium | Reflected the captured stages, identified the undefined output and verified the SKIN_0 fix with FXC. |
| [Decision 0015](decisions/0015-linked-colour.md) | OpenAI Codex GPT-6.3 Astra | Defined limits, verified the disposable shader override, ran the independent captures and isolated the shared blue outlier. |
| `e5b641e34`, `377962b9d`, `8dcaccc3b` | OpenAI Codex GPT-6.1 Terra medium | Added live duplicate, grouped and single-binding controls. A separate Terra worker inspected the captured pixel shader, samplers and device creation paths. |
| `b8826a707`, `609ed9e71`, `891ca9e04` | OpenAI Codex GPT-6.1 Terra medium and low | Validated the probe records. Corrected the missing VS variant and made the fixture independent of the parser. |
| `a430bfa84`, `a6f7fbd7e` | OpenAI Codex GPT-6.1 Terra medium | Added same-device retirement stress, PSO timings and per-iteration memory observations. |
| `ab6964c3b` and Phase 3 probes | OpenAI Codex GPT-6.3 Astra | Moved the tracker to its own Pages site, designed the controls, tested device flags, built and ran the probes and moving replays, and checked archived evidence. |
| `482cacbcc` | OpenAI Codex GPT-6.1 Terra low | Matched the SVG milestone order to the live checklist for out-of-order completion. |
| `8678cc2fe`, `30a785b35` | OpenAI Codex GPT-6.3 Astra | Tested shader creation time and individual exposure inputs, added colour dumps and validated the ordered logs. |
| `3c3045ca8`, `45421ac65` | OpenAI Codex GPT-6.3 Astra | Reused full-size depth, tested missing clears and added same-frame shader substitution and interface checks. |
| `3b991df93`, `ae5831a31` and the precision overlay | OpenAI Codex GPT-6.3 Astra | Checked consumed vertex streams, corrected a local name collision, generated the precision variant and measured the original and modified profiles separately. |
| Phase 3 review of 712683f1d through b61ef1d79 | Claude Opus 5.5 | Independently inspected barriers, retirement and evidence. Supported scoped opaque work subject to precision controls, wider visible ranges, formula coverage and validation. Requested shadow qualification before a combined comparison. |
| daf4ab039, 3df44b075, 3a3d67efb | OpenAI Codex GPT-6.3 Astra | Enabled GPU-based validation, audited debug reporting on failures, tested held-out captures and surveyed contiguous visible draws. |
| b75cf5640, 9d37a7b03 | OpenAI Codex GPT-6.3 Astra | Separated the copy-path lens from direct producer replay and checked omission sensitivity per draw. Coordinator rechecked the review conditions against the archived outputs. |

## Phase 4 · Opaque visibility

The project owner requested Muse workers from this phase onward.

| Commit | Model | Work |
|---|---|---|
| 075c51fc8 | Muse Spark 1.3, medium | Implemented the independent eight-corner CPU frustum test and 14 unit tests. |
| d09e35240 | Muse Spark 1.3, medium | Copied actual static visual bounds into the optional immediate-view issue log. |
| d434d5994, c7c03bc60 | OpenAI Codex GPT-6.3 Astra | Defined the candidate population, froze both view streams, separately packed the GPU input and cross-checked it with the support-point method. |
| 7bbb86713 | Muse Spark 1.3, medium | Implemented the hardware D3D11 debug device, SM5 per-camera masks and staging readback. |
| da7f3b65c | Muse Spark 1.3, medium | Implemented the geometry reader and CPU rejection cases. |
| ecdaebf30, ae1a62041, 759df1b96, bf01e3b92 | OpenAI Codex GPT-6.3 Astra | Implemented fixed-capacity GPU bins and the independent checker. Bounded the reader before allocation, corrected first-seen ID handling, ran hardware tests and recorded the results. |
| bc3ec986e, 767e61af0 | Muse Spark 1.3 | Built the counted D3D12 ID diagnostic and live caster fault injection respectively. |
| 285a74779, eb5918db6, 9819205e6 | OpenAI Codex GPT-6.3 Astra | Connected view slots to frozen ranges, implemented submission pressure and repaired indirect state and rank handling after GPU tests. |
| 52daa8f82 | Muse Spark 1.3 | Implemented the first frozen argument generator and prepared CPU test cases. Hardware integration follows separately. |
| 714f4cc82 | OpenAI Codex GPT-6.3 Astra | Corrected UAV and command-signature setup, made each indirect call consume the adjacent GPU count, kept command readback until final retirement and required full range coverage. Added offline argument verification and recorded the caster controls. |

### In-engine build preparation

| Revision or role | Model | Work |
|---|---|---|
| Two source assessments | Muse Spark 1.3 | Compared a full backend migration with a bridge-only presenter. Neither proposal alone met the short native scene goal. |
| 6c7c5bff6, 981f3a623 | Muse Spark 1.3 | Prepared the gameplay runner and paired timing analysis. A separate Spark worker wrote the yard runner collected in the same commit as the timing analyzer. |
| 368f69671, ad16a5883 | Muse Spark 1.3 | Implemented the initial D3D12 and 11On12 device path and the native composition pass. |
| e13efc48a, 992037cd5, 61dde219b | Muse Spark 1.3 | Authored depot geometry, the native yard draw and both pixel readers in separate assignments. |
| 7577bdee1, 8efd9d5d9 | OpenAI Codex GPT-6.3 Astra | Selected the architecture, implemented startup, D3D11 reference, engine loop, diagnostics, resize and focus tests. Fixed the wrapped-resource call, retirement checks, drain order, per-launch lock and Windows macro collision. |
| 3a390860c | Muse Spark 1.3 | Implemented the independent yard timing parser and synthetic tests. |
| Phase 4 independent review through a4c4b10a1 | Muse Wonder 1.0, medium | Recomputed launch statistics and checked raw ranges, fallback counts and caster controls. Accepted the negative selection decision and recommended retaining an open density milestone. |
| 0da1154b6, 9b763e9de | Muse Spark 1.3 and OpenAI Codex GPT-6.3 Astra respectively | Spark revised the rail yard background and ground detail after inspection. Codex added activity checks, AA instrumentation, the interactive launcher and image verification. |
| 0da1154b6, 7836aee58, 9291d6ecb | Muse Spark 1.3 | Revised yard art, matched TAA series analyzer and staging. |
| 9b763e9de through 35ce756b9, 16893d57b | GPT-6.3 Astra (Codex) | Engine focus and counters, FXC and sky corrections, debug queue, 11On12 surface handoff, launch verification. |
| ad3ea6c82, eb26df453 | Muse Spark 1.3 | Movement script and validator. The latter was transferred from a misplaced commit before restoring the original PiP checkout. |
| 3577d3d39 | GPT-6.3 Astra (Codex) | Added clean pre-zoom rows, motion CSV archival, paired analysis integration and separate memory diagnostics. |
| Phase 4B through ee68fbd76 | Muse Wonder 1.0 medium | Recomputed yard timings and image hashes, accepted scoped scene and timing, clarified ceiling and gameplay exclusions. |
| 9ef5eaf62, 7deb06310 | GPT-6.3 Astra (Codex) | Exported engine evidence and repaired sampler failure cleanup. |
| fd8b36e58, b7521c3f8, 89f7130d8 | GPT-6.3 Astra (Codex) | Verified motion inputs and trajectories, fixed reference ordering and connected diagnostic engine markers to a separate runner mode. |
| e3ffab91c, 784422bf8 | Muse Spark 1.3 | In-engine QPC and timestamp collection and independent Python record validation with rejection tests. |
| Phase 5 through b44528bce | Muse Wonder 1.0 medium | Independent offline review of four gameplay segments, input identity, camera drift, noise and the two diagnostic timelines. Supported deferral within the tested scope. |
| b44528bce, 258a2d9df and Phase 5 closeout | GPT-6.3 Astra (Codex) | Ran the hardware series, checked archive identities, compiled evidence, documented timeline reproduction, migration cost, recommendation and retrospective. |

## N8 · First native level (M1 through 21 December 2026)

| Revision or review target | Contributor | Work |
|---|---|---|
| `e67c85aba` (dx12-n7-interactive, 44 uncommitted files) | GPT-6.3 Astra (Codex) | N8 planning, batch design, integration base `6b0fcbb13`, coordination, documentation. Evidence publishing not claimed, v15 acceptance not authorized. See [lead checkpoint](N8_M1_LEAD_CHECKPOINT.md#v15-validation-and-the-first-moving-rigid-fixture)
| N8 M1 v5–v15 fix rounds | Muse Wonder 1.0 (coordinator through v13), Muse Wonder Full 1.0 (v14/v15) | Integration, validation, hardware operation, fix rounds 1–5, evidence collection, gate enforcement. |
| N8 M1 v5–v15 design audits | Grok 4.7 | Jitter history/lens, velocity design, FFX Halton sequence. |
| N8 M1 v5–v15 design audits | Muse Spark 1.2 / 1.3 | Descriptor lifetime, velocity, exposure, GA verification. |
| N8 M1 v5–v15 design audits | Muse Ember 1.1 | Fixture design, FP16 precision, jitter. |
| N8 M1 v5–v15 design audits | Qwen 3.8 Max | Descriptor audit, copy transitions, grade verifier. |
| N8 M1 v5–v15 design audits | Qwen 3.7 Plus | Exposure, post-processing, verifier design. |
| N8 M1 v5–v15 design audits | Qwen 3.8 Flash | Scope/velocity validation, verifier hardening. |
| N8 M1 v5–v15 design audits | Qwen 3.8 Flash Next | Presentation design. |
| N8 M1 v5–v15 design audits | GLM 4.7 Flash | OGSR profile design. |
| N8 M1 v5–v15 design audits | GLM 5.3 Flash | Closure checker. |
| N8 M1 v5–v15 design audits | Nemotron 3 Ultra | Post audit, velocity design. |
| Batch 2 coordination | Claude Sonnet 5.5 High | Fixture discovery/runner coordination |
| Batch 2 delivery | Claude Sonnet 5.5 and Codex workers including GPT-6.2 Sol | Matched R4 motion fixtures, E1–E4 HUD history and skin velocity corrections, verification and reviews. |
| Batches 3–4 | GPT-6.3 Astra coordinator and Codex workers | Scope, depth, optics, bloom, blur, DOF, post-processing and presentation through depth42. Individual credits remain in source and private handoffs. |
| [Batch 5](checkpoints/N8_M1_BATCH5.md) | GPT-6.2 Sol (Codex Medium) | Mechanical integration, label harness, private Release builds, source manifests and CPU tests. |
| [Batch 5](checkpoints/N8_M1_BATCH5.md) | GPT-6.3 Astra (Codex High) | Integration audit, matched replays, negative controls, pixel analysis, evidence and lead verdict. |
| Batch 2 verification | OpenRouter Nemotron 3 Ultra | Nemotron fixture discovery and runner tooling, Sonnet ran fixture |
| Batch 2 verification | Mistral 5 Flash | Verifier. |
| Batch 2 verification | Gemini 4 Neon | Initial verifier reviews (latest recheck pending). |
| Independent moving rigid fixture | Claude Sonnet 5.5 High | OGSR-only moving medkit in `C:\f1c\o\k8`, warped mask IoU 0.95/0.97, still camera script positions, visible mask motion. Rising 20→21 and falling 60→61 passed, apex 40→41 correctly failed. Frozen routes lack qualifying rigid motion. Verifier self-test and review pending
| Phase reviews N0–N6 | Gemini 4 Neon Medium | Independent phase reviews (historical). |
| Phase review N7 and HDR recheck | Claude Opus 5.5 Medium | Independent review and recheck (historical). |
| Lead review v5/v6/v8/v10/v13/v15 | GPT-6.3 Astra (Codex) | Offline verification of coordinator reports, binding findings, re-verification requests. Limited v15 offline checks. See [lead checkpoint](N8_M1_LEAD_CHECKPOINT.md#v15-validation-and-the-first-moving-rigid-fixture)
| Documentation audit and update | NVIDIA Nemotron 3 Ultra (OpenRouter, openrouter/nvidia/nemotron-3-ultra-550b-a55b:free) | This documentation update across R5 entrypoints, checkpoints, architecture, contributors and handoff. |
| Renderer docs folder layout | Claude Haiku 5.5 (claude-haiku-5-5) | Grouped loose phase, checkpoint, guide and native notes into folders; rewrote relative links and path references in both checkouts. |
| Batch 5 rounds 2–3 | GPT-6.3 Astra, GPT-6.2 Sol, GPT-6.1 Terra, Claude Sonnet 5.5 | Image parity, hands PN, temporal history, integration, comparison fixtures and reviews. |
| Batch 5 round 4 | Claude Sonnet 5.5, Gemini Helium, Mistral 5 Flash, GLM 5.3 Flash Free via OrcaRouter | Sonnet coordinated. Helium implemented and reviewed the temporal filter and guards. Mistral covered AA-off, fixtures and controls. GLM audited coverage gaps. |
| [Round 4 checkpoint](N8_M1_LEAD_CHECKPOINT.md) | GPT-6.3 Astra (Codex) | Verified candidate source, reproduced occlusion error, measured camera rotation and assembled the source checkpoint. |

### N8 M1 round 4 and final verification

**Updated — GPT-6.1 Terra (Codex) · 21 December 2026**

Claude Sonnet 5.5 coordinated round 4. Gemini Helium contributed temporal filtering, review, resize and occlusion work. Mistral Vibe Flash handled AA-off, controls and fixtures. Orca GLM 5.3 Flash audited coverage. GPT-6.3 Astra led final verification and produced both Extreme demos. Gemini Helium corrected the occlusion verifier and two Z.ai GLM 5.3 Flash workers investigated replay, resize, particles and depth. See [M1](native/N8_M1.md).
