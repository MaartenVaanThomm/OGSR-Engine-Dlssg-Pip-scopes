# Phase 3.2 shadow capture and detached replay audit

**Author — Claude Sonnet 5.5 (`claude-sonnet-5-5`)** · 13 December 2026 · offline source audit at `c5d591ae2` (`vulkan-research`), compared with `origin/dx12-research` at `84349433b`. No game, GPU or lock use. Nothing here was run; every statement is read from source or existing docs unless marked **unverified**.

**Follow-up by GPT-6.3 Astra (Codex)** · The subsequent [sun replay](SUN.md) covers a single depth caster. The gaps below describe the earlier revision.

## Summary

1. **Capture of shadow draws exists, but only as metadata.** `r4casters` (6 lists per frame: PiP cascades 0–2, then main 0–2) and `r4snapshot` (retained VB/IB/VS/PS/layout/RTV/DSV pointers and W/V/P) already cover deferred sun-cascade contexts. They do not read back anything.
2. **There is no shadow freeze or detached replay path.** `frozen::capture` requires an immediate context (`tools/renderer_research/frozen/capture.cpp:126`). `dx10R_Backend_Runtime.h` gates every freeze, lens, light and source hook on `!shadow` (`:374-387`). `vkproof` shader binding is recorded only for `context_id == IMM_CTX_ID` (`R_Backend.h:252,257`, `dx10R_Backend_Runtime.h:104,121,183,200`). A deferred shadow draw therefore cannot be frozen, and `vkproof::snapshot` would throw `unverified shader selection` for it.
3. **`origin/dx12-research` adds nothing shadow-specific.** All shadow-related files are byte-identical between `HEAD` and the published tip (`r4_casters.*`, `r4_snapshot.*`, `render_phase_sun.cpp`). Its newer engine commits are opaque or lens only: `d09e35240` (`-r4_bounds`, `r4_draw_capture` + `r__dsgraph_render.cpp`), `3df44b075` (occlusion survey, `r4_freeze_bridge.cpp`), and lens probes `8678cc2fe`, `8dcaccc3b`, `377962b9d`, `e5b641e34`. None are needed for 3.2. The DX12 `native12/replay.cpp` shadow pass is the synthetic fixture only.
4. **The eligible shadow population is only static `MT_NORMAL` leaves.** Instanced trees, dynamic (matrix) casters, details/grass and non-indexed draws are recorded as fallback (`r4casters::indexed`, `r4_casters.cpp:~88-102`).
5. **Shadow PS is present for sun cascades** (`dumb` or `shadow_direct_base_aref`), but no colour target is bound, so the PS outputs nothing observable.
6. **Depth format is D24S8 (`R24G8_TYPELESS` + `D24_UNORM_S8_UINT` DSV).** This is the same packed format the Phase 3.1 replay already matches byte for byte. The fixture's D32 shadow map is not the production format.

## 1. Reuse of published DX12 work

| Item | State on `vulkan-research` | Need for shadow |
|---|---|---|
| `r4_casters.{h,cpp}`, `r4_snapshot.{h,cpp}`, `render_phase_sun.cpp` hooks | Identical to `origin/dx12-research` (`git diff HEAD origin/dx12-research --stat` on these files is empty). | Reuse as is. |
| `frozen::Draw` / `capture` / `after` / `write` | Present. Zero render targets are legal (`replay11.cpp:135,165`); the archive carries `depthBefore`/`depthAfter`, `dsv`, VS/PS code, constants, SRVs, viewport, raster and depth-stencil state. | Reuse the format. Capture needs an immediate context (below). |
| Consecutive-draw replay (`db1da4866`, `6c8ea0aec`, `OGSR_FREEZE_COUNT` ≤ 8, `sameOutputs`) | Present. | The right shape for a cascade prefix. |
| `r4attach::dsv` readback hash of the finished cascade (`render_phase_sun.cpp:477`) | Present; reads `rt_smap_sun_cascade[c]->pZRT` after `cmd_list.submit()`. Supports `R24G8_TYPELESS` (`r4_attachment.h:62-66`). | Gives a whole-map D3D11 reference hash per cascade today. |
| `r4twin` same-frame depth twin (`r4_twin.cpp`) | Present; `sun0..2` roles. | Optional control; it shares the downstream path with the original. |
| `-r4_bounds`, occlusion survey, lens probes | Missing here, published there. | Not needed. Take only if Phase 4 wants them. |
| `vkproof` provenance (wrapper `compiled`/`forget`, `snapshot`) | Vulkan-only, immediate only for `select`. | Needs a shadow decision, see section 5. |

