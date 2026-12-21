# N8 M2 · Retiring D3D11On12

GPT-6.3 Astra (Codex) · 21 December 2026 · Planning only

**M2 is on hold by owner instruction.** Wait for an explicit go-ahead before preparation, worker dispatch, instrumentation, builds or runs. The [staffing proposal](#provisional-staffing) is provisional. No assignments are active.

M1 is accepted at **33/36**. This plan refines [2A–2H](N8_BATCHES.md#m2--remove-d3d11on12-and-account-for-every-submission) without changing the [N8 criteria](../DX12_NATIVE_PLAN.md#n8). It starts no work and confers no milestone credit. Keep R4 selectable and default. Identify the exact integration base at kickoff. The M1 comparison source was `df79b3167`, the public vanilla preview was `f37f0f23c`, and the Drive distribution branch is separate.

## What M1 taught us

| Observation | Change to the workflow |
|---|---|
| An early M1 build completed sampled GA frames before failing later in the route. An exit code alone could look successful. | Check the first failing guard, complete route identity, expected presents, retirement and shutdown. Mark truncated, interrupted and mismatched runs separately. |
| Each of the temporal and scene patches missed full-frame thresholds alone. The combined build passed the four initial comparisons. Moving zoom and re-entry still failed. | Integrate a small working change immediately. Compare the same binary at both steady and changing views before expanding scope. |
| The held scope looked right while trees diverged during zoom. At play 127, wind plus the real alpha cutoff reduced depth disagreements above .001 from 136,789 to 153. | Compare coverage, scissor, IDs and depth before adjusting optics or post effects. Change one input at a time, then test interacting fixes together. |
| A static HUD fix passed camera pan and failed recoil and reload. The PN hands overlay also lost coverage with depth EQUAL. | Pair still and moving controls. Compare visible interior pixels by object ID. Match geometry, tessellation and position arithmetic before interpreting motion vectors. |
| The medkit's final-colour shift failed at .00664. R4's own post-AA image could also follow grass. Pre-AA albedo passed at .00117 against the same .004 tolerance. | Validate the estimator on the reference and an intentional fault first. Use the earliest plane that answers the question. Keep downstream diagnostics and independent final-image gates. |
| Blank R4 frames, camera drift and incompatible colour domains produced misleading comparisons. | Reject invalid pairs before scoring. Record camera, simulation, jitter, exposure, dimensions, transfer function and meaningful coverage. Preserve rejected evidence. |
| A longer interactive smoke session recorded a manual resolution change and quicksave before an automated timeout closed it. | Separate unattended and manual sessions. On takeover stop input injection, preserve saves and wait for owner exit. Keep the mutex through cleanup. |

See [accepted M1 evidence](native/N8_M1.md), [lead checkpoint](N8_M1_LEAD_CHECKPOINT.md) and [round history](checkpoints/N8_M1_FIXES_CHECKPOINT_WONDER.md). The private round archives retain the detailed comparisons.

## Preparation after approval

The independent Gemini Neon High and Claude Opus 5.5 High plan reviews agreed on an early launch without 11On12 and one integration owner. Two source checks narrow the work.

* The [native branch](../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L337) already returns before the normal R4 light and occlusion tail. The [draw loop](../../ogsr_engine/Layers/xrRender/r__dsgraph_render.cpp#L683) skips legacy work while the [bridge](../../ogsr_engine/Layers/xrRenderPC_R4/level_live_bridge.h#L853) still uses shader constants and texture metadata. Preserve CPU ordering. Test whether metadata can survive without a D3D11 device. Trace query consumers and compare ordered visibility before commissioning a D3D12 query replacement.
* Vulkan work extends beyond the packed reader. The [startup and loading adapter](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/1780ac22b4fdc6530494be5a77f62d31f8ebb70e/docs/renderer/vulkan/N2.md) covers selection, UI and cancellation. Some renderer methods reject unsupported operations. Check each required DX12 consumer before adopting a component.

Timebox the initial pass to **4–7 elapsed AI hours**, including the start of 2A. Reuse the [P4 inventories](checkpoints/N8_PREPARATION_CHECKPOINT_WONDER.md#p4--inventories-and-missing-row-proof). The private DX12 archive contains `P2-20261217/prep/{service_ledger.csv,render_ledger.csv,validate_ledgers.py}`. Their 12 service and 14 render rows are categories. A completed spreadsheet alone cannot establish runtime coverage.

1. **Establish the hybrid control.** Pin the source, Release executable, symbols, profiles and route hashes. Run ordinary R4 separately. Extend the [startup validator](../../tools/renderer_research/startup/README.md) with process and queue evidence. The current [11On12 creation site](../../ogsr_engine/Layers/xrRenderDX10/r5_device.cpp) must be observed even with zero imported world frames.
2. **Find actual callers.** Trace device creation, resource allocations, immediate and deferred contexts, queue submissions, draws, dispatches, copies, imports, presents, retirement and shutdown. Include background jobs, loading and work outside both views. Associate each category with phase, thread, queue or context, view, call site, count and first representative stack. Aggregate repeated events. Correlate recorded lists with their execution so they are not counted twice. Unknown owners and dropped records stay visible.
3. **Prove the audit can fail.** Reject a known hybrid launch, an unclassified background submission, a missing shutdown record and a removed required row. Cross-check selected counts against an independent trace. Module presence, screenshots and `import=0` each answer only part of the question.
4. **Audit reuse in parallel.** Compare [Vulkan N1–N7](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/1780ac22b4fdc6530494be5a77f62d31f8ebb70e/docs/renderer/vulkan) with the DX12 caller inventory. Cover Lua allocation, loader and material metadata, visual loading, UI, cancellation and unload. Check retained bytes after filesystem close, both shader library formats and R4 selection. Test one representative family before extrapolating. Vulkan evidence does not qualify DX12.
5. **Probe the cutover early.** Keep the hybrid control intact. In a private opt-in build, skip legacy attachment and guard [D3D11 context creation, Tracy and ImGui startup](../../ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp#L270) and matching teardown. Stop at the first unsupported caller with its stack. Work toward the menu and first real load without silently skipping services. Use CDB to cross-check device creation. Reserve deeper captures for unexplained behaviour. Final cutover stays in 2G.
6. **Return one decision table.** For each observed caller record source, consumer, disposition (remove, reuse, extract, reference only or replace), interface, owner, batch, positive test and deliberate failure. Flag unobserved categories and unknowns. Check whether the [M1 preview omissions](native/N8_M1.md#private-extreme-demos) affect required frozen profiles before assigning shader work. Escalate ambiguous coverage to the owner. Re-estimate from the first blocking stack and one migrated family.

## Implementation sequence

| Batch | Deliverable | Earliest decisive check |
|---|---|---|
| 2A | Keep the process audit active throughout migration. | Hybrid fails even when all visible world draws are native. |
| 2B | Move allocator, game factory, script VM and metadata initialization to CPU startup. | Exercise startup with and without the shader VM, early failure and normal R4. See the [luabind dependency](native/NATIVE_ARCHITECTURE.md#legacy-startup-dependency-discovered-by-vulkan). |
| 2C | Replace device-dependent loading one family at a time. Preserve CPU traversal and asset selection. | Compare live geometry, texture, state and shader descriptions. Detect a legacy allocation and verify unload/reload. |
| 2D | Replace only observed residual streams, queries, visibility work, deferred lists and jobs. | Compare ordered visible IDs and shadow lists. Force a translated call and require rejection. |
| 2E | Account for loading, menus, pause, overlays and return to gameplay. | Check actual UI pixels, text, cursor and input. Omit a widget as a negative. |
| 2F | Reconcile required materials, particles, transparency, first-person and outside-view work. | Explain count changes with coverage and pixel evidence. A skipped required draw fails even when the preview keeps running. |
| 2G | Cut over device creation, presentation, reset and teardown. | Cold launch through shutdown, then separate R4 launch. Compare the hybrid negative again. |
| 2H | Group warnings by ID and origin from 2A. Fix native defects as found. Recheck suspected translation warnings after 2G before spending time on them. | Zero unsuppressed errors and warnings on required runs. Inject a warning to demonstrate rejection. |

Start 2D alongside 2C only when interfaces and ownership are stable. Keep one integration writer for shared headers and startup. Preserve CPU-side scripting, animation, scene traversal and material selection wherever their outputs agree. Avoid building a general DX11 compatibility layer. If an unknown dependency appears, trace the first caller and update its row before assigning a rewrite.

**Exit on one integrated revision.** Require zero 11On12 creations, translated draws, imported R4 images and unclassified work from launch through exit. Reconcile all required draws, repeat the full M1 paired controls and check the debug run. M3 retains the full manual lifecycle campaign. M4 retains delivery evidence and the independent phase review. Performance parity remains separate.

## Diagnostics and test cost

**Reduce turnaround time and time holding AgentMutex.** In M1 we often replayed the whole Cordon village to check one earlier event. For each diagnostic, name the question, last required event, evidence to collect and safe stopping point in the worker brief. Use the shortest run that reproduces the relevant state. Record wall time and mutex wait separately so we can see which changes save time.

| Question | Shortest useful check |
|---|---|
| Can existing evidence answer it? | Re-score matching captures offline or run a targeted CPU test before booking the GPU. |
| Does startup, loading or a menu work? | Use a cold launch when relevant. Capture the affected state, verify it and exit cleanly without walking the village. |
| Did one OGSR gameplay action regress? | Use a matched short fixture around that action. Include the lead-in needed for history, the transition and enough frames afterward to catch trails or delayed failure. |
| Does GA zoom or scope composition work? | Use the [GA diagnostic runner](../../tools/renderer_research/route/README.md#r5-dx12-cordon-diagnostics-on-the-ga-test-machine) with `-Through Early` for plays 127/128 or 250/251. Use `-Through Turn` for release and turn through play 530. Scope re-entry needs its dedicated route. |
| Is later traversal part of the hypothesis? | Keep the full route for walking, doorway transitions, late failures and whole-route timing. Expand a short run if it cannot reproduce the required state. |

Preserve the necessary warm-up, input history and matching R4 reference. Request only the relevant frames and planes. Collect compatible checks from one run and reuse its evidence. End via normal shutdown and verify the chosen route's expected presents, retirement and exit. A timeout or truncated full route never counts as a successful short test.

* **Every edit** — use targeted CPU checks, shader reflection and incremental compile. Keep separate persistent D/E build outputs by writer and one integration output. Invalidate caches when dependencies, flags or compiler versions change. Record the exact executable hash on every run.
* **Every affected boundary** — use OGSR alone for common paths and GA for scopes. Early GA runs took about 118–135 seconds versus 236–243 seconds for the historical full route. These timings apply to that fixture only.
* **Each failed comparison** — produce one offline report shared across tracks. Verify route and frame identity first. Compare stage inputs in the same colour domain. Show paired crops, signed brightness, amplified absolute error and missing/extra edges on both axes. Group by object/material and world, HUD, scope or UI. Name the first materially different stage and inspect it before rerunning. Preserve existing tolerances. Reuse an archived reference only when all relevant inputs still match.
* **At integration and cutover** — run full paired routes, negative controls and clean, uninstrumented confirmation. Never substitute short runs, debug captures or a different candidate for acceptance.

### Catch visual regressions before a gate fails

At the first working menu, first playable frame and each change to a visible service, collect the affected evidence during the shortest relevant smoke run. Inspect it even when the counters and whole-frame scores pass. Reuse matching M1 captures and the [paired capture procedure](guides/GRAPHICS_TOOLS.md#capture-a-comparable-pair). Keep OGSR and GA scope references separate.

* **Screenshots** — pair lossless R4 and R5 frames at loading, menu, gameplay and pause or resume as each becomes reachable. Include the actual displayed UI. Check small regions such as the cursor, text, weapon, reticle and lens separately. A missing widget can barely affect a full-frame score.
* **Short video** — record transitions on first integration and when their code changes. Include a steady interval on both sides of loading, weapon switches, recoil, occlusion, scope entry and re-entry as applicable. Watch the clip at normal speed and step through suspect frames. Check for flashes, frozen output, popping and trails. Match intentional fades and loading blackouts to R4 before reporting a regression.
* **Offline analysis** — generate a compact contact sheet, flag unexpected dark or repeated frames and show the worst changed regions alongside their references. Inspect the first suspect frame and its neighbours. Use raw planes for numerical checks, never compressed video. Expand to the full difference report only where useful. Record the observed result and frame IDs in the service ledger so the next worker can reuse it.

Use the tools below only to answer an unresolved question. Retain the first useful capture, reproduce on a clean run and avoid continuous profiler recording. Visual checks complement the process audit and frozen gates. They cannot establish that no translated work ran.

### Tools by question

| Question | Tool and stopping point |
|---|---|
| Who requested a legacy service? | CDB or WinDbg with matching symbols. Break at the first unexpected device or resource call and save the stack. |
| Which command changed the image? | PIX on R5 for translated and native D3D12 commands. RenderDoc on ordinary R4 for the corresponding source draw. Check bindings, depth, blend and transitions at the first divergent pass. |
| Who submitted background work or blocked on a fence? | Correlate Tracy zones with Nsight Systems or ETW/GPUView. Use PresentMon for presentation cadence. Prove a live connection and useful events in a short pilot before relying on a new profiler. |
| Is a GPU pass itself costly? | Nsight Graphics only after confirming a GPU bottleneck. Defer unrelated tuning to N9. |
| Are warnings or failures being hidden? | D3D12 debug layer, unsuppressed log and ownership counts. Compare identical builds and keep a deliberate warning control. |

Use the [graphics guide](guides/GRAPHICS_TOOLS.md). Run profilers separately. No full-process claim can rest on a single captured frame. Use PowerShell 7 and `$HOME/agent-mutex/Invoke-AgentMutex.ps1` for each game, GPU, focus or capture run through child exit and cleanup. Timeouts defer runs. Keep CPU work outside the mutex. Use D/E for builds, installs and hot scratch, never C. Verify hashes and replay paths in `V:\BzExcluded\R5-Archive\DX12` before retiring disposable copies. Preserve saves, unique evidence and live dependencies.

## Provisional staffing

**One lead, up to two short assignments at a time, one integrated candidate and one GPU queue.** No additional coordinator initially. The two proposed preparation audits answer different questions. Their output feeds the same decision table. Recheck availability, usage limits and owner approvals before dispatch. These are proposed roles, not reservations.

| Work | Proposed model and effort | Output |
|---|---|---|
| Coordination and architecture | GPT-6.3 Astra High | Reconcile findings, decide interfaces and sequencing, own integration decisions and verify results. Assign one writer to shared startup and bridge files. |
| Vulkan reuse audit | Gemini Neon High via Antigravity | Map reusable N1–N7 components to DX12 consumers, incompatible assumptions, missing operations and a representative parity test. |
| DX12 dependency audit | Claude Opus 5.5 High | Trace startup through shutdown, identify mandatory metadata and live visibility dependencies, propose the smallest safe early cutover probe and failure controls. |
| Instrumentation and mechanical changes | Codex Terra Medium | Implement specified counters, validators and bounded migrations with positive and negative tests. |
| Loaders, renderer services and shaders | Codex Sol Medium | Implement one agreed interface or resource family per brief. Escalate to High for a demonstrated blocker. |
| Test automation and image analysis | Codex Sol Medium or Gemini Helium Medium | Reuse existing capture and comparison scripts. Automate frame pairing, contact sheets and failure summaries. |
| Unexplained cross-system failures | Astra High or Neon High | Isolate the first divergence from a small matched evidence set before proposing a fix. |
| Independent M2 review | Claude Opus 5.5 High in a fresh context | Challenge the integrated evidence, controls and remaining gaps. Keep the N8 phase review in M4. |

Use the lowest suitable approved effort for a defined task. Return a failing case and the attempted fix before escalating. Do not duplicate the general plan reviews. Keep GPU launches serialized and parallelize only independent offline work.

## Staffing and budget

| Arrangement | When it makes sense |
|---|---|
| Lead works solo | Short, tightly coupled diagnosis and final integration. Lowest messaging cost, but one long context absorbs all source and trace reading. |
| One coordinator with bounded workers | **Default.** The lead coordinates directly. Use one writer and one independent checker when their outputs justify the overhead. During preparation the reuse audit can run independently of the trace. |
| Lead plus one coordinator | Add a coordinator only if one stable track has several independent changes and tests to own end to end. Give it a written interface and one integration point. |
| Lead plus two coordinators | Reserve for sustained independent CPU-loader and GPU-service tracks. Shared headers, frequent cross-track fixes or the same GPU queue erase much of the benefit. |

Give each worker the base SHA, owned paths, one question or deliverable, one positive and one failure case, storage and mutex rules. Return a patch or report path, observed values and unresolved risks. Keep logs out of routine messages. Escalate an interface change, unexpected dependency or repeated failure. Compare actual token use, wall time, queue wait and rework after the pilot before expanding staffing.

**Planning allowance** — 4–7 hours for preparation including initial 2A work, 26–46 for implementation and 5–10 for integration and qualification. Target **35–63 elapsed AI hours** if reuse and shorter diagnostics pay off. Allow **45–80 hours** if hidden dependencies or missing coverage dominate. Both are judgment calls for M2 alone. The older 16–36 hour N8 projection predates M1. No token saving or speedup has been measured. Re-estimate after the menu probe and first migrated family.
