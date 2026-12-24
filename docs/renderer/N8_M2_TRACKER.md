# N8 M2 · Native DX12 service removal tracker

GPT-6.3 Astra (Codex) · 21 December 2026

2A and 2B round, 22 December 2026: coordinator Claude Sonnet 5.6, workers Claude Sonnet 5.6 (two), review Muse Wonder 1.0

2C and 2D round, 22 December 2026: coordinator Claude Sonnet 5.6, workers Claude Sonnet 5.6 (two), review Muse Wonder 1.0

**8 of 8 batches verified · M2 accepted 24 December 2026 (Claude Opus 5.6, lead) · [result and limits](#integrated-acceptance)**

**State on 22 December** — the lead [verified 2A and 2B](#lead-decision-22-december-2026), [verified 2C on candidate 8](#lead-review-of-2c) and [verified 2D on a controlled replay](#lead-decision-on-2d). Ordinary R4 and hybrid still disagree. Retain the flags-off comparison alongside the controlled replay. The paragraphs below record the preparation of 21 December.

**Scope approved on 21 December** — GPT-6.3 Astra coordinated preparation and ran the controls. Claude Opus 5.5 High completed both source audits. Gemini Helium High built the private instrumentation and Muse Spark 1.3 High built the offline controls and image comparisons. No Codex workers ran. Use Opus 5.6 for any new Opus assignments. No worker or test remains active.

**2E and 2F** — Both verified on candidate 4 `5872c03b…` (2E [here](#lead-review-of-2e-and-2f-follow-up), 2F [here](#lead-decision-on-2f)). 2G and 2H are Active: the native D3D12 cutover and the debug-layer gate. The [service decisions](#service-decisions) and [original estimate](#planning-estimate-after-the-first-probe) cover the frozen profiles.

On 22 December 2026 GPT-6.3 Astra (Codex) verified 2F and updated the checkpoint with GLM 5.3 Flash (Z.ai). Claude Sonnet 5.6 coordinates 2G and 2H. Mistral 5 Flash High (OpenCode) owns the cutover. GLM handles audit tools and focused checks.

**Baseline** — `dx12-n7-interactive` at `eb0a4b3aa`. Engine and test trees match the public M1 source `f37f0f23c`. The only engine difference from the accepted private M1 source `df79b3167` is the preview label. The private M1 executable named `cand-m2.exe` remains a hybrid control. No M2 candidate has been selected.

[M2 plan](N8_M2_PLAN.md) · [Provisional staffing](N8_M2_PLAN.md#provisional-staffing) · [M1 baseline](native/N8_M1.md) · [N8 acceptance criteria](../DX12_NATIVE_PLAN.md#n8) · [Scored tracker](../DX12_NATIVE_PROGRESS.md#n8--first-native-level)

The project stands at **34/36** since M2 was accepted on 24 December 2026. Batch counts describe verified work, not time remaining. Preparation overlaps 2A and earns no separate credit.

## Preparation

- [x] Record approval, integration revision, optimized hybrid executable hash, symbols and frozen input and route hashes. See the control record below.
- [x] Run ordinary R4 separately and cross-check hybrid device creation with CDB. Keep R4 as the default.
- [x] Map the [P4 inventories](checkpoints/N8_PREPARATION_CHECKPOINT_WONDER.md#p4--inventories-and-missing-row-proof) to the initial caller census and [service decisions](#service-decisions). Carry unobserved background jobs, outside-view work and whole-queue attribution into 2A.
- [x] Map Vulkan N1–N7 components to DX12 consumers. Compare the geometry reader and static resolver with DX12 headers. Identify which shader library each fixture loads.
- [x] Probe startup privately without legacy attachment and record the first unsupported caller and stack.
- [x] Verify the offline checker on actual controls and deliberately damaged copies. Inspect paired images.
- [x] Record dispositions, interfaces, owners by responsibility, positive checks, deliberate failures and an updated estimate. Flag profile decisions before assigning work.

**Deferred until implementation approval** — Progress to the menu and first real load, retain the hybrid control and compare actual material bindings on both shader library formats before claiming equivalence.

### Control record

The private Release x64 control built from `eb0a4b3aa` without engine edits. It uses the M1 hybrid path. SymChk confirmed that the PDB matches and contains private symbols and line information.

| Artifact | SHA-256 |
|---|---|
| `xrEngine.exe` | `6A2CBEC2FA617CF198FDD026867E8F02732178477517515304E6A39A35599408` |
| `xrEngine.pdb` | `29A2244C27AACB62A40A200E8363C09157EBD440C4E0F293A0577ADA3B46EC69` |

Private archive under `V:\BzExcluded\R5-Archive\DX12\N8-M2-Prep-20261221`. Read-back verified eight files under `hybrid-control` and 296 under `bunker-control`. Each folder has a SHA-256 manifest. The former contains the symbols, binary and historical input pins.

The new OGSR-only control matched the frozen 298-row bunker route on separate R4 (`r3`) and hybrid (`h2`) launches. CDB hit `D3D11On12CreateDevice` exactly once via `CHW::CreateDevice → r5::createNativeHybrid → attachLegacy`. R5 recorded 516 direct world frames, 28 blank presents, zero unwraps and 544/544 retired. RGB bytes matched archived M1 hybrid output at plays 5 and 176 and after UI at device frames 277 and 433. Frame 176 remains unscorable for R4 image parity. This confirms that zero imports alone cannot prove service removal.

**Source audit** — See `bunker-control/dx-audit/{REPORT.md,families.csv}` by Claude Opus 5.5. The live path returns before normal R4 light queries. Confirm actual query use before assigning a replacement. Preserve shader reflection, UI texture dimensions and movie data. The CPU model path retains rigid and skinned vertex replicas in [level_model_harvest.h](../../ogsr_engine/Layers/xrRenderPC_R4/level_model_harvest.h#L244) and copies index data in [SkeletonX.cpp](../../ogsr_engine/Layers/xrRender/SkeletonX.cpp#L591). Check remaining buffer consumers before dropping duplicate allocations.

### Reuse decisions from the two audits

The private `reuse` archive contains Claude Opus 5.5's Vulkan report and 16-row crosswalk, the exact exported inputs and four CPU logs. All 11 files passed hash read-back. The comparison used Vulkan `1780ac22b` and DX12 `eb0a4b3aa` in isolated directories. The project checkout and the frozen tests were unchanged.

| Area | Finding | Preparation decision and next proof |
|---|---|---|
| Startup and teardown | Vulkan installs the Lua allocator early and guards cancellation of an unstarted collision build. DX12 initializes the allocator during resource creation. | Evaluate the two changes separately in 2B and 2G. Check early cancellation and normal R4 startup. |
| Geometry | The catalog headers have the same Git blob. All 60 reader and corruption tests passed with DX12 headers. Vulkan's world loader omits visual data used by DX12. | Reuse the reader where needed. Retain the DX12 traversal and compare the loaded catalog before removing duplicate buffers. |
| Material metadata | The vanilla control loaded `shaders.xr`. The archived GA scope run `m2-ga` loaded `shaders.ltx`. The Vulkan adapter only reads the latter. | Preserve both formats and DX12 classification. Compare stage bindings and constants against live R4 before accepting a device-free implementation. |
| UI | Vulkan exposes a device-free view extent. Its font alpha conversion and restricted shader list differ from DX12. | Evaluate the extent helper independently. Compare text, loading, cursor and movie crops before changing capture ownership. |
| Visibility and rendering | Live traversal returns before the normal R4 light query phase. Actual residual calls still need counting. | Measure occlusion calls, deferred contexts and visible IDs before proposing replacement GPU services. Keep counters for selected sites separate from whole-process proof. |

**Static material test** — The Vulkan resolver passed 38/38 tests with its own headers and 34/38 with DX12 headers. Swapping only [level_gloss.h](../../ogsr_engine/Include/level_gloss.h#L66) back to Vulkan restored 38/38. DX12's own 78 targeted gloss, texture and static material tests passed. The Vulkan table contains 23 layouts. DX12 recognizes 15 additional regular variants plus two interactive terrain variants. The vanilla control at play 5 actually used `deffer_base_lmh_aref_steep-hq`, absent from that table. The four failures concern classification and missing layouts. They do not establish that all 17 variants occur on the frozen routes.

**Stage presence matters independently of the shader name.** Twelve DX12 bridge headers test hull or domain shader handles. For example, [model harvest](../../ogsr_engine/Layers/xrRenderPC_R4/level_model_harvest.h#L115) passes both bits to the [model classifier](../../ogsr_engine/Include/level_model_surface.h#L111). Empty wrappers are legal. Nulling every handle would also erase valid tessellation and break PN hands. In 2B expose explicit stage presence from the compiled metadata. Check a PN pair, a flat pair with empty wrappers and a corrupted one-stage pair before changing the consumers.

**2F profile check.** The OGSR bunker input `ref.ltx` and the GA scope runner's pinned `profile-taa.ltx` (SHA-256 `E8254422D22C9E4DBCE57D140ADAB57731D4725144679F35B2C82F82AC1119FE`) both turn off `ssfx_shadows_enable` and `ssfx_sss_enable`. Keep the [extreme preview limitations](native/N8_M1.md#private-extreme-demos) separate. The strict archived GA log names the `models_light_red` shader files but contains no omission or rejection for that pass. File discovery cannot prove draw coverage. Reconcile R11 and R14 with issued draws before assigning any shader work.

### First dependency and measured calls

Gemini Helium High built the private Release patch against `eb0a4b3aa`. GPT-6.3 Astra reviewed the patch and ran the OGSR-only controls. Source and binaries remain outside the checkout.

| Private artifact in `site-audit/probe` | SHA-256 |
|---|---|
| `probe-vs-eb0a4b3aa.patch` | `198567759031045F2E63765CFAEDF6C835E3D377256849968040009FF2EFB489` |
| `xrEngine-M2-probe.exe` | `35CBA5B2286DE8E475B515CEE2F13449910B746C7B80DBF5D9E3D0AF986E4524` |
| `xrEngine-M2-probe.pdb` | `8E1E673F049E5DB2858DEC295C15282BECDB7904873A03A8526C9628781E178D` |

**First blocker.** The private probe created and released a temporary native D3D12 core before legacy attachment. The CDB stack in `p2` reached `Startup → CRenderDevice::Create → dxRenderDeviceRender::Create → CHW::CreateDevice` and stopped immediately before [CreateDeferredContext](../../ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp#L296). The guard counted one intercepted attempt, issued no context call and returned exit 1 without an access violation or completion marker. Neither monitored D3D11 creation export fired. The R4 and hybrid controls each hit their respective export once. The initial `p1` run missed the inlined stop symbol. `p2` caught it with a wildcard breakpoint. Combining the private stop flag with R4 in `i1` stopped at `invalid_flags` with all counters zero and exit 1.

**Matched control.** The R4, hybrid and audit-disabled launches all matched the 298-row route SHA-256 `674FE2EBDF5113B35372358DAAA754DA9C043E57E3A60640D6929D7128E457A1`. The table counts attempts at selected source locations for the entire launch. R4 zeroes for R5-specific sites say nothing about R4's own presentation or queue. Use the patch for exact locations. Several line numbers in the private handoff are stale.

| Selected site | R4 `r4` | Hybrid `h3` | Decision and next check |
|---|---:|---:|---|
| `device11` / `on12` | 1 / 0 | 0 / 1 | Keep ordinary R4 selection. Reject hybrid as a native-only candidate even when its import count is zero. |
| `deferred` / `quad` | 9 / 1 | 9 / 1 | Separate context allocation from work actually recorded. Trace deferred list completion and execution. Check [quad creation](../../ogsr_engine/Layers/xrRender/dxRenderDeviceRender.cpp#L20) after startup is separated. |
| `shader` / `level_vb` | 235 / 27 | 235 / 27 | Preserve reflection and shader metadata. Compare geometry digests and reject residual [legacy vertex allocation](../../ogsr_engine/Layers/xrRenderPC_R4/r4_loader.cpp#L610). |
| `ui_draw` | 13,268 | 13,268 | Attribute the [UI calls](../../ogsr_engine/Layers/xrRender/dxUIRender.cpp#L191) to loading, gameplay and overlays before removing legacy submission. Require a missing-widget control. |
| `occq` | 4,258 | 0 | No enabled [query starts](../../ogsr_engine/Layers/xrRender/r__occlusion.cpp#L51) observed on the hybrid route. Defer replacement until an observed consumer needs it. Compare ordered visibility separately. |
| `flush` / `unwrap` | 0 / 0 | 547 / 0 | Inspect R5 immediate-context dependencies in present, drain and destruction. Verify shutdown and fence retirement without a D3D11 context. |
| `execute12` / `present` | 0 / 0 | 544 / 544 | Both hybrid runs retired 544 frames. Correlate queue execution outside the instrumented present path before claiming completeness. |

With the same private build and audit disabled, `h4` emitted no audit rows. All 112 sampled files at play 5 and UI device frame 277 matched `h3` byte for byte. The main colour and post-UI outputs at those frames also matched the unmodified `h2` control. All three new positive launches passed the existing startup validator.

**Coverage limit.** The private patch aggregates 12 counters. It cannot attribute per-view or background work, count internal 11On12 submissions, detect every missing call site or establish that a context was used merely because it was created. Its fixed `dropped=0` footer cannot measure loss in a future event stream. 2A remains open.

### Offline verification

The original checker rejected ordinary R4 by requiring both an 11On12 creation and a positive R5 present count. Muse Spark corrected those assumptions and added renderer-specific breakpoint checks. On R4 the checker now requires one ordinary D3D11 creation, zero 11On12 creations and zero calls at the R5 execution and present sites. On hybrid it requires the opposite creation counts and checks the audit present count against both presentation and retirement.

The lead reran all 28 unit tests and verified 16 expected outcomes against archived controls and modified copies.

| Cases | Observed outcome |
|---|---|
| Instrumented `h3`, `r4` | Both accepted in their respective modes with CDB and startup checks |
| Clean `h2`, `r3` | Both passed as uninstrumented baselines only |
| `r2`, `h1`, `p2`, `i1` | Rejected route drift, truncated world output and both stopped probes |
| Hybrid submitted as native | Rejected. The partial checker cannot certify native-only operation. |
| Seven altered `h3` logs | Rejected a missing zero-valued query row, an unknown job, missing audit end, missing engine shutdown, a dropped record, a present-count mismatch and a malformed payload |

The private `offline` archive contains 36 hash-verified files. Its manifest SHA-256 is `AD6F42B11FACB3DC304BA79E45547ED99DDA617A799410D78899285A8691F391`. Use `verified-checks/results.txt` for the final verdicts. The original `checks/out/lead-*.json` files preserve the first checker run, including the false R4 rejection.

### Visual baseline

The paired contact sheet compares the new clean hybrid control `h2` with M1 `m2-0`. Visual inspection showed the same trader and counter at play 5, inventory and cursor at device frame 277, and HUD and objective text at device frame 433. All three pairs had zero differing RGB pixels. This measures repeatability across hybrid builds. R4 parity remains a separate test.

Play 176 corresponds to device frame 433. In both runs, all 3,686,400 pixels had nonzero RGB in at least one channel in `main.pre_pp.raw`. Both `main.phase_pp.txt` records show `status=run`, packed colour `0xca000000` and zero brightness. The [last colour calculation](../../ogsr_engine/Include/level_post_pp_shader.h#L54) therefore returns black for every scene pixel. The post-UI capture still has 225,376 nonblack pixels. Keep this scene frame unscored. For a future black frame, check the pre-pass plane, packed colour, brightness and post-UI image before diagnosing a lost world draw.

### Service decisions

The archived source inventory in `bunker-control/dx-audit/families.csv` links individual call sites to the P4 ledger. The following assignments describe responsibilities for a future implementation. They start no work. The probe measured only the sites listed above.

| P4 service / batch | Responsible area and decision | Required evidence | Deliberate failure |
|---|---|---|---|
| S08, S12 · 2A | Audit owner correlates each queue execution with its recorded list, context, thread, phase and view. Keep tool and background activity separate. | Reconcile startup through exit against an external trace. Distinguish R4, hybrid and native. | Unknown background list, dropped row or missing shutdown |
| S02 · 2B | Startup owner extracts the CPU allocator and factory initialization before Lua starts. | VM on and off, early cancellation and ordinary R4 | Omit allocator registration |
| S03 · 2B/2C | Resource owner retains CPU geometry, shader reflection, bindings, stage presence and texture sizes without a device. | Compare both shader libraries, catalog digests, unload and reload | Alter a stage, remove a blender or force a legacy buffer |
| S04, S05 · 2D | Traversal owner retains CPU visibility and ordering. Remove unused streams and deferred pools only after tracing their consumers. | Ordered light, caster and visible IDs in each view, plus deferred list ownership | Inject a query or a deferred submission |
| S06 · 2E | UI owner separates primitive capture, dimensions and decoded movie frames from D3D11 submission. | Loading, pause, cursor, font alpha and return to gameplay | Drop a widget or movie frame |
| S07, R01–R11, R14 · 2E/2F | Render owner keeps per-view history and M1 passes. Reconcile effect families against issued draws and pixels. | Include lens, active-item UI and outside-view work in the appropriate profile | Omit a required draw or contaminate main history with PiP |
| S01, S10, R12–R13 · 2G | Device owner moves list allocation and presentation off legacy attachment, removes the surface and flush dependency and preserves fence retirement. | Cold launch, reset, drain, exit and independent R4 launch | Restore hybrid attachment or leave an unmatched list |
| S09 · 2H | Debug owner retains D3D12 diagnostics through teardown. | Zero unsuppressed warnings and errors, with logs | Inject a warning |
| S11 · M3 | Engine owner preserves simulation, scripts, audio and input. | Keep route checks now and run ordinary gameplay separately in M3 | Reject a changed replay route |

Preserve all required frozen draws. Before expanding coverage, settle the status of interactive-only effects, debug overlays and movie playback outside the scripted routes. The two positive bunker runs do not establish which loading or outside-view widgets were represented by each UI call.

### Planning estimate after the first probe

Allow **32–58 elapsed AI hours after preparation** for the frozen profiles. This is a planning judgment with one integration lead and one GPU queue. The original implementation and qualification allowance was 31–56 hours. Avoiding a speculative occlusion rewrite helps, but 12 stage-handle consumers, incompatible static layouts and two shader library formats limit the upside from reuse.

| Work | Hours | Next estimate trigger |
|---|---:|---|
| 2A and 2B | 6–10 | First device-free startup that reaches metadata with a complete submission audit |
| 2C and 2D | 10–18 | One real material family agrees across both formats and the remaining contexts have identified consumers |
| 2E and 2F | 7–13 | Loading and menu comparisons, then reconciliation of the first gameplay frame |
| 2G and 2H | 4–7 | First complete native-only run, including teardown and a debug warning breakdown |
| Integrated qualification | 5–10 | Full frozen campaigns and deliberate failures on the same candidate |

Re-estimate at the menu and first real material comparison. This probe stopped before both. Additional preview-only effects, a required query replacement or a wider UI mandate would need separate estimates. No assumption here relaxes a frozen gate.

## Batch status

Use **Pending → Active → Verified**. For **Blocked** or **Deferred**, record the reason, owner and next action below. Reopen affected rows when the candidate changes. Link the evidence before marking a row verified.

| Batch | Status | Owner | Proof required | Evidence |
|---|---|---|---|---|
| 2A · Process audit | Verified · candidate 3, documented scope | Lead | Trace creation through shutdown and reconcile queue execution with recorded work. Independently cross-check counts. Reject hybrid startup even with zero imports, an unknown submission, a missing row and missing shutdown. | [Decision](#lead-decision-22-december-2026), [round 1](#2a--process-audit), [limits](#limits), [preparation controls](#offline-verification) |
| 2B · CPU startup | Verified · candidate 3, documented scope | Lead | Verify allocator, factory, scripting and metadata initialization without D3D11. Cover shader VM on and off, failed startup and normal R4. | [Decision](#lead-decision-22-december-2026), [round 1](#2b--cpu-startup), [limits](#limits) |
| 2C · Resource loading | Verified · candidate 8, documented scope | Lead | Match geometry, texture, state and shader metadata per family through unload and reload. Reject a legacy allocation. | [Decision](#lead-review-of-2c), [round 2](#2c--resource-loading), [limits](#round-2-limits) |
| 2D · Remaining GPU services | Verified · controlled replay and unchanged hybrid baseline | Lead | Account for observed streams, queries, jobs and deferred lists. Match ordered visibility and shadow lists. Reject a translated call. | [Decision](#lead-decision-on-2d), [round 2](#2d--remaining-gpu-services), [limits](#round-2-limits) |
| 2E · UI and loading | Verified · candidate 4, documented scope | Lead | Verify loading, menus, pause, overlays and return to play. Inspect text, cursor and input. Detect a missing widget or blank substitute. | [Candidate 4](#round-3-2e-and-2f-candidate-4), [lead review](#lead-review-of-2e-and-2f-follow-up) |
| 2F · Draw coverage | Verified · candidate 4, sampled profiles | Lead | Reconcile required materials, particles, transparency, first-person and outside-view work. Explain count changes with pixel evidence. Detect a missing required draw. | [Candidate 4](#round-3-2e-and-2f-candidate-4), [follow-up](#lead-review-of-2e-and-2f-follow-up) |
| 2G · Native cutover | Verified · cand17, frozen profiles | Sonnet coordinator | Verify cold launch, presentation, reset and teardown without 11On12. Recheck the hybrid negative and launch R4 separately. | [Acceptance](#integrated-acceptance) |
| 2H · Debug validation | Verified · cand17, native runs | Sonnet coordinator | Group messages by ID and source from 2A. Recheck after cutover. Require zero unsuppressed warnings and errors and detect an injected warning. | [Acceptance](#integrated-acceptance) |

Keep the audit active through 2H. Start 2D alongside 2C only after the interfaces and file ownership are settled. The private startup probe does not complete 2G.

## Lead decision, 22 December 2026

Lead: GPT-6.3 Astra (Codex), 03:24 Warsaw. Recorded by the coordinator's writer.

**2A and 2B are Verified for candidate 3 (`d0916ce8…`), at the documented scope.** 2 of 8 batches are verified. N8 stays at 33/36. 2C and 2D are authorized.

| Lead check | Result |
|---|---|
| Identity | Patch and executable hashes and 73 target blob IDs verified. |
| Audit tools | The 81 tests of candidate 3 rerun. |
| Audit verdicts | `k1` and `k2` accept. `k5` and the false native claim reject. |
| Outputs | 112 dumps of `k1` and `k3` equal `s2`. Complete digest lines compared for `def`, `ghi` and `jk`. |
| No-legacy | CDB run `kv`: no D3D11 or 11On12 creation and no submission, controlled stop. No menu claim. |

**Shader data wording, corrected.** For candidate 3 the vanilla digests with and without tessellation were compared three ways (R4, hybrid, no-legacy). The GA `shaders.ltx` digest was compared two ways only, R4 (`kj`) against no-legacy (`kk`). A later GA hybrid run of candidate 3 (`gh`) produced the same digest, `6affc9d3462630a0`.

**`M7`, early cancel.** Accepted on `km`, `kt` and `ku` together with the launch-failure tests. `WM_CLOSE` is consumed by `Device_wndproc.cpp:29` in the baseline too. Abandoning a live load with consumers attached is deferred to M3; revisit it if load or teardown paths change in 2C or 2G.

## Round 1: 2A and 2B

Coordinator Claude Sonnet 5.6, workers Claude Sonnet 5.6 (two), review Muse Wonder 1.0 · 22 December 2026

At the coordinator handoff both batches awaited review on top of `09df80cf2`. The lead later [verified both](#lead-decision-22-december-2026). Candidate 3 passed the whole matrix, 46 of 46 checks.

| Artifact | SHA-256 |
|---|---|
| `xrEngine.exe` | `d0916ce855ecf63fa2810773c2c9f3b94480eaf7b15bd3f8dc1e0caca2e32d56` |
| Engine, test and tool patch against `09df80cf2` | `8903bf6b5baa74e9b51a20a8e0ed867661dc02b678546ed376b4823f499a1b10` |

Evidence is outside the repository: candidate copies in `D:/N8M2/cand3`, runs `D:/m2r/k1`–`ku`, judge `D:/N8M2/verify.py`, its output `D:/N8M2/verify-k.txt`, and reviews `D:/N8M2/review/{REVIEW,RECHECK,RECHECK2}.md`. All three candidates and all runs are archived and hash-verified under `V:\BzExcluded\R5-Archive\DX12\N8-M2-2AB-20261222`: `runs/` holds the first round, `runs2/<name>` the later runs including `k*` and `w1`–`w6`, `cand1`–`cand3` the candidates, and `reports/` the reviews, worker reports, patches, scripts and `verify-k.txt`. Tool use: [audit README](../../tools/renderer_research/audit/README.md).

### 2A · Process audit

| Check | Observed |
|---|---|
| Hybrid audit (`k1`) | Accepted. External CDB count equals the in-process total, 2,347 = 2,347 submissions. Teardown tail 0 D3D11 / 0 D3D12. |
| R4 audit (`k2`) | Accepted. 0 = 0 D3D12 submissions. Teardown tail 0/0. |
| Injected background submission and stray D3D11 call (`k5`) | Rejected for both. |
| Damaged or misused copies of the real logs | Rejected: native claim, missing end line, missing row, dropped record, truncated log, wrong executable, missing CDB log, unrequested diagnostic capture, extra device, missing tail record, tool slot not allowed. |
| Clean hybrid and R4 (`k3`, `k4`) | Route matches the frozen `674FE2EB…` route, exit 0, no audit rows. Hybrid retired 544/544. |
| Dumps (`k1`, `k3`) | 112 files byte-equal to the preparation probe build (run `s2`). |

Allowances on this PC, by module and call slot only: `rtsshooks64.dll` `ClearRenderTargetView` (RivaTuner overlay) and `nvapi64_impl.dll` `CreateBuffer` (driver). The deferred context of the frozen UI capture is reported as diagnostic work, accepted only with `--diag game/outside`.

### 2B · CPU startup

| Check | Observed |
|---|---|
| Metadata digests | Identical, 477 passes. Vanilla `shaders.xr`, R4 = hybrid = no-legacy: `37b275b14eab886c` with tessellation, `935e3bfd13978516` without. GA `shaders.ltx`, R4 = no-legacy: `6affc9d3462630a0`; a later hybrid run (`gh`) matched. |
| Stage presence | 26 tessellated pairs with tessellation on, 0 corrupt. 24 PN passes, 19 accepted by the model classifier, 0 broken. |
| Skipped shaders | One, `deffer_impl_flat.vs`, absent from the data. |
| No-legacy startup | Stops at `dynamic_stream`, exit 1, without creating a D3D11 device. The persistent game object is not constructed. |
| Negatives | Stop as intended: `cancelled`, `quad_ib` (shader VM off), `allocator_missing`, `stage_pair`, `blender_missing`, `legacy_buffer`, `invalid_flags`. |
| Cancel of a threaded collision build (`kt` R4, `ku` hybrid) | Released while pending; the run then completed the frozen route. |

CPU tests: 1,152 passed, 0 failed. Audit tool tests: 81 passed.

### Review findings

| Round | Result |
|---|---|
| Review of candidate 1 | 0 blocker, 5 major, 6 medium, 3 minor. No R4 or hybrid regression confirmed. All but `m3` (digest runs differ from plain runs, by design) were assigned for fixing. |
| Re-check of candidate 2 | 8 closed; `M2` (foreign device routes), `M4` (teardown tail) and `M7` (early cancel) partly closed. |
| Second re-check, candidate 3 | `M2` and `M4` closed, no new blocker or major defect. `M7` stays partly closed: see the limits. |

### Limits

* Native-only success is not claimed anywhere. Hybrid still creates the D3D11On12 device.
* The menu is not reachable in 2B. The next dependencies are the dynamic stream, the quad IB and render targets.
* `WM_CLOSE` during loading is ignored by the preparation probe build, candidate 2 and candidate 3 alike (`w1`–`w6`, R4 and hybrid). Close was sent about 3.1 s into loading; the run completed the frozen route with exit 0 (hybrid 544/544). There is no engine cancel path.
* Abandoning a live level load with consumers already attached is untested; the lead deferred it to M3.
* 5 of the 24 PN passes use names the model classifier does not know. Both stages are present.
* Bumped, non-skinned model materials cannot compile (`P_old`), in the normal game too.
* The audit does not see calls on a D3D11 device the engine did not create (the run is rejected for the creation instead), devices made outside the five D3D11 creation exports it breaks on, COM `Release`, or anything after the process's last TLS callback. See the audit README.
* Audit runs are unsuitable for timing.
* The two module allowances are specific to this PC.

## Round 2: 2C and 2D

Coordinator Claude Sonnet 5.6, workers Claude Sonnet 5.6 (two), review Muse Wonder 1.0 · 22 December 2026

**At the coordinator handoff, both batches awaited review** on top of `09df80cf2`. See the subsequent [2C](#lead-review-of-2c) and [2D](#lead-decision-on-2d) decisions. The overnight approval for 2E and 2F expired. No milestone change.

| Artifact (final candidate 8) | SHA-256 |
|---|---|
| `xrEngine.exe` | `b9feb7a7d2e06e5228fadfadcd917596b56786aad15d04218168ebecbca477a7` |
| `D:/N8M2/integrated-final.patch` against `09df80cf2` (engine source of candidate 8) | `917d873fd1669eb587fe2e391ad93dab6022c64c158854b67e25bb7fd5273d8c` |

These documents changed after that patch was made; the full diff with them is `D:/N8M2/integrated-final-docs.patch`.

The matrix is `D:/m2r/l*` and `j*`. The judge is `D:/N8M2/verify4.py`, with its output in `D:/N8M2/verify-l.txt`: **86 checks pass and 1 fails, the 2D R4-against-hybrid gate.** CPU tests: 1,158 passed, 0 failed. Audit and comparison tool tests: 123 passed.

### 2C · Resource loading

| Check | Observed |
|---|---|
| Asset catalog, R4 = hybrid = no-legacy, over unload and reload, texture format included | Equal on vanilla and GA data. |
| Own buffers: `plitka1` (non-skinned) and `dog_bulterier` (skinned, 2 parts) | Loaded bytes equal the file bytes in R4, hybrid and no-legacy, over reload. An altered byte is detected. |
| Legacy level buffers | 0 in no-legacy (R4 creates them). |
| Negatives | All detected: the catalog, texture, legacy buffer, bad level and model-byte negatives of the matrix. |

Limits:

* The engine probe checks skinned hardware vertices for reload identity. The lead independently checked the conversion below. No-legacy creates no hardware vertex buffer.
* Two assets only. There is no registration with the persistent game object. Soft skinning, 3- and 4-link meshes, tree and LOD visuals are untested.

### Lead review of 2C

GPT-6.3 Astra · 22 December 2026 · **Verified on candidate 8 for the tested families.** No M2 milestone credit.

I checked the executable hash in the 20 accepted matrix runs `j1`–`jk`, including the deliberate failures. The ordered catalog records matched across R4, hybrid and no-legacy in both installs. The 1,330 vanilla and 2,070 GA texture rows include both loads. R4 reported 41 and 50 legacy level buffers respectively. No-legacy reported zero and stopped at `render_target`.

I reran the archive reader against the vanilla installation and independently packed the dog's two hardware vertex streams from the source mesh. The 84,392-byte two-link and 5,580-byte one-link streams matched the R4 and hybrid readback hashes on both loads. The altered position bit gave the predicted different hashes in both modes. All three modes rejected the corrupted model. These checks cover the sampled layouts only. They do not prove menu startup or a device-free rendered frame.

Offline checks and results are in `V:/BzExcluded/R5-Archive/DX12/N8-M2-lead-20261222/2C`. The inputs are in the sibling `N8-M2-2AB-20261222` archive. I checked the archived candidate and all 40 log and identity files against the working copies. The audit suite passed 123 tests.

### 2D · Remaining GPU services

| Check | Observed |
|---|---|
| Trace | No query and no D3D11 job on the live path. The only command list is the UI reference capture's. |
| No-legacy | Creates the dynamic streams and quad IB in CPU memory and stops at `render_target` (2G). |
| Translated calls | Injected query, deferred list and both are rejected. |
| Hybrid before and after 2D | Lists equal the pre-2D digest-only build. |
| **R4 against hybrid gate** | **DIFFERENT, 288 of 288 paired views:** sun 258, local 232, dynamic view list 1, particles 1. Static view lists are equal. |
| Provenance, plays 0, 59, 73 and 150 | All 77 one-sided sun casters have `reached=0`: the sun walk did not reach their sector, so leftover frustums decided them. |
| R4 with `r_mt_lights off` | R4 never casts more sun dynamics than hybrid. Hybrid still has extras. R4 (MT off) against hybrid: sun 257, local 231. |
| MT-off view-list change | A digest bug, fixed: local-light walks overwrote the view's list. |
| Sun depth, plays 0, 59, 73 and 150 | R4 maps with MT on and off are identical in all 12 cascade maps, and A/A runs are identical: **the R4-only casters add no depth in those plays.** R4 and hybrid maps differ in texels, but 0 receivers flip. |

Limits of the candidate 8 evidence before the lead experiments below

* Engine-level depth sensitivity for dynamic casters. The digest negative drops a view object only, and the depth tool's sensitivity is shown on synthetic maps.
* The depth result covers four plays and receivers in the main view.

### Lead investigation of 2D

GPT-6.3 Astra · 22 December 2026. Claude Sonnet 5.6 High wrote the traversal probes and comparison tools in two separate assignments. The lead ran the locked OGSR-only replays, inspected the captured planes and cross-checked the face identities.

Keep the ordinary R4 comparison visible. Use a separate paired reference replay to isolate whether removing services changes the work submitted for the same simulation state and the same sector traversal. Do not copy stale sector state into the hybrid renderer. The reference experiment does not authorize changing gameplay.

**Repeat rule.** Compare at least two distinct R4 launches on the same executable, profile, inputs and route. Only a main-view dynamic list or particle count that actually varies between R4 runs may match any complete R4 observation at that play. Never mix individual items or use a numeric tolerance. Check static geometry, lights and shadow lists against every repeat. [The wrapper](../../tools/renderer_research/audit/vis_r4_repeat.py) also checks for missing views, bad launch provenance and omission controls. [The original comparator](../../tools/renderer_research/audit/vis_compare.py) still reports the raw differences.

**First experiment** · Release `48d57e95`. Four R4 runs in each group differed only in particle counts at play 73 (69 or 71). The normal comparison still failed on sun lists in 258 views, local lists in 232 and dynamic lists in two. With `-r5_sfresh`, both renderers tested dynamic casters only through sectors visited by the current shadow traversal. All 864 cascades and 3,367 shared local faces then matched by identity and ordered digest. The two remaining dynamic differences were both crow 684, at plays 59 and 66. Neither qualified for the repeat exception.

* R4 can skip local faces by query. The existing comparison requires every R4 face in hybrid. Of 2,438 extra hybrid faces, 53 observations across nine sampled frames had no potential lit receiver in the captured main view. The other frames remain untested for pixel impact.
* At play 287 the current-traversal experiment changed 367 R4 near-cascade depth texels near the trader's door. No sampled comparison flipped within the tested four-texel footprint. This check does not model all filtering or bias. Keep the experiment opt-in.
* Dropping a current NPC visual from sun cascade 1 at play 150 changed exactly 605 depth texels in both renderers. Dropping the trader from one local face at play 0 changed 6,233 hybrid shadow texels. Over 1,000 final pixels changed by more than four codes in each renderer. These are real draw omissions. The original comparator rejected both. Run `zq6` failed the route pin and was excluded.

Cold evidence lives under `V:/BzExcluded/R5-Archive/DX12/N8-M2-lead-20261222`. See `reports/lead/REPORT.md` for the run keys, `reports/leadB2/NOTES.md` for the repeat controls and `runs/zq*` for raw evidence. Use D: or E: for active tests, AgentMutex through cleanup per run, and verify archive hashes and replay paths before retiring duplicates.

### Lead decision on 2D

**Verified for the service-removal comparison on 22 December 2026.** GPT-6.3 Astra ran and judged the tests. The same engine worker used Claude Sonnet 5.6 Low for the crow timing control. Release x64 SHA-256 `8ff1ae394910534feaa643dae2c00aa54dc1fc71f3f2dc5be61d027bdd2ca6da`. The build passed 1,159 CPU tests. The lead reran all 165 audit tool tests successfully. Candidate 8 remains the source of the service audit, CPU stream, translated-call and no-legacy results above.

The owner allowed approximate matching where identical R4 repeats disagree and delegated the comparison design to the lead. The paired test answers whether the two paths submit the same ordered work given the same simulation and traversal state. It changes the reference in that experiment. It does **not** close the ordinary gameplay parity gap.

| Test | Result |
|---|---|
| Ordinary reference replay, `zp6` vs `zp7` | **DIFFERENT**. Sun 258 views, local 232, main dynamic 2 and particles 1. No crow control records. Hybrid matched both the pre-2D digest build `lz` and first diagnostic `zq9` with `--exact` across 288 views. |
| Paired reference, `zp1`–`zp4` R4 vs `zp5` hybrid | **Passed**. All 55 flying crows stepped in ID order before traversal. Their per-frame position hashes, steps and deltas matched across 288 views. Exact static, dynamic and light lists, 864 sun cascades and 3,367 shared local faces. No missing R4 faces. The 2,438 extra hybrid faces remain. No possible lit receiver for the 27 extras at the five sampled plays. |
| Particle repeat at play 73 | R4 gave 69, 71, 69, 69. Hybrid gave 71. `zp2` vs `zp5` passed the original comparator without an exception. All 85 sampled R4 planes were byte-identical between `zp1` and `zp2`. One covered field and zero uncovered differences over the four repeats. |
| Engine omissions | `zp8` and `zpa` removed the NPC. `zp9` and `zpb` removed the trader. All four failed comparison in the expected shadow family. The 605-texel sun change and the 6,233-texel hybrid local change reproduced. Final trader changes above four codes covered 1,012 R4 and 1,795 hybrid pixels. Flight hashes stayed fixed. |

Use the frozen OGSR bunker route ending in `457A1`, with the full hash recorded below. Capture plays `0,59,66,73,150` with matching `-r5_vis_ids`. Add `-r5_sfresh -r5_crow` to **both** reference replays. Require `R5CROW armed=1 sfresh=1 reference=1` and matching per-play step records. The crow switch alone is inert. Keep both switches out of the ordinary regression. Run the following from the checkout against the archived logs.

```powershell
$root = 'V:/BzExcluded/R5-Archive/DX12/N8-M2-lead-20261222/runs'
$audit = 'tools/renderer_research/audit'
py -3.11 -B "$audit/vis_r4_repeat.py" --r4 "$root/zp1" "$root/zp2" "$root/zp3" "$root/zp4" --hybrid "$root/zp5" --expect-views 288
py -3.11 -B "$audit/vis_compare.py" --r4 "$root/zp6/game.log" --hybrid "$root/zp7/game.log" --expect-views 288
```

Expect exits 0 and 1 respectively. See `reports/lead2` in the same archive for `crow-check.py`, the face-by-face cross-check, the rejection evidence and the integrated patch. Route SHA-256 `674FE2EBDF5113B35372358DAAA754DA9C043E57E3A60640D6929D7128E457A1`. Recheck both comparisons at integration. M2 still requires native cutover, debug validation and full requalification.

### Audit

| Item | Observed |
|---|---|
| `h5` (candidate 8) | Reconciles with CDB and accepts. |
| Extra record in `wb` | Did not reproduce and stays unexplained. `wb` is not a clean control. Adjacent identical records also occur in a run that reconciles. |
| D3D12 present cap, 2 × presents + 1 | Lead-approved diagnostic. It is a whole-run total, not a per-present pairing. DXGI's Present-internal submissions are attributed separately. |
| D3D11 allowances | Native rejects them. |

### DXGI behaviour on this PC

Since about 07:00 on 22 December DXGI issues D3D11 calls of its own on R4 and two present submissions per present, also with candidate 3 (`w7`, `wb`), so neither 2C nor 2D caused it. The checker labels them by scope and calling module:

| Label | Made by `dxgi.dll` inside | Accepted for |
|---|---|---|
| `present-internal` | the engine's `Present` | R4 and hybrid; D3D12 submissions at most 2 × presents + 1 |
| `runtime-swapchain` | the engine's `CreateSwapChain*` or `ResizeBuffers` | R4 only |

Neither is accepted for a native claim.

### Rejected runs

`h2x`, `h5x` and `j2x` were rejected for input interference and are kept. `jf-x` to `jk-x` ran the digest executable by a script error and were rerun.

### Review findings

| Review | Result |
|---|---|
| `D:/N8M2/review/REVIEW-CD.md` | One evidence blocker, since covered by runs, then code and checker findings that were fixed. |
| `D:/N8M2/review/RECHECK-CD.md` | `F2`, `F8`, `F9` closed; `F3`–`F7` partly closed. |
| `D:/N8M2/review/RECHECK-DXGI.md` | No leak found in the DXGI labels. |
| `D:/N8M2/review/FINAL-REVIEW.md` | The depth compare's missing receiver floor and the stale sun flag are fixed in candidate 8. The other findings are the limits above and below. |

### Round 2 limits

* The movie upload comparison covers at most 3 movies, at 500 ms.
* A device reset in no-legacy logs `device_reset` and returns; it is unreachable before `render_target`.
* The menu is not reached.
* The DXGI labels trust the audit's scope attribution; the checker does not check their thread, phase or volume beyond the cap.

## Round 3: 2E and 2F (candidate 4)

**Author — Claude Sonnet 5.6** · 22 December 2026 · coordinator Claude Sonnet 5.6, workers Claude Sonnet 5.6 (two, Low), review Gemini Neon (Medium), which [approved both batches](#round-3-evidence). This section records the initial submission. The [lead decision](#lead-decision-on-2f) follows the recheck.

Base `7021d752c`, uncommitted. Exe `5872c03bea1a7f2ba15d3a96dfebe3b21524e4a1c028a45d0c174de9d50efdb8`. Engine source `D:/N8M2/EF/integrated-review.patch`, SHA-256 `ff0f0e69a4eb4ca082f0c3992a53f993193c0a90412fcc0cb61b59d5f4b9ebbf`. CPU tests 1,165, coverage 23, UI checker 7, audit 165.

### 2E · UI and loading

* **Fixed** — R5 showed a black loading screen. Loading is now captured. The UI is capture-only and movies are decoded on the CPU.
* **Positives** — load, boot, pause, inventory and console match R4 in the checked crops.
* **Negatives** — 7 injected faults are rejected: no loading capture, blank UI, menu widget, menu text, cursor, HUD and frozen movie.
* **Limits** — the new console and tutorial capture paths are not exercised in game. The 3D PDA and detector screens are unreachable in this data. Movies on 3D world surfaces keep the D3D11 path, as described in `E/REPORT.md`. Text crops are coarse (level 48). This is not the 2G cutover.

### 2F · Draw coverage

* **Fixed** — CAS and the sun flare were omitted and are now drawn. They change final images: the error against R4 falls at plays 5, 20 and 65 and is unchanged elsewhere. With CAS off, the dumps are byte-equal to the earlier ones.
* **Positives** — OGSR coverage and GA main and PiP coverage pass.
* **Negatives** — omitted flare, CAS off, PiP history contamination and offline row removals are detected.
* **Limits** — lights and shadow workers are checked for presence only. Poses are not verified. Fullscreen passes are checked for non-blank output only. GA distortion and lens are judged by pixels. `coverage.py` now rejects `R5HISTFAULT` ([follow-up](#lead-review-of-2e-and-2f-follow-up)). Details are in `F/REPORT-FINAL.md` and `F/REPORT-REVIEW.md`.

### Controls for 2A–2D on candidate 4

81 checks pass (`D:/N8M2/verify-c4.txt`). The failures are explained: one intermittent extra CDB submission (the rerun accepts) and dump differences caused only by CAS. The ordinary R4-against-hybrid visibility comparison is still **DIFFERENT** and stays an open item.

### Round 3 evidence

Reports are under `D:/N8M2/EF`: `review/REVIEW.md`, `review/RECHECK.md`, `E/REPORT.md`, `F/REPORT-FINAL.md` and `F/REPORT-REVIEW.md`.

## Lead review of 2E and 2F follow-up

**Author — Claude Sonnet 5.6** · 22 December 2026. The lead's decisions are recorded as relayed by the coordinator. No M2 credit; N8 stays at 33/36.

**2E is Verified** on `5872c03b…`. Carried to cutover (E-B4): the standalone console and tutorial capture arms are unexercised (the in-game console is exercised), and the 3D PDA and detector screens are unreachable.

**2F passed the [lead review](#lead-decision-on-2f).** `coverage.py` now fails any run with an `R5HISTFAULT` row. Results are in `D:/N8M2/EF/F/cov-final/`; the OGSR control needs `--control-dump D:/m2r/ff5/l` ([commands](../../tools/renderer_research/coverage/README.md)).

| Run | Role | Result |
|---|---|---|
| `fh1`, `gg8` | OGSR and GA positives | PASS |
| `fh2` | flare omitted | FAIL: flare at plays 125, 176, 250 only |
| `fh3` | CAS off | FAIL: `cas` at all seven plays |
| `gi9` | `gg8` switches plus `-level_pip_hfault`; 2297/2297, 0 debug | FAIL: 250 `R5HISTFAULT` rows only |
| `gg8` log plus one `gg9` row | checker negative (`F/neg-hist/`) | FAIL for that row only |

`gi9` against `gg8`: play 80 is identical, plays 250 and 251 change (`D:/N8M2/EF/hfault-matched.txt`).

**Retained failure:** audit run `m1` counted one unexplained extra submission; the rerun `z4` accepts. **Accepted by the lead** for sampled draw coverage: the F-M2 limits (poses, non-blank fullscreen outputs and `phase_bloom` mapping, the dark-play waiver, emissive by count, unattributed eyepiece pixels).

| R4 against hybrid visibility on candidate 4 | Result |
|---|---|
| Ordinary, flags off (`D:/N8M2/verify-c4.txt`) | **DIFFERENT**: sun 258, local 232, dynamic 1 |
| Paired, R4 `p1`–`p3`, `p6`, `p7` with `-r5_sfresh -r5_crow`, hybrid `p5` (`D:/N8M2/EF/paired.txt`) | **EQUAL_WITH_R4_REPEAT**: 288 views, 1 covered difference (particles at play 73, `p7` gave 71), 0 uncovered. `p4` rejected: an input changed its route |

## Lead decision on 2F

**GPT-6.3 Astra (lead), relayed by the coordinator · 22 December 2026.** 2F is **Verified** on candidate 4 `5872c03b…` for the tested scope. With 2E, **2A–2F are verified: 6 of 8 M2 batches.** N8 stays at **33/36**; M2 earns one milestone only when the integrated candidate passes. **2G (native cutover) and 2H (debug-layer gate) are Active.**

[Accepted source da7e8b177](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/da7e8b1778d4c38113feb02a4fa025bfcb6a8c03) includes the checker correction. The frozen engine is unchanged from candidate 4. The verified archive is `V:/BzExcluded/R5-Archive/DX12/N8-M2-EF-20261222`, including `reports-2f`, `cov-final`, `runs/gi9` and `paired`.

The lead independently checked the following results.

| Check | Result |
|---|---|
| Repeat comparison, 288 views | Only difference is the play-73 particles, covered by the R4 repeat; zero uncovered differences |
| Coverage tests | 24 tests, all pass |
| `gi9` matched against `gg8` | Rejects, and only for the 250 history injections |

Still visible and carried forward, unchanged:

* Ordinary R4-against-hybrid visibility remains **DIFFERENT** (flags-off: sun 258, local 232, dynamic 1). Open item.
* The audit run `m1` counted one unexplained extra CDB submission; the rerun `z4` accepts. Retained as an unexplained failure.
* Limits carried from 2E (**E-B4**): the standalone console and tutorial capture arms are unexercised; the 3D PDA and detector screens are unreachable.
* Limits accepted for sampled draw coverage (**F-M2**): poses are not verified, fullscreen passes are checked for non-blank output only, `phase_bloom` mapping is unverified, the dark-play waiver stands, emissive is checked by count, and some eyepiece pixels are unattributed.

No commit, no cutover, no M3.

## Integrated acceptance

**Verified · 24 December 2026 · Claude Opus 5.6 (lead).** 2G and 2H are verified on the integrated candidate, so **all eight M2 batches are verified and N8 stands at 34/36**. The claim covers the frozen OGSR and OGSR + GA profiles on the native D3D12 device. It does not say that native draws everything R4 draws; see the [limits](#m2-limits).

**Candidate** — cand17, `d1c6ee9f0` plus the change committed with this page. Release SHA-256 `88f5ca24f309…`, private fault build `9e2579feb471…`, diagnostic build `c2d2c036487f…`. **Evidence** — `V:/BzExcluded/R5-Archive/DX12/N8-M2-GH-20261222` (runs) and `D:/N8M2/GH` (reports, decisions, reviews).

Work: coordinator Claude Sonnet 5.6; implementation, tests and evidence by Claude Sonnet 5.6 workers; independent review by Claude Opus 5.6 (Low); lead decisions by Claude Opus 5.6. Earlier 2G and 2H planning by GPT-6.3 Astra (Codex).

| Check | Result |
|---|---|
| R5 process from launch to exit | Zero 11On12 devices, translated draws, imported R4 images and unclassified submissions on the AW2725DF. The debugger's count agrees with the engine's. |
| Service and render ledgers | Audit accepted for start, resize and reset on both installs. References after teardown 0. |
| OGSR-only | Paired route passes the M1 gates against R4 (rank at least .95, edge agreement at least .90). A native repeat is identical in 727 files. |
| OGSR + GA scopes | Paired scope and re-entry routes pass, whole image and scope view. GA coverage identical in 1,271 files. |
| Controls | The fault build stops where it should, and is clean without its switch. The public build ignores the switch. Separate R4 starts and matches. |
| Debug layer | 0 errors and 0 warnings on the required native runs. |
| Review | Opus 5.6 Low asked for one ruling and report corrections, then agreed. It asked for no engine change. |

**How the evidence fits together.** The full pass ran on cand16: 110 PASS, 10 FAIL, 9 recorded, 4 for the lead, 1 not run, 1 without a score. Its public build still contained the private fault switch, because the clean build had reused a precompiled header from the fault build. cand17 is the same source built from empty folders. Only the fault code, build dates and link layout differ in the per-symbol comparison, and the native image sets are byte-identical (2,440 files). The other rows carry over from cand16. The build script now fails on such a leak.

**The ten FAIL rows.** The build leak and the two device-creation rows passed on cand17. The lit scene pair passed after a tool fix. Four rows compare plays 50 and 51 with an archive this PC no longer reproduces: the frozen M1 build now differs from it too, and matches the current hybrid in every compared file except particles. Two rows stay FAIL as limits: the named-save thumbnail (edge .8949) and the thumbnail saved right after `vid_restart`.

**Accepted run-to-run differences.** Particle draw order follows a map sorted by memory address (at most 1 colour code). Skinned poses vary by up to .0011 in some shadow records; the cause is open and moves to M3.

Correction to 2F: only the gradient sun flare is drawn. The shader lens flare and the sun disc are not.

### M2 limits

"Source" means read from the code and not shown by a run.

| Area | Limit |
|---|---|
| Stops the game | World-space UI draws (tracers, detector, 3D PDA screens): `ui_world_draw`, also with release flags |
| Stops the game | Rain with visible water: can stop the game (source, not run) |
| Stops the game | A missing model texture fails the loader; R4 uses a placeholder (source) |
| Stops the game | Developer ImGui editor (stops by name) |
| Weather | No rain streaks, splashes, wet surfaces, puddles or thunderbolt; one `R5OMIT` row, log only |
| Logged omission | The HUD emissive list is dropped (`emit_hud_nonempty`) |
| Silent omissions (source) | Dynamic wallmarks (bullet holes, blood, scorch) and their ageing; shader sun lens flare and sun disc (only the gradient flare is drawn); HUD sorted geometry; priority-1 dynamic non-particle meshes |
| Silent omissions (source, mostly off by default) | Night vision, thermal, helmet mask / visor, rain drops on screen, LUT, motion blur, PiP SMAA, DLSS frame generation |
| World shading | Stored-depth offset (`def_virtualh`) missing except on parallax statics; level wallmark normal order differs (up to about 1 cm); missing fog^3 blend of distant geometry into the sky. With `r_terrain_parallax_enable on` (menu option, off in the test profile), R4 draws near terrain with parallax; native draws it without (source, not run) |
| Skinning | Skin weights outside 0..1 rejected (R4 clamps); non-finite weights (GA `wpn_mr133` mesh): the source reading expects a stop (`skin_weight_not_finite`), but `r25e` drew the dropped world MP-133 (that mesh) and kept running, as did the equip in `r25d`; why is not established, and no R4 frame was compared; M3 does what R4 does |
| First-person weapons | Parts on 65 GA and 43 OGSR HUD models use shaders native leaves out (offline count; addon parts may be hidden); one emissive material left out and logged; SUSAT / PSO scopes untested; with the Elcan variant equipped (`r25e`) the optic itself was not visible in one frame and HUD parts and one reticle distort row were logged as omitted; whether the optic is one of them is not established (no R4 frame) |
| Scope view | No scope-view fog; lens terms missing (reflections, sun specular, dirt, `current_lum`, chromatism, NVG / thermal, liquid glass, SUSAT funnel and eyecup geometry); some terms blend in the linear domain (thick-glass taps, `RT_ADDITIVE` marks, PSO path); lens pixels receiving shafts untested; live-DOF rim and partial-alpha bloom differ (unverified) |
| Temporal and post | Native resolves and sharpens before the grade, R4 after its tonemap (accepted in M1; vendor upscalers outside the profile); DOF, its blur source and the non-ACES grade fallback work in another domain (not shown by M2 profiles) |
| Lights and memory | 80 shadowed local volumes: strict runs reject above, release flags trim and log `N7LIGHTBUDGET`; the 80-slice arrays add about 400 MiB if both exist |
| Saves | Named-save thumbnail edge .8949 against gate .90 (accepted exception, raw FAIL kept); a thumbnail saved right after `vid_restart` is black with HUD (raw FAIL, "not exercised") |
| Exit | `WM_CLOSE` swallowed (unverified); raw `WM_QUIT` with a level loaded: access violation in `CRender::~CRender` |
| Display | On one of the two test monitors (DELL), DXGI itself created one D3D11 device after a resize; none on the other (AW2725DF). Cause unknown |
| Variation | Pose variation E2 open for M3 (items 35, 36); particle order can differ between runs (items 24, 34) |
| Evidence | Ordinary R4 against native visibility DIFFERENT (recorded, not gated); hybrid debug layer warnings not gated; blank reference frames earn no image credit; the old M1 `vl` archive no longer matches this PC (cause unknown); owner playtest and two Alt+Tab checks not done (end of N8) |

The public build also keeps four older test switches from N2 and M1, off by default: `-level_pip_hfault`, `-level_draw_fault`, `-r4_final_fault`, `-r4_twin_fault`. M4 decides whether a release keeps them.

Manual lifecycle acceptance stays in M3. Delivery and the independent N8 phase review stay in M4.

## Run log and handoff

Use the [shortest relevant diagnostic](N8_M2_PLAN.md#diagnostics-and-test-cost). Try existing captures or CPU checks first. For one gameplay action, preserve warm-up and history, observe the transition and stop after the last required frame. Reserve full Cordon walks for traversal, late regressions and qualification. Inspect paired screenshots and short transition clips even when scores pass.

| Date / batch | Question and last event | Build / profile | Mutex wait / run time | Result, controls and evidence | Next action / owner |
|---|---|---|---|---|---|
| 21 Dec 2026 · Baseline | Verify archived route identities offline | M1 hybrid and separate R4 | No mutex | OGSR bunker, GA zoom and GA re-entry route hashes match their R4 controls. OGSR reports 516 direct frames with zero unwraps and still reports `d11on12=1`. | Lead to verify instrumentation against the hybrid control |
| 21 Dec 2026 · 2A | Check audit inputs and failure detection | P4 ledgers and existing startup validator | No mutex | 14 render and 12 service rows present. Removing R07 failed as expected. All 225 startup validator tests passed. | Lead to extend checks after the audits |
| 21 Dec 2026 · 2A | Observe device creation and separate R4 launch | Release control, isolated OGSR on D: | Wait plus setup / run in seconds, R4 0.29 / 11.37, hybrid 0.20 / 29.26 | Both startup checks passed. CDB confirmed hybrid creation. | Lead to retain as a negative control for native-only validation |
| 21 Dec 2026 · Excluded attempts | Preserve mismatches | Same build | See archived timing files | First R4 run `r2` differed on 84 route rows. Hybrid `h1` failed validation despite exit 0 because the launcher pre-created the live dump directory. | Let the engine create that directory. Preserve the mismatched route separately. |
| 21 Dec 2026 · 2A | Stop before missing service | Private probe, OGSR | `p2` 0.24 / 4.10 s, `i1` 0.20 / 0.36 s | CDB confirmed the deferred stop. Invalid R4 combination rejected. | Keep both as negatives. Lead owns next startup decision. |
| 21 Dec 2026 · 2A | Compare counters and images | Private probe, OGSR | `r4` 0.22 / 14.18 s, `h3` 0.22 / 30.88 s, `h4` 0.20 / 15.86 s | Verified 291 files in `site-audit`, manifest SHA-256 `C125E74100054252049F68B20825A31B2DA5CC503D0384664AC6D904D7F66538`. Replay inputs rechecked. | Lead to run offline controls on these logs. |
| 21 Dec 2026 · Preparation close | Verify corrected checker | Archived R4 and hybrid runs, probes and mutations | Offline | 28 tests passed and 16/16 verdicts matched. Inspected contact sheet and verified four raw pairs. | Await owner approval. No test queued. |
| 22 Dec 2026 · 2A | First engine runs of the audit (`a1`, `a2`) | Exe `149551e2…`, OGSR | See run `timing.txt` | Counts reconciled with CDB. Rejected only for unclassified DXGI present submissions, the UI-capture context, the overlay and the driver. | Classified by scope and name. |
| 22 Dec 2026 · 2B | First device-free startup probes | Exe `5056C0C9…` | See run `timing.txt` | Negatives stopped. The digest failed on an absent shader file, startup asserted in `CreateGeom`, early cancel was not covered. | Fixed in later 2B builds. |
| 22 Dec 2026 · 2A + 2B | Does the merged candidate pass, and does review agree? | Candidate 1, `c5b8dc1b…` | See run `timing.txt` | Matrix `q`, `d`, `g`, `n` passed. Review found 5 major findings. | Fixes assigned to both workers. |
| 22 Dec 2026 · 2A + 2B | Do the review fixes hold in the engine? | Candidate 2, `41c56355…` | See run `timing.txt` | Matrix `z`, `d7`–`dc`, `g3`, `g4`, `m1`–`ma` passed. `M2`, `M4`, `M7` partly closed. | Close `M2` and `M4`. |
| 22 Dec 2026 · 2B | Does closing the window during loading cancel it? | Probe build `35CBA5B2…`, candidates 2 and 3 | See run `timing.txt` | `w1`–`w6`: ignored by all three, route completed, exit 0. | Recorded as a limit. |
| 22 Dec 2026 · 2A + 2B | Full matrix on the final candidate | Candidate 3, `d0916ce8…`, OGSR and GA data | 23 runs, wait 0.05–155 s each, 260 s of run time in total | `k1`–`ku`: 46/46 checks passed. | Lead review of 2A and 2B. |
| 22 Dec 2026 · 2C | Do geometry, texture and material records match without a device? | `874AAA73…`, `B4F81C39…`, OGSR and GA | See run `timing.txt` | Records equal in R4, hybrid and no-legacy (`c*`, `f*`). The frame negative was inconclusive at first. | Fixed, then rerun on the integrated candidate. |
| 22 Dec 2026 · 2D | Do visibility lists match, and are translated calls rejected? | `323B6034…`, OGSR | See run `timing.txt` | Translated negatives rejected (`v6`–`v9`). R4 and hybrid caster lists differ; a digest-only build shows 2D did not change hybrid. | Recorded for a lead decision. |
| 22 Dec 2026 · 2C + 2D | Integrated candidate and review | Candidates `caeddaf9…` to `72c089d7…` | See run `timing.txt` | Review fixes; DXGI calls labelled by scope. | Full matrix on candidate 6. |
| 22 Dec 2026 · 2C + 2D | Full matrix on candidate 6 | Candidate 6, `72c089d7…` | See run `timing.txt` | `i*`, `o*`: 79/79 passed, re-judged with the raised cap. | Superseded by candidate 8 after the lead review of 2D. |
| 22 Dec 2026 · 2C + 2D | Why do casters differ, and do they change sun depth? | Candidate 8, `b9feb7a7…` | See run `timing.txt` | All 77 one-sided sun casters unreached; R4 sun maps unchanged by MT lights; 0 receivers flip against hybrid. `h5` accepts. | Lead decision on 2D. |
| 22 Dec 2026 · 2C + 2D | Full matrix on candidate 8 | `b9feb7a7…`, OGSR and GA data | See run `timing.txt` | `l*`, `j*` judged by `verify4.py`: 86 passed, 1 failed (2D R4 against hybrid). | Lead review of 2C; lead decision on 2D. |

Use AgentMutex for each game, GPU, focus or capture run through cleanup. A timeout defers the run. Keep builds, active installs and hot scratch on D: or E:. Verify hashes and replay paths in `V:\BzExcluded\R5-Archive\DX12` before retiring disposable copies. Preserve shared data, saves and unique evidence.