The published `DX12_CHECKPOINT.md` records no shadow replay ("no new shadow playback", line 260) and Phase 3 scoped entry excludes deferred shadows (`DX12_RESEARCH_PLAN.md:152`).

## 2. Actual shadow leaf selection (sun cascades)

Trace for one cascade:

1. `render_sun::init` (`render_phase_sun.cpp:39-44`) allocates `contexts_ids[0..2]` with `alloc_context()` (`r4.h:419`, parallel ids only, never `IMM_CTX_ID`). With `r4draw::selected(frame)` it calls `r4casters::prepare(frame, pip, cascade, ctx)`.
2. `render_cascade` (`:354-379`): `phase_smap_direct` binds `rt_smap_sun_cascade[c]->pZRT[ctx]` with no RTVs, `ClearZB(…, 1.0f)` (`r4_rendertarget_phase_smap_D.cpp:13-14`), sets the full-size viewport. Then `r_dsgraph_render_graph(0)` (`:368`), then `Details->Render` for grass when enabled (`:375`).
3. `r_dsgraph_render_graph_static` (`r__dsgraph_render.cpp:19-150`) iterates `mapNormalPasses`, sets VS/GS/PS/HS/DS, constants, state, textures from the pass, sorts items by SSA, and wraps each `pVisual->Render` with `r4casters::leaf(ctx, visual, pass, iPass, Type == MT_NORMAL)` / `endLeaf` (`:92,99`). Trees go through `RenderInstanced` (`:135-143`) with no leaf, so they become `instanced` fallback. `r_dsgraph_render_graph_dynamic` (`:157`) has no hook; its draws have no leaf and become `missing` fallback.
4. `CBackend::Render` (`dx10R_Backend_Runtime.h:340-351`) classifies each draw via `r4casters::indexed` and, with `-r4_snapshot`, retains bindings via `r4snapshot::capture(…, shadow=true)`. Only W/V/P (3 matrices) are kept for shadow (`r4_snapshot.cpp:185-187`).
5. `render_sun::accumulate_cascade` (`:432-480`) calls `accumulation()`, then `cmd_list.submit()`: `FinishCommandList` → `seal` → `ExecuteCommandList` → `executed` → `release` (`R_Backend.h:~574-600`).

Measured census (existing evidence, `COVERAGE.md:21`): at play frames 314/442/569 the six lists hold 5,574/5,571/5,561 calls, 3,266/3,264/3,263 eligible, 2,308/2,307/2,298 fallback. PiP and main each have 3 lists; ordering is validated by `r4casters::endFrame` (`play_order`, `r4_casters.cpp`).

Other shadow producers exist and are **not** hooked as casters: rain smap (`SE_SUN_RAIN_SMAP`, same `phase_smap_direct`, own context in `r4_R_rain.cpp:47`) and local-light smaps (`r2_R_lights.cpp:247`; `rt_smap_lights` is an array whose slice equals the context id, `r4_rendertarget_phase_smap_S.cpp:7,16`). Scope Phase 3.2 to the three sun cascades.

## 3. Shaders, PS presence, formats

