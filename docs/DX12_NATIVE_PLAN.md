# Native DX12 level plan · Cordon

**Author — GPT-6.3 Astra (Codex) · 13 December 2026**
**Updated — NVIDIA Nemotron 3 Ultra (OpenRouter, openrouter/nvidia/nemotron-3-ultra-550b-a55b:free) · 18 December 2026**

[Native tracker](DX12_NATIVE_PROGRESS.md) · [Interactive dashboard](https://murzinio.github.io/ogsr-dx12-research/#native) · [Research handoff](renderer/HANDOFF.md) · [Original experiments](DX12_PROGRESS.md)

## Delivery contract

For [future R5 tests](../CLAUDE.md#r5-test-installations), start Cordon (`l01_escape`) through normal engine startup on OGSR alone. Use a separate OGSR + GA run for the scope and PiP checks. Report both configurations separately. The player must be able to walk, turn, enter a building, see moving actors, use the HUD and switch into and out of PiP. The engine must simulate the level and render the complete agreed profile on D3D12. **Phase N8 completes delivery.** R4 stays selectable and remains the default.

| Phase | What the player sees | What it proves |
| --- | --- | --- |
| N3 · First live geometry | The real actor camera moves through depth-tested Cordon geometry. Diagnostic colours are allowed. | The loader, live camera, visibility and native submission work together. Partial. |
| N5 · Walkable world | A textured outdoor and indoor route with foliage, sky and simple lighting survives reload and resize. | The static world is usable. Actors, UI and effects may still be missing. Partial. |
| N7 · Gameplay preview | Animated actors, first-person model, HUD, lights, shadows and transparency appear on the route. | Gameplay coverage has expanded. PiP, temporal state and final acceptance remain open. Partial. |
| N8 · First native level | The entire pinned route and a manual play session pass with all required rendering on D3D12. | One existing level is delivered. Record the supported configuration and remaining limits. |
| N9–N10 · Follow-up | Compare increasing scene density and decide whether to expand R5. | Independent research and production decisions. A negative result is valid. |
| [HDR-1](#hdr-1) · Deferred | Native HDR output after gameplay and SDR visual parity. | Opt-in test path only. SDR remains the default and reference. |
| [HDR-2](#hdr-2) · Deferred | Compatibility and qualification after HDR-1 review. | Separate acceptance per backend, display mode and supported feature combination. |

The [rail yard and translated game](renderer/phases/PHASE_4B.md#device-and-frame-contract) remain smoke tests. A captured frame, procedural substitute, final DX12 blit or hidden R4 world render earns no native level credit. During bring-up, log any legacy startup or loading services and label every hybrid build partial. The proposed N8 acceptance test requires a clean launch without D3D11On12, including load, gameplay, UI, reset and shutdown. Treat a remaining dependency as a blocker and record its owner.

## Integration order

**Approved 13 December 2026.** [N0](DX12_NATIVE_CHECKPOINT.md#13-december-2026--n0-phase-review), [N1](DX12_NATIVE_CHECKPOINT.md#13-december-2026--n1-phase-review), [N2](DX12_NATIVE_CHECKPOINT.md#13-december-2026--n2-phase-review), [N3](DX12_NATIVE_CHECKPOINT.md#13-december-2026--n3-phase-review), [N4](DX12_NATIVE_CHECKPOINT.md#13-december-2026--n4-phase-review), [N5](DX12_NATIVE_CHECKPOINT.md#13-december-2026--n5-phase-review) and [N6](DX12_NATIVE_CHECKPOINT.md#14-december-2026--n6-phase-review) passed independent review. The N4 texture, foliage and atmosphere records support future Vulkan reuse. The [walkable static preview](renderer/native/N5_WALKABLE.md#reproduce-the-preview) is available. The owner approved N6 on 13 December 2026. [Rigid motion and animated NPCs](renderer/native/N6_GAMEPLAY.md#matched-stock-poses) passed the reduced opaque comparison. [First-person animation and reversible input](renderer/native/N6_GAMEPLAY.md#first-person-geometry-results) passed the same comparison. [Native HUD, text and paused menus](renderer/native/N6_GAMEPLAY.md#native-display-results) passed the two-size check. The [N6 composition check](renderer/native/N6_GAMEPLAY.md#composition-evidence-for-independent-review) passed. The owner approved N7 on 14 December 2026. The [first lighting milestone](DX12_NATIVE_CHECKPOINT.md#14-december-2026--n7-milestone-1) passed on the pinned dry profile. The [N7 M2 comparison](DX12_NATIVE_CHECKPOINT.md#14-december-2026--n7-milestone-2) covered all three sun cascades in main and PiP. N7 passed independent review 15 December 2026. See the [architecture and decisions](renderer/native/NATIVE_ARCHITECTURE.md) for runtime paths, ownership, model contributions and the audit trail. Review and checkpoint each phase before proceeding.

**N8 M1 · 21 December 2026 · GPT-6.1 Terra (Codex)** — The lead verified [M1](renderer/native/N8_M1.md) on `df79b3167` for the frozen OGSR-only and OGSR + GA scope paths only. N8 remains open at 33/36. M2 starts with the service removal and coverage audit. R4 remains the default and the public N7 preview is unchanged.

### Shared engine work

Keep geometry extraction, material descriptions, visibility, ordered per-view draw records and validation tools independent of the graphics API. Use explicit data layouts, stable identities and ranges. Put API resource ownership, binding, synchronization and submission in the relevant backend. R4 may capture its own attachments through a local adapter. The comparison tools consume portable data. Keep reusable changes in separate commits where practical so the Vulkan team can reuse them. Vulkan implementation is outside this branch.

Keep the PiP checkout independent. After approval, verify an isolated build. Share simulation and CPU traversal with R4, emit ordered per-view draw records for native submission and preserve R4 submission for controls. Publish the tested implementation revisions and evidence through the tracker on `dx12-research`.

## Parallel work

Start each delegated thread title with the phase and milestone number, then describe the task. For example, use `N7 M1 · Validate lighting inputs`.

The original schedule assumes three concurrent workers and a coordinator. For N3 the owner approved extra parallel workers when they shorten the work. Keep one operator for hardware runs. Assign work by subsystem and keep one owner per shared interface. The owner expanded the initial Claude Sonnet, Claude Haiku, Muse Spark and Muse Ember pool for N2. Prefer suitable non-Muse workers for bounded tasks. Available choices include GLM 5.3 Flash through Z.ai, Mistral Large 4, Modal Qwen4, Copilot models, free OpenRouter models and Antigravity Hydrogen. Keep private captures and assets away from free model endpoints. Grok through Cursor handled early N3 scene work. The owner requested a change during N3. Use Copilot, Z.ai GLM 5.3 Flash, Mistral, Modal or OpenRouter for subsequent implementation tasks. Reserve Gemini for the independent review. For N4 the owner approved Copilot MAI Code 2 at Medium, Z.ai GLM 5.3 Flash at High, Mistral Large 4 at Low, Modal Qwen4 at XHigh and OpenRouter Nemotron 3 Ultra Free at High. Use public code and synthetic data only on the free endpoint. Record actual assignments and effort separately from the available pool. For N5 prefer the Qwen Token Plan for implementation while more than 70% of the monthly allocation remains. Stop Qwen assignments at 30% used and use the owner-approved Codex, Ergo, DeepSeek or OpenRouter alternatives. Mistral Vibe handles bounded validation. Keep Gemini for the independent review. Confirm availability and quota before dispatch. Ask the owner if a required model is unavailable.

For N6 the owner approved Muse, Mistral Vibe, DeepSeek, MiMo and OpenRouter. In the first milestone Muse Spark 1.3 covered D3D12 and independent R4 observations, DeepSeek V4.1 Flash covered traversal and physics, MiMo V2.6 Pro covered the portable interface and Mistral Large 4 covered the D3D11 reference and offline validation. Keep free endpoints on public code and synthetic inputs. The [gameplay notes](renderer/native/N6_GAMEPLAY.md) identify the actual comparisons and their limitations. Keep Gemini 4 Neon at Medium for the phase review, including the composition check.

For N7 the owner approved Muse Spark 1.3 at Medium for GPU passes, Qwen Token Plan for scene data and validation, and OpenRouter Free for bounded tests and inventory on public material. Use Qwen 3.8 Max at Medium for scene work, DeepSeek V4.1 Flash at High through Qwen for the R4 observer and Qwen 3.8 Flash at Medium for validation. Stop assigning Qwen work at 30% monthly use. After reaching that limit in N7 M1, the owner approved GLM through Z.ai, Muse and OpenRouter for the remaining work. Keep Z.ai five-hour usage below 50% where possible. Check usage before dispatch and leave headroom for active tasks. Keep OpenRouter Free on public code and synthetic inputs. The coordinator owns integration and hardware runs. On 15 December 2026 the owner selected Claude Opus at Medium for the independent N7 review and any rechecks, including the lighting check. Keep more than 50% of the Claude weekly allowance available.

| Owner | First assignments after approval | Later assignments |
| --- | --- | --- |
| A · Backend | Separate native startup from compatibility, inventory legacy services, implement queue and resource lifetime, descriptors and pipeline state | Lighting, shadows, reset and removal of remaining device dependencies |
| B · Scene | Map the level loader and traversal, define geometry and material identity, preserve draw order and LODs | Static materials, foliage, dynamic objects, animation and transparency |
| C · Validation | Qualify the R4 route, compare repeated runs, build independent image and submission checks | HUD, UI, PiP and temporal state, with independent review of the affected checks |
| Coordinator | Freeze interfaces, assign shared headers and build registration, integrate revisions and operate the test machine | Verify fixes, collect evidence, update estimates and schedule phase reviews |

Start N0 recording, N1 device work and N2 loader analysis together. Freeze the draw record, resource ownership and comparison format before parallel producers and consumers depend on them. N2 comparisons require a repeatable N0 reference and working N1 resources. N3 requires live N2 draws. Start independent later work as interfaces stabilize. Keep acceptance in phase order.

Each writer checks the assigned checkout, base and allowed paths before editing. Use separate worktrees and build outputs. One operator runs game, GPU and focus tests on a disposable install under the [shared test lock](renderer/HANDOFF.md#verification-and-test-ownership). Release after each launch and cleanup. Keep offline checks outside the lock and builds outside timing runs.

## T3 test mutex

The coordinator and every worker must use the shared AgentMutex PowerShell 7 helper at `$HOME/agent-mutex/Invoke-AgentMutex.ps1`. Read the adjacent README. Use `-Status` to see the holder and `-Queue` to check the waiting order. Use `-Owner 'OGSR native / <test>' -WaitSeconds 600 -Run { ... }` for each game launch, GPU test (including WARP), benchmark or foreground-window test. A status probe grants no ownership. Never bypass a busy lock or nest the wrapper around a runner that already acquires it.

Check for competing game, GPU and capture processes inside the lock. Run synchronously, check exit codes, wait for children and complete cleanup before returning. Release immediately between separate launches. Keep builds, input preparation, offline analysis and retry delays outside the lock.

Lock acquisition timeouts only defer a test. Keep it pending, continue independent work and retry with bounded waits until available. Record the pending test, owner and next step in any handoff. Only a run that started can produce a test verdict.

## Checkpoint cadence

- **Each verified milestone, including the fourth in a phase.** Append a [native checkpoint](DX12_NATIVE_CHECKPOINT.md) with the tested revision, evidence, decisions, remaining gaps and next action. Update the [tracker](#updating-the-tracker), commit, push and verify the remote revision. Continue without asking for compaction.
- **Each phase, starting with N0.** Complete the [independent review](#phase-reviews) and resolve blocking findings. Record a separate phase checkpoint with the review outcome and resume instructions. Commit, push and verify it. Summarize the checkpoint in the thread, ask the owner to compact and pause before continuing. This rule supersedes the older research compaction cadence for native work.

## Phase previews

Record one combined preview from the final integrated build of each phase. Cover all four milestones and keep earlier visible features enabled. Choose a route that exercises the changes together. If a separate state or route is needed, include it as a clearly identified segment in the same video. Explain what still uses diagnostic shading and which checks require separate evidence, such as lifetime or history validation.

Capture the final game image at **2560×1440** after scene, first-person geometry, effects and UI composition. Keep comparison readbacks clean. Draw the label last on the live backbuffer in every private test build, including routine diagnostic runs. Use the short test-lock name in white on a dark backing at the top left. Leave shipping builds clean. Use `R5 / <test>` on DX12 and `R5 Vulkan / <test>` on Vulkan. Use the owner-approved N6 video watermark. Centre white antialiased Segoe UI Semibold (`seguisb.ttf`, 36 px) on an opaque `#0E1116` rectangle at (8, 4), 46 px high at 1440p. The reference label `R5 / n6-full` used a 236 px width. Adjust the width to fit each label with horizontal padding and keep HUD details clear. Scale the label proportionally at other resolutions. Verify the live pixels after drawing. Preserve the same label exactly once in exports. Check readability at 720p playback as well as native size.

Deliver **H.265 (HEVC) in MP4** with the `hvc1` tag and fast start. Preserve capture cadence, colour and chapters. The owner selected the 36.4 MB N6 preview at 1440p50 over 28.6 seconds as the quality reference (10.2 Mb/s average). Start SDR previews with `-c:v libx265 -preset slow -crf 27 -maxrate 14M -bufsize 20M -pix_fmt yuv420p -tag:v hvc1 -movflags +faststart` and BT.709 colour tags for BT.709 material. Let file size vary with length and scene complexity. Prioritize readable UI, motion and a compact file over fine foliage detail. Isolated label pixel differences are acceptable when the label remains readable.

Encode from the original capture when available and retain it through verification. Compare decoded gameplay and menu frames against the final display samples. Check frame count, timing, edges and label readability. Verify clean comparison files independently. Give the owner a private link, resolution, frame rate, duration, file size and any limitations. Keep footage private unless the owner requests publication.

## Phase reviews

N0 through N10 are **phases**. Each phase has four **milestones**, the individual [checklist items](DX12_NATIVE_PROGRESS.md#milestones). After **every phase**, starting with N0, use a freed worker slot for a fresh independent review. Use **Claude Opus at Medium** for N7. For all other phases use **Gemini 4 Neon at Medium** (`gemini-4-neon`, `thought_level=medium`). This applies to N9 and N10 if undertaken. Review the integrated phase once its four milestones have evidence. Individual milestones do not each trigger a phase review.

1. For N6–N8 include the applicable [HDR readiness check](#hdr-readiness-at-phase-review). Give the reviewer the phase criteria, base and tested revisions, diff, reproducible commands, evidence locations, negative controls and known gaps. Ask it to challenge the claimed coverage and identify missing or contradictory evidence.
2. Assign blocking findings to the responsible workers. Rebuild and rerun affected checks. Request a fresh recheck by the designated model at Medium of the revised evidence and unresolved objections.
3. Record the reviewed revision, reviewer and effort, verdict, findings, fixes and residual limits in the phase checkpoint. Keep the phase open if review is unavailable or blockers remain. Close it only after review and verification. Reviews add no extra tracker milestones.

### HDR readiness at phase review

Include the applicable check below in the independent review brief. Record the reviewer's pass or fail verdict, tested revision, reproducer, evidence and negative control in the phase checkpoint. Missing evidence, a failed check or an undetected negative control blocks phase closure until corrected and independently rechecked. Use the existing SDR profile and frozen tolerances. These checks add no scored milestones, HDR display requirement or credit toward HDR-1 or HDR-2.

#### N6 composition

Trace a representative gameplay frame and menu through the draw list and shaders. Identify scene colour before UI, the HUD and text order, alpha convention, masks and reticles. Show that colour decoding leaves non-colour data intact and that overlays can be composed independently of scene exposure. A pass boundary or identifiable shader stage suffices. Verify that the comparison catches a reordered overlay or incorrect alpha handling.

#### N7 lighting

Trace a known highlight above 1.0 in linear Rec.709/D65 scene units through lighting, bloom input and transparent composition up to display mapping. Record target formats, any pre-exposure scale and expected versus observed values at each boundary. Use FP16 where required or demonstrate equivalent range and precision. Show that scene precision is independent of the SDR swap chain. A deliberately clamped intermediate must fail the comparison even if the final SDR image looks unchanged.

#### N8 temporal state and presentation

Trace moving main and PiP frames through zoom, a camera cut and resize. Record each view's exposure scale, history owner and validity. Verify that compatible history uses the current scale and incompatible history resets. Use unity for an unscaled path. Reject a stale or cross-view history sample. Trace the lens, scene and UI through grading, tone mapping and output encoding, including fused stages. Show that each contribution is mapped as intended without double mapping, and that the presentation format can change independently of scene formats. Pass the existing SDR parity checks.

## N0

**Pin the R4 reference.** Start from the approved R4 revision `d023920df` and the [research handoff](renderer/HANDOFF.md#builds-and-evidence) at `9a6fdee16`. The [archived inputs](renderer/evidence/2026-12-13-game-inputs.json) identify the candidate save (`7bd26e88…`), profile, content and shader sets. The historical compatibility binary came from `35ce756b9`. Reproduce the reference before adopting it. A hash alone cannot recover a private asset.

1. Pin the install, adapter, driver, resolution, simulation step, weather, save, shader cache policy, profile and replay digests. Start with one fixed-resolution TAA profile, FG and external overlays off. Record the shader variant. Any reduced profile gets a separate ID and R4 control.
2. Define stationary, walk, doorway, turn and zoom transitions. Record actual camera matrices, actor poses, timestamps and cuts. Check the existing movement script against this route and add missing coverage. Reject drifting pairs even when inputs match.
3. Repeat R4 against itself. Archive colour, depth, object IDs, pass order, selected LODs, caster lists, material and fallback counts, and both view histories at named frames. Freeze tolerances from repeatability before R5 comparisons. Require exact identity and order for the ordered control. Record numeric image tolerances per target and justify exceptions.
4. Inventory every observed geometry layout, pass and legacy service. Identify required, optional and disabled features up front. Publish a small manifest and keep raw captures, saves and assets private. Stop comparisons if the reference cannot repeat.

## N1

**Separate device ownership from compatibility.** Extend the [direct queue and per-index fences](../ogsr_engine/Layers/xrRenderDX10/r5_device.cpp#L292) and [device creation](../ogsr_engine/Layers/xrRenderDX10/r5_device.cpp#L135). Add an explicit opt-in native path with a distinct runtime marker. Keep compatibility diagnostics separate. Fail visibly on missing resources or device errors.

Use persistent default-heap geometry and textures, bounded staging uploads, frame-local constants and descriptors retired against the submission fence. Track resource states and generations through unload and reset. Cache pipelines by shader bytecode, input layout, render formats and fixed-function state. Validate the existing FXC bytecode and reflected bindings per permutation. Exercise exhaustion, stale handles, resize and shutdown with frames in flight. Reuse [detached replay](../tools/renderer_research/frozen/replay12.cpp#L159) as a correctness reference. Avoid its per-replay allocations and synchronous readbacks in live rendering.

## N2

**Draw real level data.** At [LoadBuffers](../ogsr_engine/Layers/xrRenderPC_R4/r4_loader.cpp#L261), upload the original vertex declarations, vertex data and 16-bit indices before the CPU buffers are freed. Preserve normal and alternate geometry IDs, base vertex, index ranges, slide windows and material IDs from [Fvisual](../ogsr_engine/Layers/xrRender/FVisual.cpp#L39) and [FProgressive](../ogsr_engine/Layers/xrRender/FProgressive.cpp#L65).

Submit one known opaque family using the loaded camera, native colour and depth targets and ordered indexed draws. Compare against a matching R4 diagnostic pass, then expand coverage. Require a deliberate missing draw and a wrong transform to fail comparison. Record all exclusions. A flat-colour pass can pass this check only against its matching diagnostic reference.

## N3

**Connect normal gameplay.** Use [CLevel::OnRender](../ogsr_engine/xrGame/Level.cpp#L447) and the [regular frame loop](../ogsr_engine/xr_3da/device.cpp#L414). Preserve [static traversal](../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L118), sector changes, portal clipping, HOM, LOD and worker joins. Extract draw records before [D3D11 binding](../ogsr_engine/Layers/xrRender/r__dsgraph_render.cpp#L56). Keep a stable mesh and material handle, object generation, selected submesh, pass, view, transforms and ordered range. Synchronize or disable unused R4 tasks before bypassing their consumers.

Use CPU visibility and ordered DrawIndexedInstanced first. Compare submitted IDs, geometry ranges and depth as the actor walks, turns and crosses a portal. Verify the live world still renders when the [11On12 surface import](../ogsr_engine/Layers/xrRenderDX10/r5_device.cpp#L307) is disabled. Publish the first moving geometry evidence as partial.

## N4

**Make Cordon recognizable.** Reuse [DDS decoding](../ogsr_engine/Layers/xrRenderDX10/dx10Texture.cpp#L51) before D3D11 texture creation. Preserve colour space, compressed formats, mip chains and sampler choices. Bind terrain layers, buildings, props and foliage, including instancing, alpha cutouts and LOD transitions. Add sky, sun and fog. Use a diagnostic material for unsupported content and count its screen coverage. Replace every required diagnostic material before acceptance.

## N5

**Exercise the walkable world.** Test the pinned path and free movement with real collision. Repeat load, unload, save reload, resize, minimize and restore. Check allocation and descriptor high-water marks after warm-up, retirement of old level resources, debug-layer errors and clean exit. Compare the route against the reduced R4 control. Publish a reproducible preview with its exclusions and an R4 rollback recipe. Re-estimate remaining work from actual coverage.

## N6

**Restore dynamic gameplay.** Extend [dynamic traversal](../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L164) to native rigid and skinned packets with per-instance transforms, bone palettes and motion history. Cover NPCs, interaction, first-person animation, HUD, text and menus. Check occlusion, spawn and despawn, animation continuity, input and ordering. Exercise at least one moving actor and one interaction on the route.

## N7

**Complete world passes.** Build the required G-buffer, sun cascades, local lights, lighting resolve, sky and weather passes. Traverse each shadow volume independently and include off-screen casters, alternate meshes and alpha-tested foliage. Check depth per cascade with omission and wrong-matrix controls. Cover decals, particles and sorted transparency before final composition. Reconcile all pass inputs and outputs against the N0 inventory. Retire simplified lighting where the agreed profile requires full shading.

### N7 M4 player weapon visibility

On the agreed Cordon route, render the player's equipped weapon natively in the main first-person view whenever it is visible in the matched R4 reference. Check its position and depth relative to the animated hands during movement. Retain matched frames for review and show the weapon in the N7 gameplay preview. Keep M4 open if only the arms or NPC weapons are visible. PiP lens composition and temporal effects remain in N8.

## N8

The [N8 work batches](renderer/N8_BATCHES.md) break down the four milestones. **[M2](renderer/N8_M2_TRACKER.md#integrated-acceptance) was accepted on 24 December 2026 and [M3](renderer/N8_M3.md) on 28 December.** [M4](renderer/N8_M4.md) closed N8 on 30 December, after the owner's session. The [M2 plan](renderer/N8_M2_PLAN.md) covers the dependency audit, Vulkan reuse, [provisional staffing](renderer/N8_M2_PLAN.md#provisional-staffing) and revised estimate. The acceptance criteria below remain unchanged.

**Accept the first native level.** Give main and PiP independent camera state, targets, history, velocity, jitter and invalidation on cuts, zoom, reload and resize. Verify lens composition, postprocessing, TAA, HUD and UI against the pinned R4 profile. Resolve all required missing or translated work. Trace startup and frame ownership, including background jobs and presentation. Require zero D3D11On12 creation, translated draws, imported R4 images and unclassified submissions. R4 may run separately for validation.

Run the repeatable route and a human-controlled session. Verify actual desktop Alt+Tab, resize, reload, exit, a clean debug run and successful return to R4 on a separate launch. Publish the revision, build digest, launch steps, coverage ledger, paired intermediate and final images or compact metrics, and limitations. Missing required evidence keeps N8 open. A performance loss is reportable and does not invalidate a correct level. Vendor upscalers, frame generation, third-party injectors, arbitrary mods and other levels remain outside this first profile.

## N9

**Reopen the [density comparison](renderer/phases/PHASE_4.md#independent-review) after N8.** Use distinct additional objects and a second representative workload. Hold quality, motion, all views, casters, histories and fallbacks constant. Separate correctness captures from clean runs. Compare ordered R4 and R5 with compute culling and counted indirect draws. Report the first density exceeding the warmed R4 p95 ceiling, the 10% stretch target, A/A spread and any inconclusive ranges. Link accepted evidence back to the original Phase 4 checklist. Never infer capacity from duplicated draw calls.

**Repair our own CPU work before crediting the API.** The [optimization research](renderer/optimization/README.md) of 31 December 2026 supplies the experiments. Its savings are hypotheses until measured. Work starts only after the owner approves the fork and the move is complete. Scope is Cordon.

| Milestone | Work | Stop or reject when |
|---|---|---|
| M1 · Pin and measure | Quiet Cordon, a density sweep, one long fight per renderer, first-use and return events. Second-view controls if the clean fork has one, otherwise recorded as not applicable. Split `r_commit` and align CPU, submission, GPU and presentation by frame ID on [all frames](renderer/optimization/DX12.md#a-repeatable-capture-plan). Trace the [shared hitch](renderer/optimization/DX12.md#the-roughly-06-second-hitch) separately on R4 and R5. | Parts leave more than 10% of the frame unexplained |
| Review | Gemini 4 Neon and GPT-6.3 Astra review the measured hot spots separately. The Tech Lead receives the ranked list before any fix. | |
| M2 · Prove parity, remove repeated CPU work | Reconcile the drawn work with R4. Compare [five rigid hash passes with one](renderer/optimization/DX12.md#falsifiable-first-repairs), then share checked immutable meshes. Preserve invalidation, rejection of damaged data, histories and shadow pose identity. | The switch removes less than half of `r_commit` at matched payload, or the saving does not grow with bytes |
| M3 · Compare ordered and indirect drawing | Use the repaired ordered path as the control. Then CPU-written indirect draws, GPU culling and counted indirect draws, [one step at a time](renderer/optimization/DX12.md#gpu-driven-rendering-in-small-steps), starting with compatible opaque runs in the far cascade. Cache stationary lamps only after counting real repeats. [Exact sun caching is rejected](renderer/optimization/DX12.md#sun-shadow-caching-fails-its-first-test). | Most runs hold one or two draws. Extra queues, threads or early submission lack a measured stall |
| M4 · Report | Paired median, p95 and tails, latency, memory peaks, repeat variation, image parity and negative or inconclusive results. List savings from engine repairs apart from savings that need an explicit API. | |

Before implementing an idea from the books, check its [limits and corrections](renderer/optimization/DX12.md#corrections-and-dated-advice) and the [GPU culling rules](renderer/optimization/Vulkan.md#rules-for-gpu-culling).

N9 plan by Claude Opus 5.6 (Claude Code), based on research by GPT-6.3 Astra, Claude Opus 5.6 and Gemini 4 Neon.

## N10

**Decide whether to expand.** Apply the [production criteria](renderer/phases/PHASE_5.md#production-decision). Require two equivalent CPU-limited workloads with at least 5% median whole-frame improvement beyond noise and acceptable tails and latency, or a separately budgeted, demonstrated capacity or feature benefit. Report VRAM, cold starts, warm timings, driver coverage and unsupported cases. Revisit discrete Radeon and older hardware. Retain R4 while evidence or maintenance ownership is missing. Document a go, defer or stop decision separately from any release.

## Post-parity HDR

Start only after native gameplay and SDR visual parity are accepted and the owner separately authorizes HDR work. Both phases sit outside N0–N10, their scores, estimates and acceptance checks. SDR remains the default, rollback path and parity reference. No current milestone requires HDR implementation or display hardware.

DX12 and Vulkan use the same milestone titles, [colour conventions](renderer/native/NATIVE_ARCHITECTURE.md#colour-management-and-display-ownership), shader equations and evidence requirements. Each backend qualifies its own output modes and supported integrations. [Decision 0021](renderer/decisions/0021-hdr-readiness.md) covers the audit, calibration and test design. Run the [independent phase review](#phase-reviews) separately after each set of four milestones. Retain the tested revision, reproducer, failures and limitations at both checkpoints.

## HDR-1

**Native HDR output.** Deliver an opt-in test path. Keep it experimental through HDR-2.

| Milestone | Evidence required |
| --- | --- |
| M1 · Display detection, HDR10/scRGB negotiation and SDR fallback | Identify the active display, distinguish OS enablement from capability, query DXGI format and colour-space support, and check signalling results. Verify HDR10 and scRGB where available. Exercise a rejected request and restore the complete SDR chain and transform without changing desktop settings. |
| M2 · Scene-linear colour, exposure, tone and gamut mapping | Capture values above one in the appropriate FP16 targets. Verify exposure, grading domain, highlight roll-off, gamut conversion and a single display encoding against numerical vectors. Reject premature clipping and double encoding. |
| M3 · HUD, menus, transparency and PiP composition | Check transparent blending in scene light, independent main and scope exposure, one mapping per lens contribution and display-linear UI composition. Verify text, reticles and menus at independent UI paper white over bright and dark scenes. |
| M4 · Calibration, settings, test patterns and persistence | Provide peak, black floor, scene white and UI paper white controls, bounded overrides and reset. Verify ramps, neutral and saturated patches, per-display persistence, and distinct requested and effective settings after restart. |

**Exit** requires independent review of the experimental output, calibration and SDR fallback. Leave unsupported modes unavailable.

## HDR-2

**Compatibility and qualification.** Begin after HDR-1 passes independent review.

| Milestone | Evidence required |
| --- | --- |
| M1 · DLSS, FSR and supported Frame Generation integrations | Qualify each supported feature, SDK version and output pair. Verify actual input encoding, exposure ownership and scale, depth, motion, jitter, reset, and matching HUD-less and UI inputs. Document unsupported combinations and demonstrate their fallback. |
| M2 · Temporal stability, bloom, weather and exposure transitions | Test bright and dark transitions, camera cuts, zoom, animated PiP and resolution changes. Check per-view history reset or rebasing, stable bloom thresholds, weather highlights and transparency in motion. Include stale exposure and incorrect UI white controls. |
| M3 · Monitor switching, device recreation and SDR regression | Move between HDR and SDR displays, toggle OS HDR, resize, change window mode and recreate the device. Confirm safe retirement, renegotiation and recovery. Re-run unchanged SDR image and gameplay controls after returning to SDR. |
| M4 · Hardware validation, performance, memory and final acceptance | Publish pre-map float and encoded captures, numerical errors, settings, real display checks and negative controls. Distinguish measured panel luminance from unmeasured behaviour. Report peak VRAM and GPU timing deltas against matching SDR runs. List qualified and unqualified configurations. |

**Exit** requires independent review of this evidence before any optional HDR mode can ship. A pass on one backend or output mode does not qualify another. Keep SDR selected by default.

## Planning ranges

### Parallel AI elapsed time

These are cumulative hours from implementation approval with three worker slots, one coordinator and one shared GPU. They include integration, normal hardware runs, review and rework. The planning midpoint through N8 is **90 hours**. Quota interruptions, waits for unrelated GPU users and scheduling the required human play session are additional. N8 stays open until that session passes.

| Phase | Evidence expected | Elapsed hours |
| --- | --- | ---: |
| N0 | Repeatable R4 reference and pass inventory | 2–5 |
| N1 | Native resource lifetime and validation | 4–9 |
| N2 | First real opaque geometry with fault controls | 7–14 |
| N3 | Live camera through Cordon geometry | 10–20 |
| N4 | Textured world, foliage and sky | 15–30 |
| N5 | Walkable static preview with reload and resize | 20–40 |
| N6 | Actors, interaction and HUD | 30–55 |
| N7 | Lighting, shadows and effects preview | 42–80 |
| N8 | Native Cordon acceptance and evidence | 60–120 |

Re-estimate after N0, N2 and N5 using measured integration cycles, outstanding material and pass coverage, legacy device dependencies and test throughput. The [research retrospective](renderer/phases/RETROSPECTIVE.md#coordination-cost-and-recovery) documents earlier parallel work and the serial hardware checks. It provides no measured speedup factor. Estimate N9 and N10 separately after delivery.

### Revision after the N2 runs

N0 took about three elapsed AI hours and N1 about 70 minutes. N2 took about an hour through independent review. One simple shader family used the existing N1 root signature, with R4 still handling visibility and presentation. Across eleven N2 launches that produced the complete eight diagnostic files, the median interval between the first and last timestamped game log messages was 27.25 seconds, ranging from 18.83 to 34.60 seconds. This describes iteration time only. It excludes builds, offline verification and review.

With the same three worker slots, coordinator and single shared GPU, budget the following **additional** elapsed AI hours per phase. These are engineering judgments. Retain the rounded **60–120 hours cumulative through N8** until N5 establishes movement and reload costs. The initial table above is preserved for comparison.

| Phase | Additional hours | Main uncertainty |
| --- | ---: | --- |
| N3 | 3–6 | Produce records before D3D11 binding, maintain traversal and joins, present without importing the R4 scene |
| N4 | 6–12 | Texture formats, mip chains and samplers, alpha testing, instancing, terrain and shader linkage |
| N5 | 4–9 | Free movement, load cycles, window transitions and retirement under repeated use |
| N6 | 10–18 | Object generations, animation history, unexplained material identities, HUD and interaction |
| N7 | 13–27 | Independent shadow traversal, lighting, transparency and the breadth of the N0 pass inventory |
| N8 | 18–42 | Remove legacy services and translated work, reconcile PiP histories and UI, complete debug and play acceptance |

Only 599 of 1,337 static calls per ordered sample reached the diagnostic. The remaining 738 include 319 instanced and 141 progressive submissions. All dynamic draws, material shading, lighting, lens composition and the legacy loading and UI paths still need work. Passing the first family provides little evidence about those costs. Re-estimate after N5. Human availability, unrelated lock contention and quota interruptions remain outside the ranges.

### N5 revision · 13 December 2026

**GPT-6.3 Astra (Codex).** Allow **36–76 additional elapsed AI hours through N8** under the same staffing, test and review assumptions. This replaces the N2 projection of 41–87 hours remaining for those three phases. Keep the older estimates above for comparison. The [N5 evidence](renderer/native/N5_WALKABLE.md#coverage-and-recording) supports a smaller integration allowance for traversal and static geometry. It gives little information about the cost of replacing the remaining translated services.

| Phase | Additional hours | Basis for the range |
| --- | ---: | --- |
| N6 | 8–16 | Reuse the ordered view, live input and unload checks. N0 counted 169 opaque dynamic submissions in the reference sample. Object lifetime, bone history, first person, interaction and HUD are still separate acceptance work. |
| N7 | 12–24 | Materials, cutouts, instancing and atmosphere now work on the static pass. N0 also saw 510 dynamic shadow submissions. Independent cascades, deferred lighting, transparency and effects remain. |
| N8 | 16–36 | In-process reload and resize now have repeatable controls. Four legacy service categories, thousands of debug warnings, PiP composition, temporal histories, whole-process auditing and human acceptance still dominate uncertainty. |

These ranges include rework and independent review. The previous N5 projection was conservative. The two final window runs took about 40 and 46 seconds including loading and exit, while the paired wall runs took about 30 and 41 seconds. Several integration cycles fit into an hour on this machine. Those timings are test turnaround, not render benchmarks. Do not extrapolate them to shader parity or device removal. Quota interruptions, unrelated test-lock contention and waiting for a human session remain additional. Revisit after N6 object coverage and N7 pass counts. N9–N10 remain outside the estimate.

### N6 review · 14 December 2026

**GPT-6.3 Astra (Codex).** Retain **28–60 additional elapsed AI hours through N8** under the N5 assumptions, with 12–24 for N7 and 16–36 for N8. The [N6 comparisons](renderer/native/N6_GAMEPLAY.md#independent-review) established motion and overlay ordering on a reduced scene. Reintroducing the full R4 workload still changes object submissions. Native UI still runs alongside legacy services. Both risks remain within the existing ranges. Revisit after measuring the N7 passes. The HDR readiness checks fit within phase review. HDR output and qualification remain outside these estimates.

### Original engineering estimates

| Scope | Provisional effort |
| --- | ---: |
| N0 reference, N1 resources, N2 geometry, N3 live scene | 2–3 + 4–7 + 3–5 + 3–6 engineer-days |
| N4 materials and N5 walkable preview | 5–10 + 3–5 days, 20–36 days cumulative |
| N6 dynamics and N7 world passes | 7–14 + 7–14 days for reduced coverage, 34–64 days cumulative |
| Through N8 | [28–53 engineer-weeks](renderer/decisions/0019-scene.md#expansion-estimate) as an initial comparator for a supported level, including earlier work |

These are planning assumptions. The short ranges cover partial previews. The original supported-level estimate used a different feature mix. Revisit it after N0, N2 and N5, especially the cost of removing legacy device dependencies. Estimate N9 and N10 after native coverage is known. The [production estimate](renderer/phases/PRODUCTION_ESTIMATE.md) includes rollout work beyond this plan.

## Updating the tracker

Keep [the checklist](DX12_NATIVE_PROGRESS.md) as the source for the SVG and interactive tracker. For each completed item, link the tested revision, exact inputs, acceptance evidence and remaining gaps. Update the date, next dependency, validation paragraph and evidence links together. Keep four checks per phase in N0–N10 order. No research credit transfers automatically. Use the [handoff test procedure](renderer/HANDOFF.md#verification-and-test-ownership) for private archives and exclusive hardware runs.

Run `python -B docs/renderer/progress.py`, repeat with `--check`, then run `python -B docs/renderer/publish.py` locally. Commit the tracker, generated chart and evidence together. Follow the [publication procedure](DX12_RESEARCH_PLAN.md#branch-and-integration-rules) on dx12-research and verify both dashboard views.
