# Vulkan decisions

**Author — GPT-6.3 Astra (Codex, medium)** · 12 December 2026

Each entry records the choice, alternatives, cost and evidence that could change it. Preserve superseded entries and link their replacement. The [architecture](ARCHITECTURE.md) distinguishes running code from proposals.

## VK-001 · Share the DX12 evidence chain · accepted, Phase 0

Start at 712683f1d and reuse the fixture, replay decoder, validation, timing and selection tools. A separate capture format would create another interpretation of draw identity and double the work of maintaining corrupt-record cases. Sharing a decoder can also propagate its bugs to both backends. Retain the independent pixel oracle, corrupt inputs and detached D3D11 control. Import later frozen work by tested revision after auditing its dependencies. [CPU evidence](CPU_TESTS.md) and [coverage](COVERAGE.md).

## VK-002 · Isolate local and published state · accepted, Phase 0

Use a physical D: game copy and private build outputs. Cross-volume copies cost about 20.46 GiB for game files and require explicit content reconciliation. Three loose shaders differed on the first attempt. The [control hashes](../../VULKAN_CHECKPOINT.md#private-stationary-control) caught this before a launch. Repeat after any staging change. All GPU, game and focus work shares the machine-wide lock through cleanup.

The standalone Pages site publishes only generated Vulkan HTML. A deployment from either branch can replace the whole shared site. Move to a shared path only when both deployment paths preserve both dashboards and both revisions can be verified. Keep the existing public URLs usable during any transition.

## VK-003 · Native Vulkan first · accepted for standalone, revisit before 4B

Use Vulkan 1.3 dynamic rendering and a single graphics queue. This exposes layout, synchronization and binding errors directly and keeps comparison with reference11 tractable. It leaves allocation, pipeline caching, retirement and presentation to the project. Compare maintaining these pieces against NVRHI or selected reusable helpers before engine integration. Require equivalent replay and error reporting from any replacement. [First GPU runs](STANDALONE.md).

## VK-004 · Freeze the stationary family · accepted for 1A only

Use priority-zero non-instanced static normal indexed opaque submissions. Seven launches contained 875–878 eligible opaque calls each and 515–519 unique shadow-only leaves. A camera-visible-only candidate list loses real work. Preserve fallback order and independent caster selection. Use the hashed single draw as the first reproduction target, then expand coverage. Reopen representativeness after moving, PiP-off and alternate sun controls. [Ledger](../../VULKAN_CHECKPOINT.md#stationary-workload) and [noise](TIMING.md).

## VK-005 · Capture shader provenance at creation and cache lookup · proposed for Phase 2

DXBC identifies bytes but cannot uniquely recover source files, defines and compiler inputs. A filename-only lookup can silently select a different permutation. Persist the [manifest](CONTRACT.md) for misses and hits, verify transitive include hashes and compare reflected layouts per stage. This adds capture complexity and storage. Reject a missing or conflicting association and measure observer cost separately. Revisit the key design if legitimate aliases collide.

## VK-006 · Keep correctness and speed experiments separate · accepted through Phase 4

The initial fixture at 7abfda0f9 waits per pass and uses broad barriers. Keep it as a diagnostic control while testing multiple submissions in flight separately. Compare the same work with direct draws before changing visibility, indirect submission or material indexing. An optimization that changes visible work must pass selection, history and attachment checks again. Retain a correct direct path for 4B even if the indirect result is negative. [Decision thresholds](../../VULKAN_RESEARCH_PLAN.md#test-discipline-and-decision-thresholds).

## VK-007 · Retire batches at observed fences · Phase 1B

Use six distinct submission slots, shared images and one queue. This makes outstanding host ownership deterministic even when a driver completes the first pass before the CPU queues the sixth. Reject deliberate early writes before making an invalid Vulkan call. The test can establish that the allocator refuses an unsafe request. It cannot establish that the driver or validation layer would detect a host overwrite. Keep explicit synchronization validation enabled for the legal commands. Revisit batch draining for real replay and latency measurements.

## VK-008 · Preserve the original fixture and add a separate orientation control

A centered rectangle matches after vertical reflection. Translate the probe by +0.25 in world Y, then rotate the 64 readback rows down by eight before the existing oracle runs. All rows remain observable and covered geometry stays away from the wrap. A flipped viewport now moves coverage to the opposite side. Never export normalized probe data as the direct D3D11 comparison.

## VK-009 · Observe submitted work · accepted after review

At 59f1942cd the history record advances on successful submission. Waiting for frame completion here would serialize the two-frame test. The next frame checks prior identity, view matrix and world transforms against the previous submitted source for that view. No GPU temporal images are sampled. Record passes in queue order and read each slot once. On a shared binding, transfer descriptor and backing ownership to the highest reader ticket. One queue and ordered fences make this sufficient. Multiple queues would require explicit dependency tracking.

## VK-010 · Separate historical replay from shader attribution

Use the published FROZEN11 v1 archive and original detached reader without changing its layout. Keep the two VS aliases as a mandatory regression. Track engine wrapper selection before the hardware pointer equality shortcut, then check the selected creation record against the captured stage and draw. A legacy cache CRC alone cannot establish compiler identity. Use a fresh private cache and prove a miss and a subsequent hit against recorded inputs. See the [audit](PROVENANCE_AUDIT.md) for reset, direct binding and stale-cache cases. VK-011 records the subsequent instrumented result.

## VK-011 · Pin the shader pair and keep two reference images · accepted at 8c79f88a7

Adopt [the paired manifest](OPAQUE.md) for the stationary ordinal-zero draw. Require direct source and include verification, both cache modes, independent FXC recompile, reflected bindings and the committed manifest. A new candidate requires review. The captured wrapper resolves the same-bytecode VS ambiguity in these two launches. Preserve the earlier archive independently. Equal play frame and shader hashes did not imply equal previous velocity or final G-buffer values. Each replay must consume its own initial data and compare against its own outputs.

## VK-012 · Preserve the original sampler and distinguish diagnostic shaders

Keep the DXC baseline and explicit fused variant separate. Pin both SPIR-V hashes and retain the same PS. Require exact stencil, depth and initial-state controls. The linear experiment derives its own D3D11 reference and never overwrites an input. [The results](OPAQUE_REPLAY.md) justify investigating anisotropy and derivative precision. They do not justify reducing quality or widening the original gate. No production shader rewrite is approved.

## VK-013 · Keep a pinned arithmetic variant for detached replay

Use the [explicit reciprocal and fused subtraction](MOTION_PROBE.md) with the fused VS as the new diagnostic baseline. Require exact RT2 on these inputs. The PS substitution is hash-specific and never modifies a game shader. Preserve the original sampler and report both remaining target failures. Recheck the arithmetic on moving captures before considering a general lowering rule.

## VK-014 · Restrict terrain translation to the measured device

For 3.1 accept the [pinned terrain translation](TERRAIN.md) on the recorded RTX 3090 driver. Require the original fixed-state path, unchanged captures, matching shader digests, exact readbacks and skip controls. The 16× sampler keeps its captured bias. The shader adds an empirically measured −0.25 at implicit s1 sites. Retain the uncorrected translation and sampler experiments. Revalidate on any new permutation, workload, hardware or driver. Never apply the offset globally.

## VK-015 · Require a live producer for the linked lens

Keep the [linked PiP reference](LINKED.md) separate from the terrain gate. Require a producer-to-sampled-image transition and use that output for the lens. Verify a poisoned producer affects the lens. Retain the strict game comparison alongside detached results because detached D3D11 itself differs on a small number of lens pixels. Do not silently adopt the DX12 diagnostic bounds for Vulkan.

## VK-016 · Preserve deferred shadow issue order

[Record staging copies](SUN.md) around the original indexed draw. Map only after submission on the immediate context. Moving the cascade onto the immediate graph would change the path being measured. Preserve per-view image identity before map reuse. Restrict vertex-only replay to the pinned resource-free constant-colour PS and unbound colour outputs. Reject a shader or state change until separately validated.

## VK-017 · Overnight execution through Phase 5

13 December 2026 · GPT-6.3 Astra (Codex, medium)

The user authorized autonomous research through the end of Phase 5. Keep the existing evidence requirements and the mandatory runnable-build attempt. The subsequent clarification requires a checkpoint, commit, push and verified tracker update at every milestone. Continue without waiting for input. Use the named outside reviewers at each major phase boundary. Record decisions here as they arise. Escalate only material questions that cannot be resolved safely. Continue to separate game and GPU work under the shared lock. Builds and offline work stay outside it.

Use up to three Claude workers for independent tasks while capacity permits. Use the existing 25% session reserve as the switch point for implementation workers, and switch earlier if a task is likely to exhaust that margin or the weekly balance. Use Codex for overflow under the user's authorization. Recheck actual capacity before assigning work and reserve an independent outside model for reviews. Preserve negative results and mark unsupported claims open. The production decision remains evidence-driven even if the implementation encounters a blocker.

## VK-018 · Match the Vulkan adapter by LUID

GPT-6.3 Astra found repeated DXGI adapter descriptions during the first stress run. Require a valid Vulkan LUID, sample one matching DXGI adapter and fail if its usage cannot be read. Keep the aggregate run only as a control. Compare the same DX12 archive for correctness. Different draw sequences preclude a timing ranking.

## VK-019 · Preserve strict failures at the Phase 3 boundary

Carry the verified terrain and depth paths into further experiments. Keep lens and lighting results failed even where only one binary16 step differs. Reopening requires reproducible arithmetic or an independently justified comparison policy frozen before a new holdout. The private moving replay exposes shared prior projection and cannot certify independent history. Proceed with orthogonal capacity and integration work under these limitations.

## VK-020 · Use the pinned l01_escape scene and keep R4 visible during a twin

The [scene inventory](SCENE.md) identifies D3D11 ownership in startup, resource loading, UI and presentation. Replacing only the swapchain would leave the render graph unchanged. Choose the smallest pinned scoped scene as the integration target. Exercise a synchronous Vulkan terrain comparison inside the real engine process first. Keep R4 as the visible renderer until a complete native graph exists. Reserve renderer_r5_vk for the actual renderer. The twin and the standalone presentation test cannot claim that name.

## VK-021 · Keep direct as the default

The matched L064 box pass favored direct execution at the original population. Doubling a repeated command list is different from increasing unique candidates. Subdivision exposed a binary32 disagreement and poor scaling in the group scan. Keep both controls and the failure. Revisit counted execution after a hierarchical prefix sum, matched dynamic CPU work, realistic material buckets and independent scene-level images.

## VK-022 · Scope the capacity comparison

Only the shared CPU box list supports a matched image comparison. Replacing the planned wider controls with that list leaves scene quality and other API costs unknown. Keep direct for simplicity. Block binary32 culling until a conservative superset test passes. The optional binary64 code changes the working cull.hlsl relative to the frozen input tree.

## VK-023 · Keep two scene definitions visible

The later DX12 implementation supplied a self-contained native scene after the original GA inventory. Adopt that shared yard to answer whether OGSR can own and display a complete Vulkan scene with two cameras. Keep the original Escape workload as the production gate. This changes the scope of 4B.3 and cannot discharge the GA pass inventory, temporal parity, matched gameplay timings or frame generation. Stop expanding the scene if the decision can already be made from those blockers.

## VK-024 · Retain measured failures and reopen system focus

Retain VK-023 as an explicit change of scene. Restore the original system-switch requirement for 4B.2. The practical RTX FIFO stall survived a clean swapchain replacement and a second resize. Treat an exit code of zero as insufficient evidence for pacing. Keep the unfiltered launch series and do not infer relative GPU cost from mailbox host intervals.

## VK-025 · Close Phase 5 and redirect Windows effort

The [independent challenge](REVIEWS.md) and [audit](AUDIT.md) support retaining R4 and sharing the capture and verification work with DX12. Comparative gameplay throughput is inconclusive. Keep the runnable yard and isolated replays on the research branch. Leave five checks open. No shipping renderer selection, API replacement or ongoing third-backend commitment is authorized by this decision. See the [retrospective](RETROSPECTIVE.md#decision-and-handoff) for reversal criteria, estimated work and suggested owners.

## VK-026 · Track research evidence alongside Cordon

**GPT-6.3 Astra (Codex, high reasoning)** · 13 December 2026. The owner reopened five checks. Publish both checklists from `vulkan-native` so one tested revision can support both. Keep the [original snapshot](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/3508937b6b3f753b27856d7b743a1a99cb534178/docs/VULKAN_PROGRESS.md) immutable. The [evidence rules](../../VULKAN_REAL_LEVELS_PLAN.md#research-evidence) preserve different workloads and acceptance criteria. Reopen any unsupported claims with the evidence that invalidates them. VK-025 remains the historical production decision.

## VK-027 · Share the reference before introducing a Vulkan device

**GPT-6.3 Astra (Codex)** · 13 December 2026. Reuse reviewed CPU contracts and R4 diagnostics by [source commit](N0_SOURCES.md). Keep the production default, API-specific uploads and swapchains isolated. Measure [two Cordon profiles](N0.md) independently. Disabling PiP changes ADS projection and visible objects. A shared visibility or image baseline would conflate two cameras. Keep the original DLAA data as historical evidence.

## VK-028 · Separate repeatability from image similarity

**GPT-6.3 Astra (Codex)** · 13 December 2026. Preserve the first freeze and its failed controls. The [second freeze](n0-freeze-2.json) adds measured allowances for specific attached visuals. Key the exceptions by profile, view, kind, cascade, ordinal, owner and model. Keep sibling transforms exact. A changed shadow list or a moving unlisted object disqualifies a pair even if every image passes. [Holdout record](N0.md#holdout-results)

## VK-029 · Load twice with no graphics device

**GPT-6.3 Astra (Codex)** · 13 December 2026. Keep the engine filesystem adapter separate from the [owned level reader](../../../ogsr_engine/Include/level_reader.h). Destroy the decoded level before measuring the next load. Keep both sets of buffers available after closing all streams. Limit the retained summary between cycles to digests, counts, warning records and marker text. Use the reviewed C++ metadata catalog and independent Python parser as checks, with no imported backend or dependency on an exported level at runtime. [Integration evidence](N1.md#device-free-load-procedure)

## VK-030 · Separate renderer selection from the yard

**GPT-6.3 Astra (Codex)** · 13 December 2026. Bind the game renderer before device connection. Use a versioned table and process-local lifetime for the Vulkan module. Fail explicitly when unavailable. The engine retains the HWND, inputs and event dispatch. The existing yard stays on its own entry point. The DX12 hybrid presentation path cannot demonstrate Vulkan ownership. [Startup checks](N2.md#device-checks)

## VK-031 · Preserve the engine loading path

**GPT-6.3 Astra (Codex)** · 13 December 2026. Preserve the native save and client events, renderer service lifetime and per-view target size. Stop at the first renderer load callback. The first three attempts exposed dependencies on scripting, pre-spawn effects and debug teardown. [Failure history](N2.md#failure-history) · [Extent and UI contracts](N2.md#n22--from-save-command-to-level-callback)

## VK-032 · Retire uploads by submission slot

**GPT-6.3 Astra (Codex)** · 13 December 2026. A presenter fence protects all resources retained by the slot. Keep handles independent of descriptor and image ownership. Derive shader layout checks from the optimized binaries and compare the emitted header to the tested build. [Measured scope](N2.md#n23--bindings-and-slot-lifetime)

## VK-033 · Cancel before collision construction

**GPT-6.3 Astra (Codex)** · 13 December 2026. A pre-spawn level can own a never-built collision model. Synchronize on destruction only for an active build. Test WM_CLOSE against the actual engine HWND, then require a fresh process to load Cordon. [Failure, evidence and limits](N2.md#n24--cancellation-retirement-and-relaunch)

## VK-034 · Keep display encoding out of scene lighting

**GPT-6.3 Astra (Codex) · 13 December 2026.** The owner deferred display HDR until gameplay and visual parity. Preserve the SDR baseline. Reuse shared working-space conventions, view exposure semantics and shader math where practical. The backend owns surface format and colour-space selection, display detection and fallback. Current loading UI and RGB8 evidence remain SDR-specific. [Audit and sizing](HDR.md) · [Decision timing](HDR.md#decisions-while-building-the-sdr-renderer)

## VK-035 · Compare absolute engine frames and separate cold reloads

**GPT-6.3 Astra (Codex) · 13 December 2026.** The same replay time and camera can yield different visibility. HOM schedules retests by engine frame. Keep loading UI updates aligned and require exact engine frame numbers alongside route checks. After dropping the CPU graph and its occlusion history, compare repeat cold runs separately and publish differences against uninterrupted R4. Bind readbacks to actual issued ranges and the source catalog. Preserve the pre-shader observer when adding materials. [N3.4 evidence and failure analysis](N3.md#evidence-and-failures)

## VK-036 · Verify texture identity before comparing shading

**GPT-6.3 Astra (Codex) · 14 December 2026.** Preserve the ordered shader slots and deduplicate only image storage. Compare decoded active bytes against packed-file evidence, then against every mip returned by the device. Use a separate transfer fixture because the observed legacy files lack explicit sRGB tags. Make the test overlay a display-only pass after clean copies. The synchronous verification path trades load time for fault localization. [Controls and limits](N4.md#verified-texture-sampling)

## VK-037 · Pin the level sampler correction to the measured configuration

**GPT-6.3 Astra (Codex) · 14 December 2026.** Expose requested and effective bias separately. Only the exact tested device, driver, anisotropy and input bias receive the measured Vulkan correction. Other configurations require their own comparisons. Preserve the unmodified R4 control and reject any changed colour pixel in this fixture. [A/B evidence](N4.md#verified-static-surfaces)

## VK-038 · Match tree position rounding to measured FXC output

**14 December 2026 · GPT-6.3 Astra (Codex).** A GLSL dot product and the original precise FXC dp4 differed at three outdoor samples despite identical instance data. [Hardware stream output](N4.md#tree-rasterization-failure-and-hardware-measurement) selected X product, fused Y, fused Z and translation for each instance row. Leave the VP multiplication and normal math separate. Keep the control shader unchanged. Recheck the shader binary and live planes after any compiler, adapter or driver change. The witness is a standalone diagnostic and never a game dependency.

## VK-039 · Keep the live sky comparison exact

**14 December 2026 · GPT-6.3 Astra (Codex).** Treat the double-precision sky oracle and the R4 pixel comparison as separate controls. A one-code analytic allowance checks reconstruction. The hardware pair must match exactly on the pinned setup. [Two changed pixels](N4.md#live-environment-and-first-sky-comparison) exposed an arithmetic difference that a single tolerance would have hidden. Keep the explicit cross and gradient operations and test both shader structure and images. The 80-byte per-view environment belongs to the owning frame slot. Preserve this separation when adding other views. Do not carry the reduced SDR irradiance clamp into later scene-linear lighting.

## VK-040 · Separate input ownership from repeatable collision evidence

**14 December 2026 · GPT-6.3 Astra (Codex).** Use [a real foreground input run](N5.md#input-controls) for the path from the OS through DirectInput to the actor and camera. Check the game PID and foreground window during each action, release held keys on failure and stop on focus loss. Never infer ownership from a successful replay. Use the [fixed-clock pair](N5.md#wall-route-and-occlusion) to isolate collision and visibility. Compare the doorway rays with N4 independently because the portable walk test only requires positive hits. Preserve ordered submissions as well as clean GPU samples.

## VK-041 · Retire loading resources with the level

**14 December 2026 · GPT-6.3 Astra (Codex).** The presenter owns frame serials and slot fences. A UI slot can be unused for several full rotations during world rendering. Check increasing serials and correct slot parity after the fence. Release cached UI handles at live unload and retire slot references and descriptors after the existing idle wait. Preserve reusable buffer capacity. [Three loads and API traces](N5.md#retirement-at-each-disconnect) showed that balanced shutdown alone missed the retained introduction illustrations.

## VK-042 · Match the animation inputs before comparing rigid draws

**14 December 2026 · GPT-6.3 Astra (Codex).** Use the live camera for both gameplay visibility and the renderer walk. Join the physics and network task before sampling poses only in paired rigid reference modes. Keep both choices of random crouch idle available in that comparison and isolate the choice from unrelated consumers by keying it to the simulation seed, frame, call site and object ID. Retain the original random draw and respect configured values. [Animation trace](N6.md#reproducing-the-idle-choice).

Compare the ordered diagnostic draws with exact matrix words, including hidden geometry. The real R4 observer checks a subset of those draws in its own issue order. Its process-dependent shader groups make that digest unsuitable for cross-process equality. Preserve the full R4 pilot, the matched control and the failed frustum-only comparison separately. The simplification excludes material classification, lighting and PiP from the claim.

## VK-043 · Test joint motion and registration together

**14 December 2026 · GPT-6.3 Astra (Codex).** Keep the [stock wall route](N6.md#independent-wall-validation) for movement, history and attachment checks. Use a separate [actor route](N6.md#verified-actor-lifetimes) with a pinned temporary online distance to exercise registration and removal. A draw can disappear through culling while its owner stays online. Bind each target to a positive registration lifetime and require at least one visible multibone draw whose own joint palette changed strictly inside the interval. Keep the [failed depth](N6.md#first-skinned-comparisons) and [fog](N6.md#actor-route-colour-control) comparisons. Both resolved through operation order in the corresponding shader with the exact comparison unchanged.

## VK-044 · Compare both sides with one Release link

**14 December 2026 · GPT-6.3 Astra (Codex).** Use the same full-link executable for each qualified pair. The [two R4 links](N6.md#qualification-with-a-full-release-link) produced different view matrices. Preserve the actual simulation and input sequence. For paired flat reference runs only, derive [the loading illustration](N6.md#why-the-loading-artwork-differed) from the seed, map and available choices while consuming the original random draw. Compare every UI digest including precache. Keep the overlay after scene colour and before the test label. Wrong alpha and reversed order must fail even when the API reports no errors.

## VK-045 · Name one continuation and retain one simulation clock

**14 December 2026 · GPT-6.3 Astra (Codex).** The [first save pilot](N6.md#save-succeeded-before-two-reload-guards-stopped-the-pilot) exposed two separate constraints. Keep a single fixed reference timeline across the real disconnect. The optional [startup argument](../../../ogsr_engine/Include/vk_replay_next.h) names one exact relative replay for live Vulkan with the flat UI. Its handoff requires the launch script’s final console dispatch, a closed recording and pending disconnect and start events. Disallow replacement output names. Each recording still follows the reference policy of resetting its random streams and physics remainder when recording begins. R4 and ordinary single-script launches retain their existing rules.

Preserve exclusive output ownership. Leave the per-world plane directory unset across multiple loads. The [flat pass](../../../tools/renderer_research/nativevk/game/game.cpp) can read its displayed colour independently. Use that result for the thumbnail, before the test label. The [bridge](../../../ogsr_engine/Layers/xrRenderPC_R4/vk_flat_bridge.inl) creates the requested DDS exclusively and rejects a request left pending at level unload. Keep the existing single-world paired captures for colour, depth and ID comparisons.

## VK-046 · Keep live inputs and the display boundary separate

**15 December 2026 · GPT-6.3 Astra (Codex).** Use the [N7 M1 producer and Vulkan implementation](N7.md#first-live-deferred-main-view) behind an explicit startup selection. Reuse the published DX12 portable contracts, HLSL and CPU comparisons. The native engine has no D3D material passes to query. Reconstruct the consumed stage names from the shipped metadata, including measured script overrides, and compare them with actual R4 passes on the matched reference. Reject unknown or contradictory active surfaces. Keep the N6 diagnostic path available. A quality flag sampled later in HUD traversal, a narrowed sector sentinel and a renderer-side dynamic sun query each changed observable results during development.

Borrow CPU arrays for one ABI 12 submission. Validate per-ordinal ownership and generation before acquisition. Bind one light-target set per retired slot. Keep device image and descriptor ownership on the Vulkan side and take copies only at scheduled plays. The final environment pass uses the recorded FP16 accumulation. Apply no second material response to that plane. Preserve weather in uncovered pixels. Read back the clean SDR result separately from the live test label.

The [stock and torch checks](N7.md#full-dry-cordon-comparison) use an ordered R4 producer for input identity and the ordinary renderer for image differences. Treat those comparisons separately. Reproduce the [BC3 measurement](N7.md#measuring-bc3-interpolation) on other devices before using it. Do not infer a general decoder rule from one GPU. Linear highlights through the dry resolve do not yet test transparent composition, bloom or a display HDR path.
