# Vulkan research: comparison contract

**Author — GPT-6.1 Terra (Codex)** · 12 December 2026

This contract fixes the first comparisons before new Vulkan results. It is a test specification, not a claim that the Vulkan backend or a real-scene replay passes. The source checkout was `b124dca9e6d9c763d4cb582e7548d466b5fb7d90`; pin the actual tested revision, build and inputs in each run. Shared fixture, oracle and existing D3D11 control are described in [fixture](../../../tools/renderer_research/fixture/README.md), [validation](../../../tools/renderer_research/validation/README.md) and [reference11](../../../tools/renderer_research/reference11/README.md).

## Synthetic fixture acceptance

Use the unmodified `tools/renderer_research/fixture/example.fixture`, SHA-256 `43a0f359a2e229d0f1ed44c75d86ce233c3ae3c595019657c1aa1e044e445185` for the bytes inspected here. Record the actual hash, executable, compiler, adapter, driver, validation state and command; a different hash is a different input. Decode both frames; render each in shadow, main, PiP order. The 64×64 indexed quad uses D3D viewport mapping, row-vector transforms, LESS depth and no culling. Shadow is depth-only; main and PiP have separate color targets and clear/reuse ID and depth. Frame 0 has no history; frame 1 names frame 0 separately for each view. Observe ordered visits `[1,2]`, skips `[2]` and the unsupported reason; do not infer them from expected metadata.

Compare every pixel in each active attachment against the independent CPU oracle and reference11 readbacks, respecting row pitch. Coordinates are zero-based, ranges half-open; each rectangle covers y `[16,48)`.

| Frame | Main and shadow x | PiP x | Interior main RGBA / ID / depth | Interior PiP RGBA / ID / depth |
| --- | --- | --- | --- | --- |
| 0 | `[8,32)` | `[32,56)` | `(255,0,0,255)` / 11 / 0.25 | `(0,255,0,255)` / 22 / 0.25 |
| 1 | `[16,40)` | `[24,48)` | `(255,0,0,255)` / 11 / 0.25 | `(0,255,0,255)` / 22 / 0.25 |

Outside the applicable rectangle expect `(0,0,0,255)`, ID 0, depth 1. Shadow has only depth, 0.25 inside and 1 outside; ignore nonexistent color and ID. RGBA8 bytes and R32_UINT IDs are exact; D32_FLOAT must be finite and within absolute `1e-6`, including clears. After PiP, read main color again and compare every byte to the saved main image. Any mismatched pixel, order, count, history, missing pass or validation error fails. Fixture pixels have centers away from the rectangle edges; this does not establish general edge rasterization equivalence. The fixture has no stencil attachment.

## Negative controls and coverage

Each fault must fail for its intended diagnostic, not merely fail to start. Existing CPU tests reject bad versions, missing references, invalid geometry, nonfinite values, swapped or aliased targets, malformed/truncated records, wrong ordering and stale or ambiguous history. The validation tests mutate color, ID, depth and fallback metadata. The separate reference11 fault binary tests a submitted skipped draw (frame 0 main pixel `(8,16)`), PiP/main color alias (main preservation at `(8,16)`), unavailable debug components and an injected debug error. See [fixture tests](../../../tools/renderer_research/fixture/tests.cpp), [replay tests](../../../tools/renderer_research/replay/tests.cpp) and [reference11 fault assertions](../../../tools/renderer_research/reference11/assert_fault.cmake).

For Vulkan require equivalent deliberate skipped-draw and target-alias controls, wrong viewport orientation, corrupted color/ID/depth, stale per-view history, wrong binding/permutation, and missing resource rejection. Add descriptor reuse and upload retirement faults under repeated in-flight frames with synchronization validation; prove each is detected with a targeted diagnostic. These Vulkan controls are requirements, not existing coverage. Keep the fixture input unchanged and run fault variants independently. Record skipped tests and unsupported features as gaps, never as passes.

