# N8 M2 · Native DX12 service removal tracker

GPT-6.3 Astra (Codex) · 21 December 2026

**Preparation complete · 0 of 8 batches verified · Implementation on hold**

**Scope approved on 21 December** — GPT-6.3 Astra coordinated preparation and ran the controls. Claude Opus 5.5 High completed both source audits. Gemini Helium High built the private instrumentation and Muse Spark 1.3 High built the offline controls and image comparisons. No Codex workers ran. Use Opus 5.6 for any new Opus assignments. No worker or test remains active.

**Decision for the owner** — Keep the M1 profiles and start with [2A and 2B](#batch-status) if implementation is approved. Attribute remaining queue work and separate device-free startup before removing any service. The [service decisions](#service-decisions) and [32–58 hour estimate](#planning-estimate-after-the-first-probe) cover the frozen profiles.

**Baseline** — `dx12-n7-interactive` at `eb0a4b3aa`. Engine and test trees match the public M1 source `f37f0f23c`. The only engine difference from the accepted private M1 source `df79b3167` is the preview label. The private M1 executable named `cand-m2.exe` remains a hybrid control. No M2 candidate has been selected.

[M2 plan](N8_M2_PLAN.md) · [Provisional staffing](N8_M2_PLAN.md#provisional-staffing) · [M1 baseline](native/N8_M1.md) · [N8 acceptance criteria](../DX12_NATIVE_PLAN.md#n8) · [Scored tracker](../DX12_NATIVE_PROGRESS.md#n8--first-native-level)

The project stands at **33/36**. M2 earns one milestone when the integrated candidate passes. Batch counts describe verified work, not time remaining. Preparation overlaps 2A and earns no separate credit.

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
| 2A · Process audit | Deferred pending approval | Lead | Trace creation through shutdown and reconcile queue execution with recorded work. Independently cross-check counts. Reject hybrid startup even with zero imports, an unknown submission, a missing row and missing shutdown. | [Partial controls](#offline-verification) |
| 2B · CPU startup | Pending | — | Verify allocator, factory, scripting and metadata initialization without D3D11. Cover shader VM on and off, failed startup and normal R4. | — |
| 2C · Resource loading | Pending | — | Match geometry, texture, state and shader metadata per family through unload and reload. Reject a legacy allocation. | — |
| 2D · Remaining GPU services | Pending | — | Account for observed streams, queries, jobs and deferred lists. Match ordered visibility and shadow lists. Reject a translated call. | — |
| 2E · UI and loading | Pending | — | Verify loading, menus, pause, overlays and return to play. Inspect text, cursor and input. Detect a missing widget or blank substitute. | — |
| 2F · Draw coverage | Pending | — | Reconcile required materials, particles, transparency, first-person and outside-view work. Explain count changes with pixel evidence. Detect a missing required draw. | — |
| 2G · Native cutover | Pending | — | Verify cold launch, presentation, reset and teardown without 11On12. Recheck the hybrid negative and launch R4 separately. | — |
| 2H · Debug validation | Pending | — | Group messages by ID and source from 2A. Recheck after cutover. Require zero unsuppressed warnings and errors and detect an injected warning. | — |

Keep the audit active through 2H. Start 2D alongside 2C only after the interfaces and file ownership are settled. The private startup probe does not complete 2G.

## Integrated acceptance

**Candidate revision** — Unset · **Release SHA-256** — Unset · **Evidence manifest** — Pending

Record measured totals and evidence for the same integrated revision. A blank result means unmeasured. Keep OGSR-only and OGSR + GA scope results separate.

| Check | Required result | Observed result and evidence |
|---|---|---|
| R5 process from launch to exit | Zero 11On12 device creations, translated draws, imported R4 images and unclassified submissions. No dropped audit records. | — |
| Service and render ledgers | Every required operation accounted for. No required draw omitted or hidden by interactive recovery. | — |
| OGSR-only | Full paired M1 campaign at frozen tolerances, including motion, transitions, intermediate and final images. | — |
| OGSR + GA scopes | Full paired scope and dedicated re-entry routes, including moving zoom, hold, lens, UI and history isolation. | — |
| Controls | Deliberate failures detected. Separate R4 still works. Clean uninstrumented confirmation completes expected presents, retirement and shutdown. | — |
| Debug layer | Zero warnings and errors on required runs, with unsuppressed logs retained. | — |
| Decision | Record review findings, remaining limits and lead verdict. Update the scored tracker only on acceptance. | — |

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

Use AgentMutex for each game, GPU, focus or capture run through cleanup. A timeout defers the run. Keep builds, active installs and hot scratch on D: or E:. Verify hashes and replay paths in `V:\BzExcluded\R5-Archive\DX12` before retiring disposable copies. Preserve shared data, saves and unique evidence.
