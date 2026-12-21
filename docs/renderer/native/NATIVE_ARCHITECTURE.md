# Native renderer architecture and decisions

**Author — GPT-6.3 Astra (Codex) · 13 December 2026**
**Updated — NVIDIA Nemotron 3 Ultra (OpenRouter, openrouter/nvidia/nemotron-3-ultra-550b-a55b:free) · 18 December 2026**

[Delivery contract](../../DX12_NATIVE_PLAN.md#delivery-contract) · [Current status](../../DX12_NATIVE_PROGRESS.md) · [Revisions and review outcomes](../../DX12_NATIVE_CHECKPOINT.md) · [Implementation tree](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/dx12-native-level/ogsr_engine) · [Validation tools](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/dx12-native-level/tools/renderer_research)

This is the engineering map for the Cordon implementation. Use the checkpoint for the latest verified revision, the phase notes for exact commands and failed experiments, and the evidence files for measured results. Paths below are relative to the implementation checkout. The research branch mirrors documentation.

**N8 M1 · 21 December 2026 · GPT-6.3 Astra (Codex)** — [Round 4](../N8_M1_LEAD_CHECKPOINT.md) on `dx12-n7-interactive` passes all eight scored frames. Occlusion and replay drift remain open. R4 stays the default. M1 remains at 32/36 pending owner approval for follow-up. See [v15 decisions](../decisions/0022-n8-m1-decisions.md) for the earlier design.

## Colour management and display ownership

[Decision 0021](../decisions/0021-hdr-readiness.md) audits the N5 baseline and records the conventions agreed with the Vulkan coordinator. SDR is the shipping default and visual-parity reference. After parity and separate authorization, [HDR-1](../../DX12_NATIVE_PLAN.md#hdr-1) builds experimental output and [HDR-2](../../DX12_NATIVE_PLAN.md#hdr-2) qualifies it. The [N6–N8 readiness checks](../../DX12_NATIVE_PLAN.md#hdr-readiness-at-phase-review) are required for phase acceptance. They require no new HDR output passes or allocations.

| When | Decision to preserve as the relevant code is written | Deferred work |
| --- | --- | --- |
| N6 · Actors and UI | Keep material colour separate from data channels. Keep HUD draw order, alpha convention, masks, text and reticles identifiable, with a pre-UI composition point. Keep animated object history separate from image history. | UI brightness controls, separate overlays where needed, calibration menus |
| N7 · Lighting and effects | Label texture interpretation and pass inputs. Use linear Rec.709 primaries with D65 white for the shared scene convention. Preserve highlights in appropriate FP16 lighting and effect targets. Keep the reduced preview clamps local to that shader. Avoid tying scene format to the swap chain. | HDR artistic tuning, new grading assets and wide-gamut asset conversion |
| N8 · Composition and temporal state | Record exposure and validity per main and PiP history. Identify the tone-mapping point for each lens input. Keep exposure, grading, display mapping and encoding distinguishable even if fused. Allow output format to participate in PSO and view selection where these are created. | Alternate output chains, platform detection, HDR capture and SDK qualification |
| HDR-1 · After parity | Share colour equations, units and test vectors. Backends own capabilities, signalling, compatible image formats and recovery. | Opt-in display tests, calibration and independent review |
| HDR-2 · After HDR-1 review | Qualify temporal effects, vendor features, monitor transitions, SDR recovery and real display behaviour per backend. | Performance and memory measurements and independent release review |

### N6 composition audit

Source baseline `a1cd00ea9`. This is a map for collecting the [required review evidence](../../DX12_NATIVE_PLAN.md#n6-composition). A source trace alone cannot pass the review.

| Boundary | What to preserve |
| --- | --- |
| Gameplay | `xrGame/Level.cpp:447–504` renders the world and then sets `ui_is_rendering`. Effects and optional ReShade can still run before HUD rendering. Using that boolean alone to label every subsequent draw as UI would incorrectly apply paper white to some scene content. Identify the caller and the actual contribution. |
| Indicators and text | `xrGame/HUDManager.cpp:324–354` orders the hit marker, target, game UI, fonts and optional pause text. Additional hints can follow. `Layers/xrRender/dxFontRender.cpp:136–177` can issue a shadow before each text batch. Preserve that order across batching and apply coverage only once. |
| Menu | `xrGame/MainMenu.cpp:317–337` calls the renderer before dialogs and fonts. Exercise this path independently of a loaded world. The commented postprocessing code below it cannot establish a live composition boundary. |
| Alpha | `Layers/xrRender/Blender_Screen_SET.cpp:145–209` selects shader variants and multiple blend modes, including source alpha, additive and multiplicative. The R3 `stub_default.ps:5` multiplies the sampled RGBA by the vertex colour. Record the chosen blend factors, authored RGB and alpha interpretation per draw. Applying sRGB conversion to the entire vector or premultiplying every input the same way would corrupt coverage. |
| Native output | `Layers/xrRenderDX10/r5_native_live.h:119–164` copies main colour to the swap chain and samples the result for evidence. Keep that pre-UI scene distinguishable from the final composed image. An order test must observe the latter. Keep the N5 scene-only capture contract intact. |

All C++ paths above start under `ogsr_engine/`. Keep the same meaning for scene, overlay and coverage in Vulkan. Reserve the actual presentation conversion for the backend. The phase checkpoint must pair a successful SDR comparison with a rejected mutation and an independent verdict. The additional review work uses existing frame captures where possible. If it exposes an architectural blocker, estimate the correction from that finding. The roadmap adds no speculative runtime cost or fixed schedule increment.

This guidance applies to new work as it reaches each boundary. No retrofit of the current RGBA8 diagnostic path or change to the pinned R4 baseline is required.

The [Vulkan HDR audit](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/7929e50045ed7b8b755af7a3edeb308c8b37ccff/docs/renderer/vulkan/HDR.md) adopted the same conventions and post-parity boundary. Share the shader equations and numerical test vectors when implementing those passes. Keep surface negotiation, OS display changes and recovery in each backend.

## Runtime paths

The engine statically links the R4 renderer. Start at `ogsr_engine/xr_3da/EngineAPI.cpp`, then follow `Layers/xrRenderDX10/dx10HW.cpp` under the same engine root. The console renderer number alone cannot distinguish the two R5 paths. Check the flags, startup marker, service list, first present and final counters together.

| Selection | Device and submission | Visible scene |
| --- | --- | --- |
| Default or `-r4` | Native D3D11 | R4 control |
| `-r5` | D3D11On12, D3D12 queue and composition | Translated R4 control |
| `-r5_native` or `-renderer renderer_r5_native` alone | D3D12 owns the device, direct queue, fence and native lists. D3D11On12 still supplies legacy services. | R4 via surface unwrap. Native diagnostics are offscreen. |
| `-r5_native -level_live` | Native indexed draws from the live camera. The swap chain receives native colour on world frames. | N3 material IDs. Loading may still use the translated output. |
| Add `-level_live_no_import` | Disable unwrap and legacy composition for the entire process. Check `LEVELPATH` at shutdown. | Native world frames and black loading frames. D3D11On12 services remain resident. |
| Add `-level_materials -level_surface -level_foliage -level_atmosphere` | Use the [N4 material, instance and lighting contracts](N4_MATERIALS.md). Each successive flag requires the preceding stages. | Textured static and progressive meshes, trees, sky, directional light and fog. |
| R4 with `-level_catalog -level_live_control` and the same N4 flags | Observe legacy calls. Draw an isolated D3D11 reference into private targets on sampled views. | R4 remains visible. Compare the sampled targets with D3D12. |

The opt-in path remains **partial**. N3 introduced direct scene output. N4 extended the same path to textured geometry. The [capture instructions](N4_MATERIALS.md#reproduce-the-surface-comparison) specify the extra replay and sampling arguments. The final gate requires a clean process without translated startup, loading, world, UI or presentation dependencies. Preserve the controls until each service has an owner and replacement. The [N0 service inventory](N0_CORDON.md#service-ownership) lists the dependencies.

## Ownership and lifetime

| Data | Producer and lifetime | Consumer and invariant |
| --- | --- | --- |
| Replay clock, route and camera | `xrGame/ImmersionReplay.cpp` and `Include/immersion_sim_clock.h`, reference run only | Align by replay index and actual camera. The unmodified clock is the timing control. |
| Level identity | `Include/level_geometry.h`, populated by the level loader | Use the level visual chunk index, geometry set and container indices. An address or a frame-local encounter number cannot identify a visual across runs. |
| R4 recording | `Layers/xrRenderPC_R4/r4_draw_capture.cpp`, `r4_casters.cpp` and pass hooks | Preserve order within each view, context and cascade. CPU event interleaving cannot establish GPU execution order. |
| Shared timeline | `Layers/xrRenderDX10/r5_device.cpp` for the device lifetime | Submit on one direct queue. Reuse an allocator, mapped storage or descriptors only after the actual submission fence completes. A completed value of all ones means device removal. |
| Native frames | `r5_native_frames.h`, `r5_native_arena.h`, three serial-indexed slots | Each slot owns a list, allocator and temporary storage. The swap chain index selects composition storage separately. |
| Persistent allocations | `r5_native_resources.h`, scoped to the owning registry | A handle is a slot and generation in one registry. Retirement invalidates lookup immediately. Release follows the last-use fence. Generation exhaustion cannot wrap into an old handle. |
| Shaders and pipelines | `r5_native_shader.h`, `r5_native_pipeline.h`, device scope | Validate reflected resources and stage visibility. Compare owned bytecode, semantic strings and state fields on cache lookup. A bytecode pointer or truncated hash cannot prove equality. |
| Level geometry | `Include/level_catalog.h` from load to unload, GPU buffers in `r5_native_level.h` | Both sets share the level lifetime. Use a set, buffer kind and index. No pointer crosses unload. |
| Diagnostic views | `Include/level_view.h`, `level_view_bridge.h`, `r4_level_diagnostic.h`, `r5_native_level_draw.h` | Hold each camera by value. N2 has a single ordered pair per process. Compare input order separately from issued calls and pixels. |
| Evidence | `tools/renderer_research/` and `docs/renderer/evidence/` | Private logs, assets and images stay outside Git. Publish input digests, controls, counts, limits, failures and explicit exclusions. |

Keep renderer-neutral data in ordinary C++ types with explicit units and stable IDs. Translate engine vertex declarations once at the loader boundary. Backend handles, SDK objects, resource barriers and command submission belong in backend files. R4 may inspect its own bindings locally. Offline tools should consume typed records or raw pixels with an explicit format. This separation is intended for reuse by another graphics backend. This branch implements D3D12 only.

## Decision record

### D01 · Freeze the control before comparing renderers

Identical input scripts originally produced different physics, animation, lighting, particles and even tree order. The [N0 experiments](N0_CORDON.md#ordered-controls-that-failed) isolate those causes. Reference mode pins time and selected random streams and breaks equal-visibility ties by traversal order. A pre-render thread wait failed four controls and was removed in `30ace961a`. Preserve the exact route, ordered identity and unlisted object matrices. Apply calibrated exceptions only to the named outputs and owners in the [holdout record](../evidence/2026-12-13-n0-repeat.json). Recalibration needs a new independent holdout. The reference mode changes scheduling and is unsuitable for performance measurements.

### D02 · Split device ownership before replacing the scene

Creating the D3D12 device and queue before attaching the translation layer lets us test native work on the same timeline while R4 continues loading the game. A native command list alone cannot establish that the scene is native. The hybrid markers declare which path supplies the world and presentation. The [startup validator](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/dx12-native-level/tools/renderer_research/startup) checks the selected mode and teardown because a fatal pilot returned exit code zero.

### D03 · Separate lifetime proofs from world rendering

Three slots exercise fence reuse independently of back-buffer count. The N1 probe uploads three small resources per resize epoch and checks retired data. Its offscreen triangle tests bindings and pixel output. Gated standalone tests queue work behind an unsignalled fence to force real pending submissions across drains. Keep level data in a separate owner so ending a probe epoch during resize cannot invalidate the level. See [N1 frame ownership](N1_RESOURCES.md#frame-ownership) and [lifetime tests](N1_RESOURCES.md#resize-and-shutdown).

### D04 · Keep debug failures visible

A native-only flush after unwrap fixed a state-transition failure. The [hybrid debug replay](N1_RESOURCES.md#hybrid-debug-investigation) still failed on translated vertex-to-hull shader linkage. Standalone native tests ran clean with the debug layer. These results have different scopes. Retain the failed full-process verdict and check linkage for each adopted shader pair. A root signature that accepts a binding layout does not establish stage compatibility. The N1 root has a shared b0, pixel t0 and static point-clamp s0. It covers only a subset of the shader cache.

## Reproduction and fault isolation

1. Confirm the branch, source SHA, executable hash, profile, content and shader cache against the milestone record. Follow the [build instructions](../../../CLAUDE.md#project-facts) and [N0 reproduction steps](N0_CORDON.md#reproduction). Keep private inputs and build output outside the checkout.
2. Run offline tests first. For every game, GPU, WARP or focus test, acquire the [shared T3 mutex](../../DX12_NATIVE_PLAN.md#t3-test-mutex) separately. Check competing processes inside it, capture the live desktop settings, run synchronously, restore the disposable install and compare the settings before releasing. If they differ, retain the snapshots and report the difference. See the [desktop safeguard](N1_RESOURCES.md#desktop-session-safeguard).
3. Confirm the route and renderer selection before comparing geometry. Check level data, draw order, camera, bindings and output in that order. Investigate the earliest difference. Keep failed pilots and negative controls alongside the passing run.
4. Publish small manifests and link them to the checkpoint. Record both the tested engine SHA and later changes to tools or docs. Use `git diff <tested>..<checkpoint> -- ogsr_engine 3rd_party/Src/ode` to check whether the engine changed. A clean diff covers those paths only.

## Contributors and audit trail

| Phase | Model | Work and examples |
| --- | --- | --- |
| N0 | Claude Sonnet 5.5 | Route capture, simulation clock, reference controls and initial attachment, level and pass instrumentation. Examples include `e46dd55dc`, `35bbfbb96`, `aceafa3d8` and `a85e6f48a`. |
| N0 | Claude Haiku 5.5 | Strict route reporting and the portable geometry split in `92f8e5c47` and `b2c0f10c0`. |
| N0 | Muse Spark 1.3 | Repeatability, object and tree attribution, timing and order fixes, including `33d852160`, `c8db5252f` and `b8377d682`. |
| N0 | Muse Ember 1.1 | Offline identity, pass, matrix and batch checks, strict numeric gates and bounded engine corrections. See `c0a519f6e`, `769784ee6` and `b6bbc1732`. |
| N1 | Muse Spark 1.3 | Selection, queue and frame ownership, storage, reflection, pipeline and device tests. See `cd2ae8b5f`, `394d965ca`, `017be8b7a` and `39b561a32`. |
| N1 | Muse Ember 1.1 | Startup and diagnostic checks, conflict cleanup and test corrections, including `c322aff4e`, `ff01755b6` and `ac576c139`. |
| N0 and N1 | Gemini 4 Neon, Medium | Independent phase reviews. See the [N0 verdict](../../DX12_NATIVE_CHECKPOINT.md#13-december-2026--n0-phase-review) and [N1 verdict](../../DX12_NATIVE_CHECKPOINT.md#13-december-2026--n1-phase-review). |
| Across phases | GPT-6.3 Astra (Codex) | Coordination, interface contracts, integration, test operation, analysis, evidence, documentation and publishing. |

Use the commit messages for file-level provenance. Git parses only the final trailer block. A provider can append a byline after a blank line and leave the model field in the body. For example, the trailer query returns an empty value for `dc24a4365`, `b344967b0` and `fbd76ca1e`. Read the full message before classifying a contribution as unattributed. Reviews and read-only investigations can have no corresponding implementation commit. The phase checkpoints identify their results.

```powershell
git log --reverse --format="%h %s | %(trailers:key=AI-Model,valueonly)" 603941c09..HEAD
git log --follow --format="%h %s | %(trailers:key=AI-Model,valueonly)" -- ogsr_engine/Include/level_geometry.h
git show -s --format="%h %B" dc24a4365 b344967b0 fbd76ca1e
```

## N2 · Implementation index

### D05 · Retain source identities through upload

[Geometry notes](N2_GEOMETRY.md#loader-contract) describe the two container sets and exact digest format. Reading the original chunks avoids reconstructing the level from legacy GPU state. The portable catalog owns names, ranges, layouts and resolved windows. It does not keep a second copy of raw vertex and index bytes. The level registry owns the actual D3D12 buffers until an idle unload. A full load-time readback costs extra copies and fence waits. That cost is acceptable for this diagnostic. Revisit staging and readback policy before timing a production path.

| Milestone | Model and setting | Responsibility |
| --- | --- | --- |
| 1 | Gemini 4 Hydrogen, Medium | Portable catalog `b3e3931b3`, loader adapter `e1219b6f2` and offline validation hardening `5a6f9c812`. |
| 1 | Copilot MAI Code 2, Medium | Persistent level upload, readback and retirement `dc24a4365`, `b344967b0`. |
| 1 | Mistral Large 4, Low | Independent Python source decoder and checker `fbd76ca1e`. |
| 1 | Z.ai GLM 5.3 Flash, High | Catalog invariants, failed append rollback and CPU tests `338dfbf2c`. |

### D06 · Carry per-view draws by value

The [N2 diagnostic contract](N2_GEOMETRY.md#opaque-diagnostic-contract) deliberately picks one material family from the real static graph. An independent binary decoder can validate every selected range. A prebuilt scene or hardcoded camera would skip the loader and live traversal that this milestone is meant to test.

`level_view.h` owns the portable draw description, matrix convention, selection predicates and exclusion counters. The R4 adapter converts a backend topology to a triangle-list predicate and joins each submitted record to the catalog using the live registry. Addresses serve only as temporary lookup keys inside the adapter. The published record carries level IDs and the original ordinal. The view owns its matrix, list and diagnostic directory. No queued view borrows the engine's graph storage.

The adapter runs immediately after the priority-zero static graph closes. PiP comes first. The main view must belong to the same device frame. Each copy happens before the next view can change the camera. The N0 log and the source files supply independent checks on the two captures. This one-shot capture hook is suitable for diagnostics. A continuous N3 producer must decouple selection from the stationary capture window, separate diagnostic I/O from scene data and retain synchronization with worker traversal.

### D07 · Separate API recording and compare outputs

R4 uses a separate deferred D3D11 context with the original level buffers. Executing its command list with state restoration enabled preserves immediate-context bindings and keeps the engine state cache coherent. Staging readback is synchronous on this control path.

D3D12 queues copies of both views and records them on the existing N1 native list. It looks up persistent buffers by kind, set and index, checks the byte spans, binds the original stride and a 16-bit index view and allocates one 256-byte-aligned constant slice per call. The N1 root signature covers vertex b0. The compiled pixel shader has no resources. A separate cache with one slot keeps the diagnostic PSO independent of N1's proof counters.

The submission fence owns the targets, descriptors, PSO and padded readbacks until completion. Collection at frame start may see earlier work still pending. In that case the next frame leaves the diagnostic alone. A full drain also checks for an incomplete pair. Only a completed pair may write the tightly packed planes and actual call receipts. There is no extra GPU wait in the native frame path. File writes and shader compilation can stall the CPU, so these runs cannot supply performance numbers.

| Milestone | Model and setting | Responsibility |
| --- | --- | --- |
| 2 | Gemini 4 Hydrogen, Medium | Portable view records and selection `de21154dc`, `2240685f6`, live R4 capture adapter `a2caa926c` and isolated D3D11 reference `a1856b1ec`. |
| 2 | Copilot MAI Code 2, Medium | Shared diagnostic shader `859efef53`, D3D12 recording `9f9177199`, retirement `ea74f8815`, reflection `b15f7b585` and optimized clear values `10841c38c`. |

### D08 · Require independent input and output checks

Each diagnostic run must satisfy the selection, transform, receipt and material-colour rules before a matching pair can pass. Comparing hashes alone would let both arms share a bug. The recorded static ranges come from the N0 inventory. Source decoding also supplies the vertex count absent from the log. The per-view verifier independently reconstructs the camera and requires exact cross-API bits. The [comparison notes](N2_GEOMETRY.md#matched-r4-comparison) give the decision order, evidence and mutation cases.

Gemini 4 Hydrogen at Medium implemented the offline checker in `ff1398961` and strengthened individual image checks, filter reconciliation and file validation in `01478a5aa`. GPT-6.3 Astra ran the hardware controls, decoded the source ranges, projected independent rays, checked all raw planes separately and exercised the verifier on changed real inputs.

### D09 · Inject faults at the last responsible call

In `65a5c9816` the bridge retains the PiP view by value until the main selection and omission ordinal validate. Otherwise an invalid ordinal could strand one view in the native queue. Both views keep their original ordinals and logged matrices. Only the main-view backend can skip an actual call or modify the constant uploaded for that call. One negative should change the receipt and pixels. The other should change pixels while preserving every receipt. A separate offline substitution of clean logs tests whether the checker relies on seeing a fault marker.

Gemini 4 Hydrogen at Medium implemented the controls. Z.ai GLM 5.3 Flash at High added ten CPU selection tests in `4d4683d33`. The latter exercise the portable header with synthetic data, including mixed exclusion reasons, rejected geometry and exact preservation of source ordinals. Run `tests/run_tests.cmd LevelView` for that subset.

### Working notes for later contributors

The N2 worker pool used Gemini 4 Hydrogen, Copilot MAI Code 2, Z.ai GLM 5.3 Flash and Mistral Large 4 for the commits listed above. OpenRouter's free Recursive Flint v1.1 model was also assigned an optional standalone upload test. That assignment was cancelled after the private debug preflight and full Cordon runs covered the upload path. It contributed no branch changes or acceptance evidence. The N1 resource test retains its original command line. The N2 isolated check ran on the RTX 3090. No N2 WARP result is claimed.

The [geometry record](N2_GEOMETRY.md) separates reproducible branch checks from private verification. The branch includes the catalog, draw and startup validators and the C++ tests. The original level bytes, raw images, full logs, route CSVs, scratch projection scripts and the small native preflight driver remain on the test machine. The notes specify the sampling method so another operator can independently reconstruct the checks with the pinned inputs.

## N2 review and integration risks

Gemini 4 Neon at Medium independently reviewed `8a99915b1..fdf0fdeb5`. T3 requested `gemini-4-neon` and the provider reported `gemini-4-neon-medium`. The [review checkpoint](../../DX12_NATIVE_CHECKPOINT.md#13-december-2026--n2-phase-review) records the reproduced checks. The review found no blocker for the two offscreen Cordon samples. We kept the tested engine unchanged. The four follow-ups below apply when extending the lifetime or coverage of that path. Locations refer to the reviewed revision.

| Area | Observed behaviour | Next change and verification |
| --- | --- | --- |
| Failed queue drain | In `xrRenderDX10/r5_device.cpp` around line 950, `destroy()` resets `level` and `levelDraw` only after a successful idle wait, so they can retain device children across teardown. The older frame, probe and draw objects are released outside the guard. | Before expanding device recovery, distinguish confirmed removal from a timeout on a functioning queue. A timeout alone cannot prove that in-flight resources are safe to release. Exercise both cases, check retained references and verify a fresh device cannot observe stale handles. |
| Alternate LOD windows | `xrRenderPC_R4/r4_loader.cpp` around line 176 reads inline `OGF_SWIDATA` in `OGF_FASTPATH`. The offline decoder also accepts an `OGF_SWICONTAINER` reference there. Cordon has no such reference. | Before qualifying another level, align both decoders and test a global alternate window reference, a bad index and conflicting inline and referenced data. |
| Readback mapping | `xrRenderDX10/r5_native_level_draw.h` around line 947 passes `nullptr` to readback `Unmap`. That describes possible writes to the whole subresource. The upload verifier already passes an empty written range. | On the next readback change use `D3D12_RANGE{0, 0}` for CPU read-only mappings. Repeat the debug preflight and byte comparisons. |
| Repeated use | `LevelUpload` accepts 256 buffers of up to 4 MiB each and requires both vertex and index data in both sets. The capture bridge and `LevelDiagnostic` expect one paired sample per process. Level unload does not rearm the completed capture. | For N3 move per-frame production out of the one-shot capture path. For N5 repeat load, unload and resize, track memory high-water marks and verify generation changes after fence retirement. Revisit capacities from measured data. |

The N3 producer belongs before the D3D11 bindings in `Layers/xrRender/r__dsgraph_render.cpp`. Preserve the selection order, per-view camera and visibility decisions there. Keep resource handles and ranges portable. Keep descriptor allocation, transitions and fence ownership in the native backend. Test a moving camera with scene-surface import disabled to distinguish native output from the translated R4 control.

## N3 integration decisions

See [Live camera on Cordon](N3_LIVE_CAMERA.md) for the call sites, sample schedule and evidence. N3 has three independent questions. Does the engine choose the correct items for the actor's current camera? Does D3D12 issue those items? Does the native image reach the presentation buffer? Preserve an observation at each boundary. An equality check between two copies of a single list would miss a dropped draw after selection.

| Decision | Consequence | Check |
| --- | --- | --- |
| Keep the simulation and the original visibility graph | Normal frame timing, real sectors, portals, HOM and the two frusta remain in play. Replay automation supplies user input. | Compare the route and per-view matrices separately. Check sector changes at the actual crossing. |
| Use level-local keys | A visual chunk identifies a static instance within a load. Its material is the shader-table index. A normal draw addresses one container pair and a contiguous index range. Its world transform is identity. | Require a valid load generation. Preserve order and repeated instances. Keep lookup indices out of the D3D12 descriptor namespace. |
| Capture at the CPU selection boundary | R4 can independently record what reached its own backend. The legacy one-shot diagnostics remain available for two archived samples. | Compare issued ranges in order. Check camera rays against original level data and check the raw planes against N2. |
| Reuse N1 slots independently of DXGI buffer indices | The queue signal protects the list, constants and offscreen targets together. GPU copies of the output must happen before the swap-chain buffer returns to present state. | Read main colour from the output buffer. Require a present receipt after the driver accepts the frame and a successful retirement count at shutdown. |
| Separate a live world frame from loading and menus | The translated surface is still useful for non-world work in this partial renderer. Native scene frames can omit the surface import. | Distinguish the import decision per frame from process-wide D3D11On12 module residency. Verify that world passes themselves stop before awarding native geometry credit. |

### How to interpret a disagreement

Start with the play index and the device frame. If they disagree, inspect the replay before comparing the renderer. If only one camera differs, check PiP save and restore, projection and culling thresholds. If cameras agree, compare submission counts, then ordered ranges, then the ID and depth planes. A different ID at equal depth can indicate a tie resolved in a different submission order. A correct ID with a wrong colour can indicate an incorrect material index or output copy. Matching output in two paths that share selection code still needs the independent R4 observations and the original-file checks.

### N3 camera implementation and checks

Grok 4.7 through Cursor at Medium wrote the portable selector in `c5d8cb163` and the loader, scene and camera adapter in `a756dbd3f`. The loader maps a visual pointer to its stable chunk and current load generation. Only the map uses the pointer. The immediate context collects after the existing SSA sort, before shader binding. Check the context **before** reading the collection flag. Deferred shadow workers can overlap the main graph and do not own that state. Extraction requires a valid binding, full normal range, pass zero, triangle list, type zero, a position float3 at offset zero and a shader name beginning with `default/`. The N2 capture switch is unnecessary.

Copilot MAI Code 2 at Medium implemented the continuous D3D12 backend and swap-chain barriers in `2a8d73817` and `0748ee8bb`. GLM 5.3 Flash through Z.ai at High implemented an independent R4 observer in `eae6f434c`. It builds its own visual map, checks bound buffers, stride and indexed arguments and observes submitted counts. The R4 backend hook lacks the vertex-count argument, so that word comes from the catalog. Progressive ranges have their own digest. Trees and nonzero passes only enter the total. The observer reconciled 2,519 control views including pre-roll.

Mistral Large 4 at Low added 13 portable C++ tests in `d604d1c77`. The full CPU suite passed 201 tests. Mistral Large 4 at Low and Medium developed the live evidence checks. GLM 5.3 Flash through Z.ai at High developed the projection check and the distinct startup contract in `81ff6df8d`. The [camera notes](N3_LIVE_CAMERA.md#offline-validation) describe failures caught during integration. GPT-6.3 Astra (Codex) coordinated the contracts, ran the builds, controlled hardware and independent comparisons and maintained the evidence and documentation.

### N3 world scheduling and ownership

The live switch has two jobs. The R4 adapter decides which CPU work to schedule. The D3D12 backend decides how each back buffer receives its image. Keep the two checks separate. Skipping the import alone still leaves the entire R4 world running in the pilot. Skipping every CPU task would discard visibility inputs used by the next frame.

| Owner | Live behaviour | Reason |
| --- | --- | --- |
| `r4.cpp`, `r2_R_calculate.cpp` | Skip detail dispatch, sun update, light export, asynchronous environment, rain and sun work before submission. Keep sector updates, main particles and bones. | A bypassed consumer cannot provide the corresponding join. |
| `render_main` | Reuse early static work where available, ensure it otherwise, then join. Dispatch dynamic calculation, wait for the particle and bone jobs and join dynamic work before extracting the list. | HOM, portal frusta and scene insertion must finish before reading or clearing their graph. CPU HUD insertion also registers lens bounds. |
| `CRender::Render` | Extract the priority-zero static graph with the current view and sector. End the temporal input interval, restore the display target and normal viewport. | Later UI work expects display state. A scope view owns a temporary projection and a separate visibility calculation. |
| `RenderPipScopePass` and `End` | Keep cleanup at the existing owners. | An early reset or a second cleanup can erase state for the next view. |

GLM 5.3 Flash through Z.ai implemented the native live gate in `0d837ff34`. Copilot MAI Code 2 at Medium implemented the scheduling split in `0207505dd` and restored the display state in `2985e47ed`. Mistral Large 4 at Medium added the paired issue and LOD checks in `87ec5f3a4`. GLM 5.3 Flash through Z.ai at High implemented the route matrix correction in `e48720fbe`. The inputs, precision decision and original failing cases are in the [camera investigation](N3_LIVE_CAMERA.md#camera-precision-investigation).

### Separating direct presentation from disabling import

Copilot MAI Code 2 at Medium implemented `71fd6d516`. A live main view always copies the D3D12 diagnostic colour to the current swap-chain buffer. When there is no world view, ordinary live mode can still present R4 loading work. For a stronger control use `-r5_native -level_live -level_live_no_import`. The last switch only applies inside native live mode. It replaces the loading image with a black D3D12 clear. The test deliberately loses those screens. It does not remove the D3D11 device, translated asset creation or the CPU work that feeds visibility.

The backend records actual path counts. A disabled path that reaches unwrap or composition fails. Confirm the direct count against successful live present receipts. In ordinary live mode require equal unwrap and composition counts, zero black clears and direct plus composition equal to the total retired. With import disabled require zero unwrap and composition counts and direct plus black clears equal to the total retired. Any missing gameplay view also fails the separate chronological camera and draw checks. GLM 5.3 Flash through Z.ai implemented the distinct R4 control and live shutdown checks in `5692e2784`. Keep the old R4, compatibility and hybrid startup checks strict.

### Progressive window selection

Grok 4.7 through Cursor at Medium implemented the traversal and window selection in `846638153`. Use the same normal-pass map order, stable reference tie-break and descending projected-area item sort in both paths. In the native immediate pass skip the world transform bind and clear the sorted batches before any shader, geometry or instance submission. The normal R4 control still draws them. Never read immediate collector state from deferred contexts.

The portable `level_live.h` selector calculates the progressive window using projected area, the two engine thresholds, the LOD multiplier and the original float rounding. The native producer reads the normal catalog table and checks the mesh bases. The R4 observer sees the resulting first index and count at the draw site. An independent ordered digest of the six fields catches disagreement without adding type 2 to the type 0 renderer. This distinction matters for N4. Progressive trees, alternate shadow geometry and actual rendering of those LODs are separate work.

GLM 5.3 Flash through Z.ai at High added seven permanent cases in `65fae176d`. Run `tests\run_tests.cmd LevelLive` for the twenty live tests or omit the filter for the full suite. The tests cover the projected-area thresholds, multiplier clamps, halfway rounding, a nonzero index base, an empty triangle range, invalid metadata and the six-word order digest. The reference hash includes the zero-count row. Dropping that row would change subsequent ordinals while leaving the image unchanged.

### N3 review follow-ups

Gemini 4 Neon at Medium found three non-blocking issues in the integrated N3 revision `648466791`. GPT-6.3 Astra (Codex) checked the catalog guards and queue sequence and recorded these decisions for subsequent work.

1. Before issuing native progressive draws, check the **absolute** end index in both `Include/level_live.h` and `Layers/xrRenderPC_R4/r4_live_issue.h`. Use widened arithmetic for `iBase + window.offset + 3 * window.num_tris`. Add a negative case where the offset alone fits and the base takes it outside the buffer. `level_catalog.h` already verifies the full visual range against the buffer and the relative window against the visual. Those checks protect an intact N3 catalog. The two local checks in isolation omit the base.
2. In `r5_device.cpp`, handle failed signals consistently across live and one-shot work. Account for an already signalled fence even if live commit fails. Path counters currently advance while recording. They are evidence only after a successful shutdown reconciles receipts, retirement and totals. Exercise failed close, signal, commit and present before relying on them for fault recovery.
3. `r5_native_live.h` keeps readback resources mapped and reads after fence completion. The captured hardware data was consistent. Revisit per-read mapping and range hints if supporting other memory configurations or capture tools. Preserve fence ordering in either design.

The four full-process warning IDs also occurred before N3. The review found no corresponding level pass operation, but the queue alone cannot assign ownership of each warning. Preserve strict debug failure and isolate remaining services during removal. The scope of this pass is the live camera and selected static geometry.

## N4 · Materials and cross-API ownership

### D10 · Preserve the original material table and logical mip dimensions

[Texture ingestion](N4_MATERIALS.md#ownership-and-identity) uses a separate table of names and a per-shader list of indices. Deduplicating texture storage must preserve repeated slots in the material. The engine's file search order matters when a level and global archive supply different bytes under the same name. The independent archive check records the chosen data. Comparing R4 and native alone could miss a shared search-order mistake.

Keep the decoder adapter on the engine side. A decoded image is borrowed for one upload. `Include/level_texture.h` owns the format labels, logical extents, mip row contract, validation and stable texture IDs. A backend can use its own allocation strategy, copy alignment, image states, descriptor layout and synchronization. It must preserve the image dimensions, active rows, sampler choices and slot mapping. Never expose a row padded for one device as the source pitch required by another.

D3D12 uses a separate level texture owner on the shared queue. A resource becomes available to look up after the upload set is sealed. A completed load has no reference to decoder memory. Synchronous readback at load is a correctness check with a cost. Keep it out of frame submission. A later streaming implementation will need a fence-based publication point and explicit ownership of staging data until then.

### D11 · Close the progressive range gap before drawing those meshes

The N3 review identified a count check that used a relative slide-window offset against a whole index buffer. `1ebf7ebe8` also checks the widened absolute end in both the CPU selector and the independent R4 observer. The regression uses a base of 12 and a nine-index window. A 15-index allocation could pass the old guard, although the draw ends at 21. A second window ending at exactly 24 in a 24-index allocation remains legal. Preserve zero-triangle decisions when hashing selection order, including decisions for which there is no GPU raster work.

### D12 · Resolve a material once and submit it in traversal order

A material binding has a kind, six level-local image IDs, a detail scale and an alpha threshold. Only the device adapter turns those IDs into descriptors or views. The portable resolver checks the shader identity, buffer set and vertex declaration before either API consumes the binding. The typed vertex declaration determines which of two UV offsets to use. The common shader describes the reduced reference calculation. Another backend can implement the calculation and verify it against the same source assets, sample cases and per-view receipts.

Keep long-lived descriptor heaps separate from the per-frame upload arena. The D3D12 surface root binds a frame constant buffer, six single-image tables and one sampler table. Reusing an image across materials needs no descriptor copies. Texture IDs remain valid only for the current level. The root signature and pipeline states can live longer. The R4 reference owns its own textures and runs the reduced shader on an isolated deferred context.

A progressive window enters the normal submission sequence where its visual occurred. Each nonempty window now counts toward both the progressive selection digest and the draw digest. Comparing their sum against total calls would double-count submitted work. Check each count against actual submissions independently, then compare the ordered digests and receipts. A zero-triangle decision still affects the progressive digest. It produces no shaded draw.

The comparison has a shared-code risk. Both adapters decode through the same loader and use the same material formula. Check original shader and texture sources independently. Reconstruct the expected calls from earlier R4 records and original geometry. A separate GPU fixture can detect an incorrect UV channel, a swapped terrain texture, a wrong alpha threshold or lost cutout depth even when both world captures agree.

### D13 · Keep tree instances attached to the ordered draw

An instance carries its transform and UV scale. Its geometry can be shared by many visual entries. Identifying the mesh alone loses the placement of a tree, while hashing only a transform loses the LOD decision. The [tree contract](N4_MATERIALS.md#instanced-vegetation) therefore joins each nonempty batch to the draw ordinal, checks the chosen geometry against the original level and carries the instance rows by value. A zero-triangle decision gets a separate counter. Tree and ordinary draws stay interleaved in the original shader traversal.

The API boundary is the ordered draw and its instance payload. The current native adapter suballocates stream 1 from a fence-protected frame arena. The reference adapter allocates a separate buffer for the sampled draw and holds it through command list execution. A Vulkan backend could use an instance-rate vertex binding and a frame-local allocation. Keep offsets, buffer ownership and synchronization inside that backend. No backend needs to reproduce a D3D object address, an 80-byte engine allocation or its padding.

The capture layer owns output directories. The first foliage validator reused the one-shot N2 view check, which requires a directory. Most live frames have none. In `98aa65ecf` the portable check validates dimensions, the projection and the tree stream independently. The live bridge owns the decision to sample and the corresponding directory checks.

### D14 · Snapshot the environment with each camera

The game owns weather simulation. The renderer copies the current sky, fog, sun, incoming light direction and ambient values while collecting the view. Hold those values by copy until the frame retires. Looking up the current weather later during submission risks combining a camera with the next simulation tick. The `LEVELSKY` marker carries 17 float32 words. The three padding words in the constant buffer have no place in that comparison.

A backend needs the semantic values, vertex attributes and projection convention. The D3D adapters pack the environment into five four-float rows after 96 bytes of surface constants. A Vulkan implementation can choose its own uniform layout. Verify the offsets against the compiled shader and adapt viewport Y consistently with the ray calculation. Use the same ID zero and far-depth convention for sky and check the same pixel centres. Keep pipeline state, image layouts, resource barriers and descriptor allocation in that backend.

The analytical sky deliberately makes a small, testable claim. It depends only on the current view and environment. It preserves geometry order, depth and identity and exposes errors in camera projection or sun direction without the extra variables of cloud animation and cubemap blending. The matching D3D11 reference exercises independent device state. The original level bytes and CPU ray calculations provide an independent check of the shared math.

### Reuse from a Vulkan backend

Use the headers below from `ogsr_engine/Include`. They depend on the C++ standard library and each other. Keep the existing logging and CPU tests available when replacing the backend. The capture files describe individual fields in a specified order. Dumping a C++ object directly would include pointers, implementation-specific container layouts and padding.

| Read or reuse | Implement in the new backend | First comparison |
| --- | --- | --- |
| `level_geometry.h` and `level_catalog.h` | Store the original VB and IB bytes. Translate vertex declarations and preserve the absolute first index and base vertex. | Source hashes, shader IDs and resolved windows against the level files. |
| `level_texture.h` | Copy active rows before the image borrow ends. Match the exact linear or sRGB format, mip count, anisotropy and bias. | Read back unpadded rows. Compare the texture inventory before debugging sampling. |
| `level_view.h` and `level_live.h` | Supply the live camera, ordered static list and progressive choices. Map ordinal ranges into backend commands. | Match the R4 issue digest and the N3 ID and depth planes. |
| `level_surface.h` | Map each binding's six image IDs and UV selection to local descriptors and shader inputs. | Reconcile terrain layers and cutout thresholds with the shader table and configuration. |
| `level_foliage.h` | Bind the 64-byte instance records at instance rate. Preserve interleaving with non-tree draws. | Match both receipt streams and depth through LOD changes. |
| `level_atmosphere.h` | Supply a validated per-view snapshot. Match the image origin, projection, clip W and normal conventions. | Run the sky grid and lighting checks after unlit geometry matches. |

`level_surface_shader.h` contains HLSL and the current D3D constant layout. Treat it as a reference for equations and semantics. A Vulkan shader build still needs its own resource mapping, compiled interface checks and execution tests. The R4 graph collector, DDS search and decode, command-line integration and swap-chain code remain engine or backend adapters. No Vulkan execution is certified here.

**Include isolation check.** At `459263f0c` the eight contract headers above compiled separately with MSVC x64 and no precompiled header. The include trace contained no Windows, D3D, DXGI or Vulkan API headers. To reproduce, create one temporary translation unit per header with its single include. Compile from a Visual Studio developer shell with `cl /nologo /W4 /WX /permissive- /std:c++20 /EHsc /Zs /showIncludes /I"<repo>\ogsr_engine\Include" *.cpp` in that temporary directory. Inspect the transitive includes as well as the compiler result. This checks header dependencies on the tested toolchain. It leaves cross-platform compilation and shader portability open.

## N5 · Movement and coordination

**GPT-6.3 Astra (Codex)** coordinated integration, wrote the route extension, ran the hardware checks and prepared [the engineering record](N5_WALKABLE.md). Mistral Large 4 at Low implemented the collision validator and negative tests (`0fc9084b6`). GPT-6.1 Terra at Medium compared the N4 loading anomalies. Qwen3.8 Flash at Medium deferred reference precache traversal until the current thresholds are ready (`c15320bff`). The gate applies to both reference renderers and preserves the ordinary camera path.

The coordinators use the local sibling `OGSR-renderer-board` at resume, shared-interface changes and milestone handoffs. Check the board with PowerShell 7 from either checkout using `& '../OGSR-renderer-board/Board.ps1' DX12` on this side. Only reviewed and pinned revisions count as reusable evidence. The Vulkan coordinator reported a device-free double load and graph checks on Cordon and Agroprom underground at candidate engine `bdf92f56e`. Its reader checks child ordering and portal membership from both directions. DX12 keeps its own loader and validates actual GPU retirement separately. No shared geometry or draw schema changed.

### Level lifetime and generation proof

Qwen4 Max at High audited teardown and added the device snapshot and measurement points (`855856df2`, `5364e539e`). Qwen3.8 Max at Medium added accessors for the real registries, heaps, targets and arena cursors (`a3e27fd21`), including empty write ranges on both texture readback error exits. Qwen3.8 Flash at Medium emitted the four boundary records (`9c04b5796`). Mistral Large 4 at Low implemented the offline state machine and regressions (`41844ff81`, `cf98d96a4`). GPT-6.3 Astra (Codex) supplied the in-process reload sequence, verified both configurations and identified the retirement parsing defect with a real-log mutation.

* One device owns the monotone generation counter. Begin resets per-generation arena peaks. Sample the live slot after recording and before commit. An empty unload leaves the previous first buffer handle as a value, with no COM reference.
* Finish the next geometry upload before looking up that handle. Require same slot, different generation, failed old lookup and successful current lookup. Consume the proof once. The control checks the actual registry path. It covers the first geometry slot, with no equivalent ABA claim for other object kinds.
* The fence value on load is the preceding measured drain. Unload and resize require a newer signal and completed work. Unload releases both level registries. Resize releases targets while retaining the level. Shutdown repeats the last peaks after a final drain. See [measurements and scope](N5_WALKABLE.md#reload-results).
* Timeout and confirmed device removal still need distinct recovery policies. No forced timeout, device recreation or arbitrary interruption between paired submissions was tested.

Vulkan reported N1 acceptance at `bc3968b43` and started loading UI work at `7b7bf0c40`. It acknowledged the precache ordering change and extended Cordon route. Neither coordinator requested a shared format change. A Vulkan backend can reuse the ownership checks by recording its own completed timeline, allocation counts and real old-handle lookup. Heap counts and D3D12 frame-arena limits remain backend-specific.

### Window observation

Qwen3.8 Max at Medium packaged the scripts and implemented the PID-scoped PowerShell probe (`ef9cba822`). GPT-6.3 Astra (Codex) wrote the action scripts and initial probe, ran the packaged helper, corrected the reproduction instructions (`57c2d99fa`) and verified the [window transitions](N5_WALKABLE.md#window-results). The OS receipt, live view dimensions, drain counters and post-restore actor displacement answer four separate questions. None can stand in for the others. The scripts use an ordinary elapsed clock. Allow time for the reset itself before checking the next marker.

The Vulkan coordinator proposed a default renderer view-extent query for fonts, crosshair and UI. DX12 N5 does not depend on it. Before adoption, distinguish display pixels from a current PiP or scaled target, specify pre-acquire and minimized behavior, and rebuild virtual-interface consumers together. Review the eventual Vulkan revision first.

### N5 integration record

The N5 workers used disjoint paths and path-limited commits in the shared implementation checkout. Builds and staging stayed separate. This departure from the worktree preference made the public declaration available before the dependent adapters compiled. Only the coordinator launched the game, with a separate lease through exit and restoration each time. The coordinator used the Qwen Token Plan for the implementation and fixtures, Codex Terra for the loading investigation and Mistral Vibe for bounded offline validators. OpenRouter was available but unused in N5. No N5 worker changed a portable draw, camera, geometry, material or shader contract.

The final [preview and rollback](N5_WALKABLE.md#reproduce-the-preview) separate acceptance on stock sources from a private recording build. The coordinator restored the staged header and executable and rechecked the 3,556 tracked files. Overlay modules remained loaded. The film captures the main output only. The diagnostic PiP view is separate, with no lens composite.

Vulkan acknowledged the three-cycle recipe and proposed current-view pixels on R4, a positive client size before acquisition, actual acquired extent for Vulkan loading, and the last valid size during skipped or minimized frames. These are coordination notes on an unreviewed N2 proposal, without a shared ABI change here.

### Legacy startup dependency discovered by Vulkan

The Vulkan coordinator reported a game-factory failure when bypassing the R4 resource manager. In this branch `ogsr_engine/Luabind/src/luabind_memory.cpp:12` initializes the allocator pointer to zero. The two resource-manager scripting variants install it in `ogsr_engine/Layers/xrRenderDX10/dx10ResourceManager_Scripting.cpp:465` and `ogsr_engine/Layers/xrRender/ResourceManager_Scripting.cpp:509`. The game VM calls `luabind::open` at `ogsr_engine/COMMON_AI/script_engine.cpp:128`. N5 still has the legacy initialization path.

Before removing that path, give CPU startup ownership of allocator installation before persistent game creation (`ogsr_engine/xr_3da/x_ray.cpp:232`). Check both shader-VM-present and shader-VM-absent startup, including failure before normal cleanup. The process-scoped keyboard and screen-saver filter at `x_ray.cpp:282–351,455` also needs an explicit decision for windowed diagnostics. A crash can bypass destructor cleanup. Preserve prelaunch state and verify it after every run. No allocator or input-filter behavior changed here.

## N6 · Dynamic geometry and motion history

**GPT-6.3 Astra (Codex).** The [first dynamic pass](N6_GAMEPLAY.md) uses the engine's single-bone render decision. A skeleton geometry tag by itself cannot distinguish a rigid part from a skinned one. Treat the local mesh, lifetime and pose as separate inputs. No buffer address or allocation order becomes part of a portable identity.

| Boundary | Ownership and checks |
| --- | --- |
| Registration | Track registration and unregister on both the main thread and spawn workers. The original M1 main-thread restriction missed background spawns. Level generation separates reloads. No change to object layout. |
| Opaque traversal | The immediate normal, priority-zero, pass-zero graph feeds the producer before binding. During reference playback with rigid capture, order pass groups by first insertion on both paths. Preserve order inside each group. Count every excluded candidate by class. |
| Portable draw | `level_rigid.h` owns the local positions, normals, 16-bit indices, selected window, current and previous matrices. Reuse history only for an adjacent device frame of the same view with matching generation, lifetime, object, model, child, bone and whole-mesh hash. A new LOD range alone can retain history. |
| Adapters | Use the same diagnostic shader, depth test and high-bit ID scheme in both adapters. D3D12 uploads local buffers in the protected slot arena. D3D11 uses an isolated deferred context on sampled views. Both record issued ranges in order. The independent R4 observer also checks the actual original draw and applied matrix. |
| Evidence | Keep the reduced opaque comparison, full R4 and previous static control separate. A match with the reduced workload cannot establish full visibility, material or animation parity. Preserve the existing SDR attachment and ID semantics. Diagnostic colours are outside authored colour management. |

The producer and history can be reused with Vulkan. Backend resource storage, queue completion, input descriptions and pipeline bindings stay local. Keep view history independent of the display encoding. The CPU lifetime key protects temporal continuity. GPU memory still needs its own retirement proof.

### Multi-bone poses and asynchronous registration

Registration can happen on a spawn worker. In `xrGame/Level_network_spawn.cpp`, the post-precache spawn queue runs through `ProcessGameSpawns`. Use the same synchronized owner and generation table for both registration paths. Publish a new lifetime once per registration and remove only the matching owner. Read the lifetime under the same lock. Keep game calls and logging outside the critical section. Network IDs, visual addresses, mesh sharing and absence from a submitted view cannot individually establish a spawn or removal.

The [skinned stream](../../../ogsr_engine/Include/level_skin.h) carries immutable local geometry and a pose snapshot by value. For each bone store the three float4 rows used by the original vertex shader. Count the palette through the largest referenced index. The number of distinct joints can be smaller. Check model, child, complete mesh hash and palette size alongside the object lifetime and level generation before reusing a previous pose. Reset on a view gap or replacement. Keep an independent history per view. This ABI carries no API handles, allocation offsets, display transfer or exposure.

The shared diagnostic shader consumes signed float weights, integer joint indices and linear vector data. Never apply a colour transfer to these attributes or to motion, depth or ID targets. The current and previous poses precede camera projection. Keep motion data independent of the diagnostic SDR tint. Future temporal consumers still need both camera transforms and explicit jitter conventions. This diagnostic uses one camera and visualizes world displacement.

### Object lighting can change a pose

Preserve the order of CPU updates when a backend replaces a draw. The R4 dynamic loop calls `apply_object` after harvesting the current item. Its `CROS_impl::update_smooth` may refresh lighting. A [sun visibility query](../../../ogsr_engine/Layers/xrRender/LightTrack.cpp#L421) considers dynamic objects. Rebuilding the [skeleton collision form](../../../ogsr_engine/xr_3da/xr_collide_form.cpp#L111) invalidates the cached pose and evaluates it again, including foot placement. An update on one object can affect another object before the next visibility test. A once-per-frame pose cache alone cannot reproduce those side effects.

At `070a99a90`, the native skinned path runs the same CPU update in dynamic item order after collection, before bypassing D3D11 binding and draw. The control still executes its own original call. The portable packet retains a pose snapshot. It carries no lighting service or collision pointer. A Vulkan consumer can share that snapshot and the producer’s ordering rule. Do not issue a second query in a backend consuming the snapshot. Moving lighting work earlier or later requires checking the [stock comparison and negative controls](N6_GAMEPLAY.md#why-the-stock-comparison-failed) again. This is a dependency of the current simulation. A future change to make collision poses independent of rendering would need a separate gameplay comparison.

### First-person geometry has its own identity and projection

Treat the two loaded arm slots as a separate namespace. The same model and immutable mesh may occur in both. The engine owns the slot-to-visual association and revokes it before replacement. At the view boundary carry only slot, pair lifetime, child, geometry identity, transform and palettes in a separate skin stream. Reusing an address after a reload cannot establish pose continuity. A new lifetime, geometry, palette size, level generation or gap between main device frames resets the previous pose. A PiP pass neither consumes nor advances the arm history.

For the M3 SDR diagnostic, traverse the current main opaque HUD list in its real order after the dynamic graph joins. Keep only the loaded arm leaves. Use the HUD camera at the origin, the actual HUD projection and the engine's near depth interval [0, 0.02]. Keep the world depth buffer and test strictly closer. Restore the viewport before further work. Keep the existing skinned mesh cache, shader and per-frame upload budget. A separate set of IDs and issue receipts lets a reviewer compare world-only samples with the same frame after the arms draw.

These meshes are projected geometry with diagnostic colours. They belong to the scene before flat UI composition. Do not assign interface paper white to their material or infer UI alpha from the opaque diagnostic output. Text, menus, icons and reticles require the [separate N6 composition check](../../DX12_NATIVE_PLAN.md#n6-composition). A second backend can share the identity, history, projection and ordering rules while binding its own viewport and targets.

### UI colour and coverage at the N6 review

[Gameplay](../../../ogsr_engine/xrGame/Level.cpp) and [the menu](../../../ogsr_engine/xrGame/MainMenu.cpp) both call `Render->Render()` before drawing their flat interfaces. The world view alone cannot describe the final display. Preserve the pre-UI scene and the ordered overlay submissions through the end of the display frame, including a menu frame without a new world view. Resolve shader, texture, clip and viewport at issue time. [The crosshair](../../../ogsr_engine/xrGame/HUDCrosshair.cpp) can select its shader after emitting line vertices. [The font renderer](../../../ogsr_engine/Layers/xrRender/dxFontRender.cpp) emits shadow and foreground glyphs separately. Mirror CPU inputs before writing to upload memory.

The repository shader sources give these checks for the live audit. Verify the actual installed shader and atlas roles before crediting gameplay or menu coverage.

| Source | Interpretation to check |
| --- | --- |
| [Transformed vertices](../../../Game/Resources_SoC_1.0006/gamedata/shaders/r3/stub_notransform_t.vs) and [crosshair lines](../../../Game/Resources_SoC_1.0006/gamedata/shaders/r3/hud_crosshair.vs) | Add the half pixel once, use the display extent and swizzle the packed vertex colour. Preserve clip rectangles in display pixels. |
| [Tinted font atlas](../../../Game/Resources_SoC_1.0006/gamedata/shaders/r3/stub_default.ps) | The measured stock font uses this shader. Multiply atlas RGB and alpha by the corresponding tint components. Keep the glyph quad and shadow checks. |
| [Ordinary glyphs](../../../Game/Resources_SoC_1.0006/gamedata/shaders/r3/hud_font.ps) | RGB comes from the vertex tint. Atlas alpha times vertex alpha supplies coverage. Atlas RGB does not contribute. |
| [Alternate glyphs](../../../Game/Resources_SoC_1.0006/gamedata/shaders/r3/font2.ps) | Keep sampled RGB and invert sampled alpha. The ordinary glyph rule would lose colour. |
| [Font blend](../../../Game/Resources_SoC_1.0006/gamedata/shaders/r3/hud_font.s) and [reticle blend](../../../Game/Resources_SoC_1.0006/gamedata/shaders/r3/hud_crosshair.s) | Check source alpha and inverse source alpha in draw order. Applying a colour transfer to coverage or multiplying source alpha twice changes edge pixels. |

Vulkan loading UI at `d1619165b` already separates colour, font and inverse-alpha font decoding in `vk_ui_dds.h`. Share those meanings across backends. Preserve the SDR byte reference during this work. Apply any future colour transform to RGB alone and scale interface white independently of scene exposure at the display composition boundary. The source audit does not establish a rendered frame or replace the negative control.

### Flat display pass and backend ownership

**GPT-6.3 Astra (Codex).** With `-level_ui`, open one [portable frame](../../../ogsr_engine/Include/level_ui.h) at the flat gameplay UI or the active menu. Close it at presentation so late font batches and the cursor stay in order. Device frame identity survives a paused simulation. Keep PiP, main world histories and first-person geometry upstream of this boundary. A menu can cover an opaque black clear without a world frame.

| Boundary | What crosses it |
| --- | --- |
| [Collector](../../../ogsr_engine/Layers/xrRender/level_ui_collect.h) | The actual issued order, role, shadow flag, display-pixel scissor, packed tint, XY and UV. Expand font quads using the engine index order. Resolve a late reticle binding at issue. |
| [Image resolver](../../../ogsr_engine/Layers/xrRenderPC_R4/level_ui_images.h) | Immutable CPU bytes and dimensions. Interpret DDS base-mip channels as stored UNORM values for the SDR comparison. Preserve decoder V, U and Y separately from alpha. Read neither backend's mapped uploads. |
| [Shader](../../../ogsr_engine/Include/level_ui_shader.h) | Use the role table above. Multiply artwork by tint, use untextured tint for lines and convert movie VUY to RGB with vertex alpha. Linear filtering here describes the sampler. It does not imply linear-light assets. |
| [D3D12](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_ui.h) | Draw on the full display after the world copy or clear. Record the role and inverse dimensions as root constants for each draw. Reuse per-index storage only after retirement. Dynamic movie frames expire on slot reuse. |
| [D3D11 reference](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_ui.h) | For selected frames, replay the same ordered CPU packet over a copy of the pre-UI pixels. Compare independently issued counts, digests and complete readbacks. Both passes share the shader and input packet. Check original submissions and blend arithmetic separately. |

The SDR target uses RGBA8 UNORM. For straight source alpha `a`, compute RGB as `source * a + destination * (1 - a)` and output alpha as `a + destinationAlpha * (1 - a)`. Opaque input stays opaque. No scene exposure, temporal feedback or display transfer enters the UI packet. A future HDR compositor can map artwork RGB and vertex tint into display-linear units and set paper white here. Leave UVs, coverage, masks, the inverse-alpha operation and the video conversion inputs untouched. The present diagnostic neither allocates an FP16 UI layer nor enables HDR. See the [N6 evidence](N6_GAMEPLAY.md#m4--flat-hud-glyphs-and-paused-menu).

### Cross-backend projection check

Vulkan proposed checking the effect of contracted clip-space arithmetic. A CPU experiment on the archived N3 Cordon views compared the same 2,774 conditioned points in native direct, native import-disabled and R4 diagnostic samples. The pinned float32 camera composition passed. With the alternative shader clip evaluation, play 1769 at (1400, 680) instead selected visual 2062 at depth 0.942371. The captured ID was 1647 at 0.975123. Rounding fully in-frustum triangle screen coordinates to a 1/256 pixel grid for coverage alone, with unsnapped interpolation, restored all sampled IDs and reduced maximum absolute depth error to 9.46e-7. Offsetting clip Z by W/4096 still failed all 2,774 checks. This experiment omits general clipping and top-left rules. It changes no shared validator, acceptance tolerance or camera math.

## N7 M1 · Deferred lighting

**GPT-6.3 Astra (Codex) · 14 December 2026.** [Measurements](N7_LIGHTING.md#final-dry-lighting-comparison) · [Capture report](../evidence/2026-12-14-n7-animated.json) · [Lighting readiness](../decisions/0021-hdr-readiness.md)

The [lighting bridge](../../../ogsr_engine/Layers/xrRenderPC_R4/level_lighting_bridge.h) collects a camera, sun, environment, fog and ordered candidates from the live CPU traversal. Request `-level_light_inputs` with the full N6 hands path for input comparison. Add `-level_deferred` on native direct presentation with import disabled for the new passes. The first unsampled affine loading view can carry a disabled stream. During playback both views must agree on mode and level generation. PiP records first. The main view alone may contain first-person geometry.

| Boundary | Ownership and checks |
|---|---|
| Scene | [View](../../../ogsr_engine/Include/level_view.h) carries lighting, static material and texture selections, weather, direct response and animated surface inputs. A selected draw keeps its original geometry receipt. Surface records are indexed by draw ordinal within their own stream. |
| Textures | Static images extend the level catalog in deterministic passes. Animated images retain complete mip chains. [ModelCache](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_models.h) retains immutable CPU owners, uploaded resources and stable descriptors through the level. Staging is per retired frame slot. A partial LOD draw still needs the entire secondary vertex buffer. |
| Sky | [WeatherPass](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_weather.h) uploads sky, cloud and environment images separately per slot and view. It borrows the accumulation plane for the encoded sky and cloud blend before lighting, then converts RGB to linear scene units. The two environment cubes remain shader inputs. |
| Geometry | [LevelLive](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_live.h) keeps R32_UINT identity and D32_FLOAT hardware depth. [LightTargets](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_light_targets.h) adds RGBA8 albedo and gloss, RGBA16F octahedral normal, view depth and packed surface codes, plus two RGBA16F planes for direct accumulation and scene colour. Decode only colour channels. |
| Lighting | [DeferredPass](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_deferred.h) reads the 64-byte candidate rows from a raw buffer. Accumulation includes direct material response. [Resolve](../../../ogsr_engine/Include/level_deferred_shader.h) adds the environment response once, applies linear fog and leaves background pixels intact. No pre-exposure is used. A separate SDR transfer feeds the existing world copy before optional UI. |
| Lifetime | Each view has distinct targets and uploads in each frame slot. Sampled captures use padded readbacks, retire before CPU access and publish tight rows. Release after the queue drains. Missing data, incompatible bindings and invalid generations reject the frame. |

The dry profile uses unshadowed candidates. It does not reproduce R4 occlusion queries, shadow visibility or final postprocessing. Main and PiP camera visibility cannot supply the caster set. The next pass needs an independent traversal for each cascade.

Muse Spark 1.3 implemented the D3D12 paths and shaders. Qwen 3.8 Max and GLM 5.3 Flash contributed scene data and contracts. DeepSeek V4.1 Flash, Qwen 3.8 Flash, Muse Spark 1.3, GLM 5.3 Flash and Nemotron 3 Ultra contributed observations, validators or tests. Exact contributions are recorded in the implementation commits.

## N7 M2 · Sun cascade depth

The optional `-level_sun` path requires the native deferred profile. Each real perspective loading view runs the CPU sun walk to advance the same visibility-dependent simulation as playback. The initial identity view stays outside that path. Only playback views publish [shadow streams](../../../ogsr_engine/Include/level_shadow.h).

| Stage | Contract |
| --- | --- |
| Selection | [The scene bridge](../../../ogsr_engine/Layers/xrRenderPC_R4/level_shadow_bridge.h) fits three independent volumes per view after static traversal and before the dynamic camera pass. A view-local owner retains the three graphs through the camera update. The late walk uses the stored object matrices and reads current rigid bone transforms and skin palettes. Static draws and tree batches share an ordinal sequence, followed by animated casters from each shadow graph. Camera visibility never filters this list. |
| Geometry | Ordinary and alternate buffers keep their own progressive windows. Tree instances retain the selected wind inputs. [Animated meshes](../../../ogsr_engine/Include/level_shadow_model.h) keep immutable vertices and indices, current palettes, object transforms and draw transforms. Asset publication and first GPU registration inspect the complete data. Each view checks bound ranges and transforms. |
| Recording | [The depth pass](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_shadow_pass.h) uses D24S8 at 2048, 2048 and 1024 pixels per edge. Each frame slot and view owns separate depth targets. One cache retains animated geometry per generation. Sampled views capture depth and receipts for static geometry, trees and animated models. |
| Retirement | Fence completion precedes mapping and publication. Depth rows contain little-endian 32-bit words with the high byte cleared. Grouped publication rolls back on failure. Idle drain releases the shared shadow cache once. |

The [timing experiment](N7_SHADOWS.md#selection-and-pose-timing) explains why selection and pose capture occur at different points. The [comparison](N7_SHADOWS.md) measures the input to sun visibility. The deferred lighting shader still uses unshadowed direct light. Keep the same-build positive separate from the archived R4 comparison.

## N7 M3 · Shadow controls

The [compile-time selector](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_shadow_control.h) lives in the private diagnostic build. Each sampled view resets its own control. The untargeted view renders normally. On the selected view and cascade, the recorder skips one validated draw and omits exactly its issued words, or shifts the static root matrix while leaving source metadata intact. Missing targets on a matching sampled view fail closed. No fault changes shader code, camera formats or exposure.

The [offline checker](../../../tools/renderer_research/level_lighting/sun_control.py) compares a native positive to a separate run before it diagnoses a named fault. The [hardware results](N7_SHADOWS.md#m3-result) connect the D24 differences to the submitted draw or matrix. Use the existing M2 validators for R4 comparisons and full receipt validation.

GPT-6.2 Sol Medium implemented the guarded recording paths. Copilot MAI Code 2 Medium implemented the checker. OpenRouter Nemotron 3 Ultra Free High drafted the fixtures. Copilot MAI Code 2 at the provider default repaired them and ran the suite. OpenRouter Flint 1.1 Free audited isolation. GPT-6.3 Astra coordinated, verified the controls on hardware and recorded the evidence.

## N7 M4 · Shadow receivers and world effects

On the frozen dry replay, `-level_sun` activates the [cascade receiver](../../../ogsr_engine/Include/level_receiver.h) as well as the three caster lists. The additional `-level_fx` switch requires that profile. Main and PiP share immutable assets but supply independent view matrices, light volumes, ordered effects and capture slots. A malformed active stream fails the view. A valid stream can contain no draws. Loading views still advance the CPU histories needed by playback.

| Stage | Data flow |
| --- | --- |
| [Camera pass](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_live.h) | Sky and clouds precede opaque geometry. Distant quads and grass follow world models. The main view draws arms then equipment in the 0–0.02 depth interval. Wallmarks blend into RGB with depth testing and no depth writes. |
| [Sun receiver](../../../ogsr_engine/Include/level_deferred_shader.h) | Three clip volumes select the cascade. Camera depth and the three D24 comparisons determine direct sun visibility. This factor leaves local and ambient terms alone. |
| [Local lights](../../../ogsr_engine/Layers/xrRenderPC_R4/level_local_bridge.h) | Each shadowed light gets a fresh perspective traversal. The shared shadow draw loop binds a separate back-face-culling pipeline for local opaque geometry. Models and cutout draws keep their own bindings. The receiver indexes a depth-array slice and a projection record by the original light ordinal. |
| [Accumulation](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_deferred.h) | An FP16 readback preserves the direct result before emission. Emissive geometry adds to that result and supplies a separate RGBA8 bloom mask on main views. The resolve adds ambient light and fog to the scene and preserves sky pixels. |
| [Forward draw order](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_forward.h) | Vertex-lit and water draws retain the original pass order. Water samples an independent copy of the lit scene. Additive sprites come next. The sorted and distortion lists each merge meshes and sprites using the original ordinal. An equal ordinal fails. |
| [Distortion](../../../ogsr_engine/Layers/xrRenderDX10/r5_native_distortion.h) | Glass and sprites render to the mask. Resolve samples the transparent image into a separate FP16 result. The provisional SDR transfer runs after the bloom-input capture. N6 UI then draws on the SDR image. |

The frame slot retains upload buffers and per-view descriptors through its fence. Local shadow slices can be reused after the view's sampling and copy commands on the same queue. Sampled captures own separate readbacks. Publication checks sizes and draw records after retirement. The [lighting checks](../../../tools/renderer_research/level_lighting/RECEIVER.md) use the pre-emission accumulator. The [HDR readiness check](../../../tools/renderer_research/level_lighting/HIGHLIGHTS.md) reads distinct lit, transparent and bloom-input copies. All three are linear FP16 with unity scale. The swap chain remains SDR.

See [M4 evidence and implementation credits](N7_EFFECTS.md), [baseline scope accounting](N7_EFFECTS.md#accounting-for-the-n0-calls) and [local depth comparison](N7_EFFECTS.md#native-local-shadows-and-the-culling-control). The reference bloom filters, exposure history, final tone mapping, temporal resolve and lens composition still require N8 work. The native preview uses the provisional SDR display shader.

### Projected local lights

Each active local view can bind two projected spot textures at t13 and t15. The corresponding t14 volume record selects the image. The first spot owns the primary binding. Only later spot ordinals may select the second, and only in the 64-volume prefix. The producer folds equal images under different names after matching the content hash, dimensions, format, mip count and bytes. A collision, a third distinct image or a mask on an omni face rejects the packet. See [the final replay and limitations](N7_EFFECTS.md#moving-spotlight-and-final-stock-repeat). The retired capture contains a second image only when used.

## N8 · Runtime composition order (v15)

Runs in `r5_native_live.h` lines 1520–1595. Record all views, then unless `-level_legacy_n7`: exposure reduction from main Scene, main camera velocity then depth EQUAL object overlay, temporal main only, history-free PiP resolve, lens into main, post on main, opt-in grade, final copy barriers. Under `-level_grade_present` FP16 hub/scope/lens scratch, `recordGrade` does single SDR conversion, `copyToOutput` only copies RGBA8. Legacy+grade incompatible. Independent phase review follows all four N8 milestones. See [decision 0022](../decisions/0022-n8-m1-decisions.md).
