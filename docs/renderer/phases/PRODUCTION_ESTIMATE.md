# What a production R5 would require

**Planning estimate · GPT-6.3 Astra (Codex) · 13 December 2026**

## Recommendation

Keep R4 supported and keep R5 selectable in research builds only.
Reserve a new production estimate for a funded use case. The current
scope is Windows, one game family, existing CPU simulation and traversal,
and an R4 fallback retained through qualification. It excludes a Vulkan
backend, new ray-tracing features, a content remake and a complete
simulation rewrite. This is an engineering estimate, not a calendar
commitment or a forecast of model token spend.

## Work breakdown

Start with the [first supported level](../decisions/0019-scene.md),
28–53 engineer-weeks. That figure includes the first complete rendering
path, one scene's materials, shadow passes, post effects, temporal state
and initial acceptance. The depot does not retire that work. The original
27–55 week estimate in the [assessment](../../DX12_RENDERER_ASSESSMENT.md)
is an alternative starting estimate. Do not add it to this one.

| Increment after the first level | Engineer-weeks | Deliverable and exit check |
|---|---:|---|
| Renderer ownership and resilience | 4–8 | Queue, allocator, upload and descriptor budgets across concurrent frames. Recover or exit safely on removal. Prove retirement under resize and streaming. |
| Content outside the pilot | 6–12 | Test levels with interiors, weather, particles, cutscenes, HUD, skinned characters and dense views. Every unsupported family has a recorded policy. |
| Mod and shader contract | 5–10 | Inventory include, permutation, material script and cache contracts. Use cold and warm cache runs, reload tests, user overrides and actionable unsupported diagnostics. |
| Hardware floor and R4 fallback | 3–6 | Document minimum OS and adapter requirements, startup selection and adapter changes. R4 starts from the same save after failed initialization. |
| Presentation and extensions | 3–6 | Validate windowed and fullscreen transitions, monitor moves, tearing, focus, ReShade ordering, overlays and capture without stale buffers. |
| Temporal upscaling | 4–8 | Qualify native TAA and supported DLSS/DLAA and FSR paths. Feed depth, jitter, exposure and motion in the required spaces, including cuts, zoom and resets. |
| Frame generation | 3–7 | Restore supported FG, real versus generated frame accounting, pacing, overlays, UI handling, failure recovery and end-to-end latency checks. |
| Regression infrastructure and rollout | 5–10 | Repeated hardware matrix, latency capture, visual corpus, installer and rollback tests, soak runs, triage and maintainer guides. |
| **Additional work** | **33–67** | Beyond the first accepted level |
| **Total** | **61–120** | Includes the 28–53 week first-level path once |

The lower end assumes the current FXC bytecode remains usable, existing
material descriptions translate with small exceptions and hardware is
available on demand. The upper end allows substantial shader and
integration rework. It is not a worst case. A mandatory compiler change,
unbounded support for arbitrary injected shaders, a second platform or
a new scene graph calls for a new estimate. Ongoing driver, mod and
SDK maintenance is outside the range.

## Ownership and sequence

1. A renderer maintainer owns device lifetime, queue contracts and failure
   behaviour. A scene owner owns the material and pass migration. A test
   owner independently maintains the R4 corpus and identifies the first
   representative workload. All three agree on resource identity,
   temporal history and validation before a second family starts.
2. First prove a correct full frame including off-screen casters, both
   camera histories and fallbacks. Treat differences outside the approved
   shader profile as defects. Measure a second workload only after the
   first one has a stable, comparable control.
3. Add a presentation and vendor-integration owner once real scene outputs
   exist. Schedule exclusive hardware work separately. Builds, offline
   analysis and review can overlap. Physics, captured input and every
   API under test must follow the same scenario.
4. Keep R4 as the default until equivalent quality and recovery pass,
   the [funding gate](../decisions/0020-production.md) is met, and owners
   accept support obligations. A startup override is useful for recovery.
   A silent mid-frame switch would invalidate history, caches and timing.

At the first level review, replace ranges with measured effort by family,
open defect counts, integration dependencies and demonstrated test
throughput. A second owner can parallelize independent modules. Dividing
the estimate by a worker count ignores the serial build, replay and
qualification chain.
