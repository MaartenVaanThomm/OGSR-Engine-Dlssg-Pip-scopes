# R5 Vulkan architecture

**Author — GPT-6.3 Astra (Codex, medium)** · 12 December 2026

[Decisions](DECISIONS.md) · [Contributors and performance](CONTRIBUTORS.md) · [Reviews](REVIEWS.md) · [Retrospective](RETROSPECTIVE.md) · [Plan](../../VULKAN_RESEARCH_PLAN.md)

## Standalone programs

The opt-in build produces two standalone Vulkan programs. Neither registers an engine renderer. The game still supplies R4 evidence through the shared research infrastructure. The first intended game path is Windows, one complete scene, selectable as `renderer_r5_vk` in Phase 4B.

| Boundary | Producer and consumer | Invariant and evidence |
| --- | --- | --- |
| Synthetic scene | [Fixture reader](../../../tools/renderer_research/fixture/) → [replay decoder](../../../tools/renderer_research/replay/) | Decode the original versioned records once per process. Reject stale references and invalid geometry before graphics submission. [CPU results](CPU_TESTS.md) |
| Expected result | [Validation](../../../tools/renderer_research/validation/) → both replay programs | The CPU oracle defines per-pixel rectangles, order and history independently of GPU output. [Contract](CONTRACT.md) |
| D3D11 control | [reference11](../../../tools/renderer_research/reference11/) → debug WARP staging | Eight repeats and four negative controls. A software comparison supplies no hardware timing baseline. |
| Vulkan control | [nativevk](../../../tools/renderer_research/nativevk/fixture.cpp) → host readback | One graphics queue with dynamic rendering and synchronization validation. The first run selected the RTX 3090. Both backends compare against the oracle and export the final pair for direct comparison. [Results](STANDALONE.md) |
| Historical R4 shaders | [Sweep](../../../tools/vulkan_research/sweep.py) → [depth probe](../../../tools/vulkan_research/depth.cpp) | DXC SPIR-V for a pinned VS/GS/PS chain, stage-local parameters, D32/S8 readback. Separate from the synthetic GLSL shaders. [Sweep](SHADERS.md) |
| Stationary controls | R4 logs → [ledger audit](../../../tools/vulkan_research/audit_stationary.py) | Scope, selection, fallback and attachment records are launch-local. [Frozen workload](../../VULKAN_CHECKPOINT.md#stationary-workload) |

## One synthetic submission

1. Select the first compatible Vulkan 1.3 graphics device. Allocate shared vertex and index buffers, six submission slots and a spare uniform and set for fault injection. The descriptor at set 0 binding 0 supplies current world, view, color and object ID. The GLSL vertex shader multiplies view × world × position using the column interpretation of the supplied row-major bytes. A negative viewport height implements the D3D Y convention.
2. Visit shadow, main and PiP for each of two frames. Each pass accepts one active indexed draw. Shadow uses a depth-only pipeline. Main and PiP have distinct RGBA8 targets and reuse the R32_UINT ID and D32 depth attachments after clears. The skipped material must remain visible in the submission record.
3. Transition each attachment from its tracked layout. Copy active outputs to separate four-byte-per-pixel regions of the readback buffer. After PiP, copy main color again into the fourth region. Compare this copy against the saved main result, so accidental aliasing is observable.
4. Queue all six submissions before waiting. A submission owns a command buffer, descriptor, uniform allocation, readback and fence. The uniform index is (pass slot + batch index) modulo six. This forces descriptor rewrites across batches. Each descriptor and upload owner table uses zero for free and the one-based submission number otherwise. The host checks both before writing either. Every bind extends both ownership entries to the last reader on this ordered queue. Fence observation releases only entries still owned by that ticket. Batch draining makes ticket reuse unambiguous. This bounded test does not model a queue that grows indefinitely.
5. The host maps coherent transfer output after the transfer-to-host barrier and fence. Compare every frame against the shared oracle. A device idle guard keeps queued resources alive on errors. Check validation after teardown. Keep timing out of this path because the shared targets, broad barriers and readbacks constrain overlap.

The same branch records a skip or issues the draw. The skip fault submits a nearer blue quad with its own constants. Missing mesh and permutation controls test lookup rejection. Wrong binding uses a valid descriptor for the wrong view. After each successful queue submission, append the actual pass and publish its view and transforms as prior state for the next frame. Validate the next submission against that state. History faults clear one prior view before use. The order fault schedules main before shadow. Readback follows submission slots and locates saved main color by pass kind. The shader never samples a previous image. A separate translated run detects a vertical flip that the centered quad hides.

## Planned boundaries and failure modes

| Stage | Data and ownership | Required failure behavior |
| --- | --- | --- |
| 1B · in flight | Give each outstanding submission its own immutable constants, descriptor allocation and readback range until completion. Track the producer and completion value for each reuse. | Force early reuse in a test path and require a specific diagnostic. Compare raw WARP and Vulkan output by frame, pass, attachment and pixel. |
| 2 · real inputs | Adopt the [published DX12 capture handoff](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/cd3c4f40f109c152f75931a3cb7f4b18228cd03a/docs/renderer/PHASE_3.md). Join issue ledger, resources, initial targets and shader manifest to the exact draw. | Reject ambiguous bytecode keys, missing cache-hit provenance, changed includes or incomplete state. Reproduce in detached D3D11 first. |
| 3 · Vulkan replay | Resolve stage-specific reflected bindings, offsets, strides, signatures and pipeline state. Reconstruct initial attachment contents and actual pass order. Keep each view’s temporal inputs independent. | Diagnose the first differing attachment before proceeding downstream. Freeze tolerances from reference repeats. Keep a negative history control. |
| 4 · visibility | Share a candidate table while keeping ordered selection, fallback positions, per-view history and cascade membership separate. Compare direct and counted indirect submissions before changing material indexing. | Check zero, one and full visibility against the CPU selection. Preserve shadow-only casters. |
| 4B · integration | Engine owns renderer selection and game lifetime. Vulkan owns device, swapchain, per-frame resources and retirement. Define acquire, resize, presentation and shutdown behavior before timing. | Log unsupported configurations and failed transitions. Exercise fallback to R4, resize, focus changes and repeated shutdown. Count incomplete scenes explicitly. |

Update this guide when a proposed boundary becomes executable. Link its implementation, test, unsupported cases and superseded decision. Keep source, captures, shader caches and timing artifacts separate. The [plan](../../VULKAN_RESEARCH_PLAN.md) defines the dedicated D: install and cross-project test lock.

## Phase 2 · Executable reference boundary

The [frozen producer and reader](../../../tools/renderer_research/frozen/README.md) remain shared with DX12. The offline issue parser joins the main static ordinal to actual draw arguments. The reader validates framing and payload before the [digest tool](../../../tools/vulkan_research/opaque_digest.cpp) hashes packed subresources or the [reflection tool](../../../tools/vulkan_research/reflect.cpp) checks stage linkage and slots. Only frozen11 creates a graphics device in this sequence. Its separate process reconstructs initial state from owned data and checks readbacks against the captured final state. The [reference record](HANDOFF.md) separates archive identity from provenance of the selected shader wrapper. The paired captures below establish this for new launches only.

## Phase 2 · Compile and bind evidence

The optional `OGSR_VK_PROOF=1` path uses the R4 resource manager's resolved VS and PS file names. The compiler hashes the post-BOM bytes and logs the ordered macro list, entry, profile, flags, include requests, resolved virtual paths, parent indices, preprocessing digest and final DXBC. A miss records both include traversals. A hit records preprocessing and the actual cached payload. No cache format changes. The compiler DLL digest comes from the loaded D3DCompiler 47 module's file. The sidecar is private and created exclusively alongside the frozen archive.

[Backend selection](../../../tools/vulkan_research/bound.h) runs before the hardware equality shortcut. Compiler state is per thread. A mutex protects the wrapper registry across compilation and capture threads. Deleting a VS or PS removes the association. Raw backend calls clear that stage, and command-list execution invalidates tracking. The [capture bridge](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_freeze_bridge.cpp) checks the selected wrapper's hardware pointer against the immediate context and checks the creation digest against the captured bytecode. The [CPU test](../../../tools/vulkan_research/proof_test.cpp) deliberately shares one hardware identity between two wrappers.

Limit this claim to the stationary immediate-context VS/PS path. A populated GS is rejected. Direct context mutations outside the backend that leave the same object bound cannot be distinguished. The verifier expects loose files under the private install and the observed profile. It cannot certify arbitrary virtual archives, missing include attempts, other contexts or a pre-existing cache. Keep driver measurements and timings separate from this instrumented run.

## Detached opaque replay · a4addbb7d

The [native replay](../../../tools/renderer_research/nativevk/opaque.cpp) shares Vulkan instance, validation, device and allocation code with the fixture. The hardware path uses dynamic rendering, BC textures, anisotropic sampling and maintenance4. Keep the shader pair, descriptor map, vertex signature and two archive hashes together. POSITION supplies three floats with implicit w=1. The packed tangent frame is UNORM8 and TEXCOORD0 is signed 16-bit. TEXCOORD1 is unused. The negative viewport height performs the single Y inversion.

Reuse FROZEN11 and the DX12 split-depth helper. Upload complete mip chains and initialize all outputs before LOAD. Execute one indexed draw on one queue and wait for readback. Repack D24 and S8 before comparison. This allocation-per-resource, full-barrier path targets correctness on trusted pinned captures. It has no persistent pools, cross-frame reuse or timing claim. See [measurements](OPAQUE_REPLAY.md).

## Probe boundary

The [sampling probes](SAMPLING.md) use the existing FROZEN11 layout. The optional D3D11 diagnostic path replaces a pixel shader or one sampler in memory and writes a new archive with the actual attachments. Each derived archive must replay exactly through the ordinary D3D11 reader. The Vulkan probe uses the corresponding SPIR-V, retains all original bindings and compares all five readbacks. Probe failures remain separate from the [pinned archive gate](MOTION_PROBE.md).

## Terrain translation boundary · 183f8e471

The [terrain path](TERRAIN.md) selects two offline-generated modules via the strict launcher. Their inputs are pinned DXC modules. The VS expands the tangent basis as well as the clip transforms. The PS emits explicit normal and velocity arithmetic and an s1-specific mip correction. The frozen draw, descriptor conversion, vertex streams, target initialization and comparison are shared with the earlier replay. The experimental sampler override has a distinct mode and success message. Its outputs cannot satisfy the ordinary launcher.

## Linked render targets

[Linked replay](LINKED.md) shares device setup and image upload with terrain. The producer and lens each record one dynamic rendering pass. A queue idle wait keeps each pass's staging, descriptor and pipeline lifetimes simple. The producer target outlives the first submission. Readback leaves it in transfer-source layout. The second command buffer transitions it to shader read and binds the same view to the lens. The poison control inserts a transfer clear before that transition. The archived-input diagnostic deliberately bypasses this edge. The two serial submissions give no evidence of overlap or safe multi-frame allocation reuse.

## Moving and lighting replay

[Phase 3](PHASE_3.md) has two disconnected boundaries. Moving opaque draws use two color attachments for PiP and four for main. Each view loads its own captured depth and constants. Lighting consumes archived intermediates, including cubemaps, with a separate D24S8 attachment. The upload helper uses layer-major, mip-minor subresource order and transitions all layers. No cross-frame EGL, DXGI or Vulkan image sharing is implied.

## Indirect execution and materials

The [box experiment](VISIBILITY.md) uses compute barriers between visibility masks and compaction, then a shader-write to indirect-read barrier before counted execution. A fence precedes host inspection. The [material experiment](MATERIALS.md) separately retains both immutable descriptors until every pass has retired. The two code paths have no shared live scene database.

## HWND and submission ownership

[Integration](INTEGRATION.md) separates the synchronous offscreen twin from the exclusive startup path. The presenter owns two frame slots with a fence and acquire semaphore per slot, plus a render-complete semaphore per swap image. Dynamic rendering clears each acquired image. Depth writes share one ordered queue with a barrier across frames. Resize waits for outstanding work before replacing depth and pipeline resources. Retirement drains the present queue. The DLL destroys draw resources, presenter and context before unload. Diagnostics request transfer-source support and wait for readback. Timed runs disable readback and validation.

## Scene colour and display output

**GPT-6.3 Astra (Codex) · 13 December 2026.** [The HDR audit](HDR.md) is a forward design note for the native renderer. The standalone programs above and the loading-only [N2 path](N2.md) establish SDR evidence only.

Use scene-linear Rec.709 primaries with D65 for current content. Separate scene target choice from swapchain negotiation. Preserve bright values through lighting, bloom, transparent draws, history and optical composition, using FP16 where range requires it. Record the input domain and exposure scale of each view and reconstruction pass. Keep colour grading, tone mapping and final encoding individually identifiable even when fused. Reserve a display-linear composition point for HUD, reticle and menus with independent paper white. Backend code selects the actual output pair and handles display changes. Shared engine and shader work should express colour math in named units.

Keep SDR as the default and visual control. [Post-parity display work](../../VULKAN_REAL_LEVELS_PLAN.md#post-parity-milestone--native-hdr-display) is separate from the current gates. Consult the [decision timing table](HDR.md#decisions-while-building-the-sdr-renderer) when implementing the corresponding pass. No general colour-management layer or display switch is required now.