| Aspect | Evidence |
|---|---|
| Opaque static shadow pass | `r_Pass("shadow_direct_base", "dumb", …)` (`uber_deffer.cpp:299`, `Blender_BmmD.cpp:206`). Terrain: VS `shadow_direct_terrain` with PS `shadow_direct_base` (`Blender_BmmD.cpp:139`). Models: `shadow_direct_model` + `dumb` (`blender_deffer_model.cpp:159`). |
| Alpha-tested | `shadow_direct_base_aref` VS + PS, `aref`/`220` state (`blender_deffer_aref.cpp:119`, `blender_deffer_model.cpp:149`). PS samples `s_base` and calls `calc_alpha_test`, so it needs a texture SRV, sampler and a `discard`-equivalent. |
| PS bodies | `dumb.ps` returns `0`; `shadow_direct_base.ps` returns `0` under `USE_HWSMAP` (set in `r4.cpp:753`). No RTV is bound, so the output is dropped. A depth-only Vulkan pipeline is legal for these two, but the capture must still record the PS because the D3D11 pass binds one (`frozen::capture` requires PS, `capture.cpp:148`). |
| VS (static base) | `mul(m_WVP, I.P)`; terrain subtracts 0.1 in Y. Constants `m_WVP` need verification per draw. |
| GS/HS/DS | None for the sun cascades. |
| Cascade size | Console defaults 2048 / 2048 / 1024 (`xrRender_console.cpp:7`; `r4.cpp:110-112` uses cascade 0's size for cascade 1). Depth maps are `DXGI_FORMAT_R24G8_TYPELESS` (`r4_rendertarget.cpp:344-351`), DSV `D24_UNORM_S8_UINT` (`dx10SH_RT.cpp:154`). |
| Depth format in existing Vulkan work | Phase 3.1 matches packed D24S8 (`OPAQUE_REPLAY.md:7`, `TERRAIN.md:5`). The Phase 1B fixture shadow map is D32_FLOAT (`CONTRACT.md:18`), so it cannot be reused for production comparison. |
| Rasteriser depth bias | Default `0` in the state util (`dx10StateUtils.cpp:121-123`). Whether any shadow pass sets a bias or front-face mode is **unverified**; take it from `frozen::Draw::raster`. |
| Rain / lights | Rain: same typeless D24S8, 1024. Lights: 3072, array slices. Not audited further. |

## 4. Capture bridge and proof gaps

| Gap | Where | Consequence |
|---|---|---|
| Freeze/lens/light/source gated on immediate | `dx10R_Backend_Runtime.h:374-387` (`!shadow &&`); `frozen::capture` rejects non-immediate contexts (`capture.cpp:126`). | No shadow draw can be frozen in place. Per-draw readback in a deferred context cannot work: contents are not observable until `ExecuteCommandList`. |
| `vkproof::select` immediate only | `R_Backend.h:252,257`; `dx10R_Backend_Runtime.h:104,121,183,200`. | Even a frozen immediate-context shadow draw would need the shadow shader wrappers selected on that context, which holds because the same code runs with `context_id == IMM_CTX_ID`. A deferred draw never has a recorded selection. |
| `vkproof::invalidate()` on submit | `R_Backend.h:587`. | Clears the recorded selection after each `ExecuteCommandList`; harmless for one-draw capture, wrong for a multi-draw cascade replayed afterwards (selection must be taken per draw). |
| Snapshot omits constants and textures | `r4_snapshot.cpp:~215` comment: "Retention does not freeze resource contents or constants". | Snapshots cannot reconstruct the VS cbuffer or the aref SRV; they are not a replacement for `frozen::capture`. |
| Per-view overwrite | PiP and main share `rt_smap_sun_cascade[0..2]`. | After PiP cascade c is accumulated, main cascade c overwrites it. A post-frame readback sees only main; readback must occur per cascade right after `submit()` (the existing `r4attach::dsv` point, `render_phase_sun.cpp:477`). |
| Sun-cascade DSV contexts | `pZRT[context_id]` set per context (`dx10SH_RT.cpp:199,253-256`). | Whether `pZRT[IMM_CTX_ID]` exists for the cascade targets is **unverified**; check `:195-200` before rendering a cascade on the immediate context. |

## 5. Recommendations (minimal real path)

### R1 — Reference first, using what exists (CPU, ~no engine change)

Use `-r4_attach` `R4ATTACH hash … sun0|sun1|sun2` (`r4_attachment.h`, `render_phase_sun.cpp:477`) and `-r4_twin` as the D3D11 whole-map reference per launch. Do this before any new capture code, to learn whether PiP and main shadow maps are deterministic across launches (the Phase 1A rule that cross-launch hashes differ even in A/A applies, `COVERAGE.md:25`).

### R2 — One new opt-in immediate-context shadow freeze (smallest real capture)

Add a mode (suggest `-r4_freeze_shadow`, exclusive with the other `r4freeze` modes in `r4freeze::configure`, `r4_freeze_bridge.cpp:~153`) that freezes the first N eligible draws of one chosen cascade, `OGSR_FREEZE_COUNT` ≤ 8, with `OGSR_FREEZE_PATH` and an `OGSR_FREEZE_CASCADE` selector. Required changes:

1. **Render the chosen cascade on the immediate context** for the selected frame and view. In `render_sun::render` (`render_phase_sun.cpp:354`), for the selected cascade run the same `phase_smap_direct`, `r_dsgraph_render_graph(0)` sequence against `get_imm_context()` instead of the deferred context, MT sun disabled for that frame. The dsgraph's `mapNormalPasses` must be moved or rebuilt for the immediate dsgraph, which is the real work. This is the **only** way to satisfy `frozen::capture`'s immediate-context rule without redesigning the capture.
2. Change the `!shadow` guards at `dx10R_Backend_Runtime.h:374-387` to pass when `context_id == IMM_CTX_ID` for a new `r4draw::shadowCandidate(frame, cascade, ordinal)`. Because the shadow draw is then an immediate-context draw, `shadow` (defined as `context_id != IMM_CTX_ID`, `:337`) is false and `freezeCandidate` already fires if `r4draw` is in a graph with `scopeCount` logic extended. Keep leaf selection by `r4draw::leaf` (the immediate branch in `r__dsgraph_render.cpp:89`).
3. Extend `r4draw::graph` / `scopeCount` bookkeeping (`r4_draw_capture.cpp:192-196,240`): the current model is exactly 4 scopes (PiP static/dynamic, main static/dynamic). Add a separate shadow scope counter rather than overloading it, so the existing opaque and lens modes are unchanged.
4. `vkproof::active()` / `snapshot` then works unchanged because shader selection is recorded on the immediate context.
5. Read `depthBefore` = cleared value 1.0 plus stencil 0 and `depthAfter` per draw through the existing consecutive-draw path; replay with `replay11.cpp` for the D3D11 reference.

Rejected alternative: reconstructing draws from `r4snapshot` plus a post-submit readback. It lacks per-draw constants, SRVs and per-draw depth state, so the Vulkan result could be compared only on the final map and could not localise a failure.

Alternative if R2 step 1 proves too invasive: extend `r4_casters` to also record, for the selected cascade, the per-draw VS constant buffer bytes and PS SRV identities at `CBackend::Render` time, then replay in D3D11 from a standalone tool against the final-map hash. This would not give per-draw depth contents. Pick it only if the lead accepts final-map-only evidence.

### R3 — Vulkan side

* New `tools/vulkan_research/run_shadow_vk.ps1` and a `nativevk` shadow executable modelled on `opaque.cpp` / `opaque_state.h`, reading the same `draw.bin` plus `.provenance` sidecar. Use `VK_FORMAT_D24_UNORM_S8_UINT` (or packed readback identical to Phase 3.1), no colour attachment, `dynamic rendering` depth-only, with `rasterizerDiscardEnable` false and an empty fragment output for `dumb`. Add the aref variant (alpha test with sampler) as a second archive; keep it separate from the first gate.
* Reuse `lower_*.py` only if the shadow VS differs from the opaque VS arithmetic; the first draw to try is `shadow_direct_base.vs` + `dumb.ps`, which has no TEXCOORD path.
* Keep the original failure cases from Phase 3.1: skipped-draw control, wrong-permutation control, stale-provenance control, unfused vs fused transform variant. A shadow VS is a single `mul(m_WVP, P)`, so the fused-multiply difference found in `OPAQUE_REPLAY.md` is the first thing to re-check.
* The comparison unit is the D24S8 byte image of the cascade. Use depth-write exactness (the Phase 3.1 standard) first, not a tolerance.

### R4 — What to leave out of 3.2

Rain, lights, grass/details, trees (instanced), dynamic (matrix) casters, frustum culling and `-r4_bounds`. Preserve their fallback counts from `R4CAST fallback` (existing) as an inventory, as Phase 1A did.

## 6. Open items for the lead (cannot be settled offline)

* Whether `pZRT[IMM_CTX_ID]` exists for `rt_smap_sun_cascade` (check `dx10SH_RT.cpp:195-200`, **unverified**).
* Cost of moving a cascade's `mapNormalPasses` onto the immediate dsgraph versus a smaller capture-time duplicate; needs a short spike.
* Whether `shadow_direct_base.vs` positions are float or decompressed in the VS (`I.P` is `float4 POSITION` in source; the vertex layout and any scale constants in `m_WVP` are **unverified**).
* Rasteriser state for shadow passes (bias, cull) — read from `frozen::Draw::raster` on first capture.
* Any live capture needs the shared test lock and the D: install; none was run here.

## Lead verification and implementation direction

GPT-6.3 Astra (Codex, medium) · 13 December 2026

Ran `python -B tools/vulkan_research/audit_shadow.py E:/Build/r4-p2-twin-b519d0340` against the [DX12 evidence ledger](../evidence/2026-12-12-twin.csv). All seven log and seven CSV hashes matched. The inherited twin parser verified all 14 attachments in each of six normal runs, including 36 sun maps. Each view used two 2048² maps and one 1024² map with resource format 44. Every normal comparison was exact. The F64 parser stops at the first colour mismatch, so the audit separately requires all pixels to differ on each of the six shadow maps in F64. This is a D3D11 same-context duplicate reference only.

Before moving geometry to another context, investigate recording CopyResource before and after the selected indexed draw on the existing deferred context, then mapping the copies on the immediate context after submit. The twin implementation already records resource copies in that stream. Capturing the active fixed state, constant buffers and wrapper provenance still requires per-context instrumentation. Post-submit queries of the immediate context cannot recover those bindings. Preserve the existing cascade submission order and require a positive depth delta. A depth-only copy without a replayable draw is insufficient.
