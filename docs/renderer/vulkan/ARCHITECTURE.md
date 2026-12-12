# R5 Vulkan architecture

**Author — GPT-6.3 Astra (Codex, medium)** · 12 December 2026

[Decisions](DECISIONS.md) · [Contributors and performance](CONTRIBUTORS.md) · [Reviews](REVIEWS.md) · [Retrospective](RETROSPECTIVE.md) · [Plan](../../VULKAN_RESEARCH_PLAN.md)

## What runs at 7abfda0f9

The opt-in build produces two standalone Vulkan programs. Neither registers an engine renderer. The game still supplies R4 evidence through the shared research infrastructure. The first intended game path is Windows, one complete scene, selectable as `renderer_r5_vk` in Phase 4B.

| Boundary | Producer and consumer | Invariant and evidence |
| --- | --- | --- |
| Synthetic scene | [Fixture reader](../../../tools/renderer_research/fixture/) → [replay decoder](../../../tools/renderer_research/replay/) | Decode the original versioned records once per process. Reject stale references and invalid geometry before graphics submission. [CPU results](CPU_TESTS.md) |
| Expected result | [Validation](../../../tools/renderer_research/validation/) → both replay programs | The CPU oracle defines per-pixel rectangles, order and history independently of GPU output. [Contract](CONTRACT.md) |
| D3D11 control | [reference11](../../../tools/renderer_research/reference11/) → debug WARP staging | Eight repeats and four negative controls. A software comparison supplies no hardware timing baseline. |
| Vulkan control | [nativevk](../../../tools/renderer_research/nativevk/fixture.cpp) → host readback | One graphics queue with dynamic rendering and synchronization validation. The first run selected the RTX 3090. Both backends currently compare separately against the oracle. [Results](STANDALONE.md) |
| Historical R4 shaders | [Sweep](../../../tools/vulkan_research/sweep.py) → [depth probe](../../../tools/vulkan_research/depth.cpp) | DXC SPIR-V for a pinned VS/GS/PS chain, stage-local parameters, D32/S8 readback. Separate from the synthetic GLSL shaders. [Sweep](SHADERS.md) |
| Stationary controls | R4 logs → [ledger audit](../../../tools/vulkan_research/audit_stationary.py) | Scope, selection, fallback and attachment records are launch-local. [Frozen workload](../../VULKAN_CHECKPOINT.md#stationary-workload) |

## One synthetic submission

1. Select the first compatible Vulkan 1.3 graphics device. Allocate shared vertex and index buffers, one uniform buffer, one descriptor set and a host-visible readback buffer. The descriptor at set 0 binding 0 supplies current world, view, color and object ID. The GLSL vertex shader multiplies view × world × position using the column interpretation of the supplied row-major bytes. A negative viewport height implements the D3D Y convention.
2. Visit shadow, main and PiP for each of two frames. Each pass accepts one active indexed draw. Shadow uses a depth-only pipeline. Main and PiP have distinct RGBA8 targets and reuse the R32_UINT ID and D32 depth attachments after clears. The skipped material must remain visible in the submission record.
3. Transition each attachment from its tracked layout. Copy active outputs to separate four-byte-per-pixel regions of the readback buffer. After PiP, copy main color again into the fourth region. Compare this copy against the saved main result, so accidental aliasing is observable.
4. Make transfer writes visible to the host and wait for the submission fence before mapping or reusing storage. Compare all pixels against the oracle. Check validation errors after device teardown. The broad barriers and per-pass fence simplify diagnosis and serialize work. Timing this path would primarily measure the control design.

The fixture validates decoded history metadata. Its shader does not sample a prior image. Skip accounting currently walks the records separately from draw selection. A negative test must show that submitting the skipped draw changes the result. A vertically symmetric rectangle can survive a Y flip, so add an asymmetric diagnostic before claiming orientation fault coverage.

## Planned boundaries and failure modes

| Stage | Data and ownership | Required failure behavior |
| --- | --- | --- |
| 1B · in flight | Give each outstanding submission its own immutable constants, descriptor allocation and readback range until completion. Track the producer and completion value for each reuse. | Force early reuse in a test path and require a specific diagnostic. Compare raw WARP and Vulkan output by frame, pass, attachment and pixel. |
| 2 · real inputs | Adopt the [published DX12 capture handoff](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/cd3c4f40f109c152f75931a3cb7f4b18228cd03a/docs/renderer/PHASE_3.md). Join issue ledger, resources, initial targets and shader manifest to the exact draw. | Reject ambiguous bytecode keys, missing cache-hit provenance, changed includes or incomplete state. Reproduce in detached D3D11 first. |
| 3 · Vulkan replay | Resolve stage-specific reflected bindings, offsets, strides, signatures and pipeline state. Reconstruct initial attachment contents and actual pass order. Keep each view’s temporal inputs independent. | Diagnose the first differing attachment before proceeding downstream. Freeze tolerances from reference repeats. Keep a negative history control. |
| 4 · visibility | Share a candidate table while keeping ordered selection, fallback positions, per-view history and cascade membership separate. Compare direct and counted indirect submissions before changing material indexing. | Check zero, one and full visibility against the CPU selection. Preserve shadow-only casters. |
| 4B · integration | Engine owns renderer selection and game lifetime. Vulkan owns device, swapchain, per-frame resources and retirement. Define acquire, resize, presentation and shutdown behavior before timing. | Log unsupported configurations and failed transitions. Exercise fallback to R4, resize, focus changes and repeated shutdown. Count incomplete scenes explicitly. |

Update this guide when a proposed boundary becomes executable. Link its implementation, test, unsupported cases and superseded decision. Keep source, captures, shader caches and timing artifacts separate. The [plan](../../VULKAN_RESEARCH_PLAN.md) defines the dedicated D: install and cross-project test lock.