The fixture checks history metadata and previous transforms, not temporal image accumulation. It lacks textures, blending, stencil, motion vectors, production shader binaries, game resources and real geometry. The earlier independent [Vulkan depth probe](../../VULKAN_RENDERER_ASSESSMENT.md#2-a-real-depth-and-stencil-draw) used a 32×32 depth/stencil target and predicted 1,024, 1,024, 0, 0, 984 and 0 writes across six cases; its 40 rejected lens pixels retain depth 1 and stencil 2. That prior result is not coverage of this fixture, live scene, target reuse or asynchronous lifetime.

## Real draw and shader provenance

First reproduce the frozen capture on detached D3D11 with initial resource contents and fixed state, then compare Vulkan against that output and an independent expectation where feasible. Match launch, engine/play/replay frame mapping, view and submission ordinal; an offset alone is insufficient. Freeze and hash the input, attachments and run manifest. Reject absent resources, ambiguous shader provenance, stage linkage or binding/layout mismatches. Do not copy private game resources, captures or caches into the repository.

The following is a **proposed schema illustration**, not a captured shader or a valid digest. Version and freeze the actual schema with the shared capture owner; do not treat fixture token `synthetic-flat-v1` as bytecode identity.

```json
{
  "schema": 1,
  "draw": {"launch": "<launch-id>", "frame": "<frame-id>", "view": "<view-id>", "submission": 0},
  "stage": "vs", "dxbc_sha256": "<64 hex>",
  "source": {"path": "<relative-hlsl-path>", "sha256": "<64 hex>", "includes": [{"path": "<relative-include>", "sha256": "<64 hex>"}]},
  "entry": "<entry>", "profile": "<profile>", "macros": [{"name": "<name>", "value": "<value>"}],
  "flags": ["<exact-compiler-flag>"], "compiler": {"name": "<compiler>", "version": "<version>", "sha256": "<64 hex>"},
  "layout": {"inputs": "<reflected-signatures>", "outputs": "<reflected-signatures>", "bindings": "<registers-spaces-types-counts-and-constant-offsets>"},
  "origin": "cache-hit", "cache_key": "<key>", "manifest_version": "<producer-version>"
}
```

Persist provenance at compilation and associate it with the bytecode digest on **cache hits as well as misses**. Verify the digest against the captured bytes and validate the full source/include graph, macros, entry, stage, flags, compiler identity and reflected stage-specific bindings and offsets. Detect conflicting records for one digest and missing provenance; fail closed instead of guessing HLSL from DXBC. Record DXC/SPIR-V compiler identity and translated reflection separately. Cache-hit manifest production and real permutation coverage remain unverified until demonstrated.

For real attachments set a separate tolerance per format and pass from repeated detached D3D11 references **before inspecting Vulkan outputs**; record samples, max differences, rationale and frozen thresholds. IDs, order and stencil remain exact; no blanket color/depth tolerance is authorized by the synthetic fixture. Explicitly test viewport orientation, depth, sampling, native and 0.65 scale, tight and formula transitions and independent shader override. Compare consecutive moving frames and independently generated main/PiP history and final output; a shared downstream history cannot prove temporal parity. Mark thresholds and cases pending until their reference controls exist.

## Scene and timing protocol

The accepted R4 stationary baseline is commit `d023920dfb2d46fdd849715adb1f136cb0996006`; the separate instrumented build is `6adaf6860`. Their executable hashes and observer study are in [Phase 1A](../phases/PHASE_1A.md#accepted-stationary-baseline). The historical stationary window is counted play frames 314–569; launch, engine, replay and play frames are distinct. Its one-frame draw ledger and aimed PiP check do not prove image parity or representative motion. Freeze a named scene, camera, replay, view IDs and workload with hashes, then recapture missing moving, shadow-caster, fallback and multi-launch coverage before drawing broad conclusions. Use the dedicated install and isolation rules in the [research plan](../../VULKAN_RESEARCH_PLAN.md#dedicated-local-game-install).

Compare matched settings, resolution, AA, caps, queue depth, overlay and scene, with frame generation off initially. Separate clean timing from diagnostic captures. Establish A/A variation and observer overhead; alternate at least five warmed runs per configuration with PiP off/on, retaining raw data and outliers. Treat a launch as the independent replicate. Report per-launch real-frame median, p95/p99 and spread, CPU critical path, GPU time, presentation, measurable latency, VRAM and stalls; identify unavailable measures. Compare optimized R4 and matching DX12 only where validated and available. The historical clean-repeat mean difference ranged from −0.0556 to +0.0677 ms across five blocks; this is descriptive, not a bound on future noise. Submission or synchronization time alone does not establish a frame win.

All future game, GPU, WARP, adapter, benchmark and focus tests are lead-operated under the shared lock for the entire synchronous run and cleanup. This document involved offline inspection only; no new tests or results are claimed.
