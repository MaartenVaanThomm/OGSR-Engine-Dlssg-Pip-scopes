# PiP scope optimization: brainstorm board (phase 2)

Append-only. Each entry is headed `## R<round> - <model>`. The coordinator wrote the brief below; plan: [../SCOPE_OPTIMIZATION_PLAN.md](../SCOPE_OPTIMIZATION_PLAN.md), section "Phase 2".

## Brief

### Goal

Reduce the frame-time cost of the PiP scope pass (`CRender::RenderPipScopePass`, `ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp:426`). Cost = mean frame time with PiP on - mean frame time with PiP off, same exe, same save, same view. **Target: cost <= 2.37 ms (baseline 3.39 ms, -30%).** The verdict threshold between two runs is ~0.30 ms; run-to-run noise of the cost is ~0.15 ms.

### Measured baseline (2026-12-10)

Fixed view: Cordon village, AK-74 + PSO, aimed at an NPC with houses and trees behind; 2560x1440; v-sync, fps lock and DLSS-G off; 6 x 20 s interleaved segments (off/on). Full section: `docs/SCOPE_PROFILING_REPORT.md`, "Fixed-camera baseline (phase 1)".

| PiP | Avg FPS | 1% low | Frame mean / p95 |
|---|---:|---:|---:|
| off | 155.2 | 126.9 | 6.44 / 6.97 ms |
| on | 101.7 | 75.5 | 9.83 / 10.50 ms |
| cost | | | **3.39 ms** |

Tracy means, ms (`pip_*` = PiP pass only; CPU = main thread):

| Part | PiP pass | Main pass |
|---|---:|---:|
| whole pass CPU (`pip_scope_pass`) | 2.99 | - |
| whole pass GPU (`pip_render`) | 3.76 | `Render` 5.56 |
| G-buffer CPU / GPU | 1.17 / 0.81 | 1.09 / 1.14 |
| lights CPU / GPU | 1.15 / 1.24 | 0.53 / 0.48 |
| shadowed lights CPU | 1.11 (shadow-map generation 0.88, accumulation 0.22) | 0.49 (0.41, 0.08) |
| sun CPU | 0.29 | 0.31 |
| scene part 1 CPU | 0.11 | 0.17 |
| combine CPU / GPU | 0.15 / 0.61 | 0.34 / 3.11 |

Findings so far (not conclusions):

1. Lighting is the largest PiP part, 2-2.5x the main pass for a much smaller view. Either the PiP pass re-renders shadow maps the main pass already rendered this frame, or more shadowed lights pass the PiP frustum. No per-pass light count exists yet.
2. PiP G-buffer CPU about equals the main pass despite the narrow FOV: draw submission, not pixels, dominates.
3. PiP GPU (3.76) > PiP CPU (2.99): PiP-on frames are likely GPU-bound, so CPU-only savings may show less in frame time than GPU savings.

Settings in the test install (`E:\Gry\OGSR-GA\_appdata_\user_ogsr.ltx`, relevant part): `r_3dss_pip_res_scale 1.`, `r_3dss_pip_details 1`, `r_3dss_pip_share_sun 0`, `r_3dss_pip_share_rain 0`, `r_3dss_pip_scissor 1`, `r_3dss_pip_smaa 0`, `r_3dss_pip_3d_body 1`, `r2_sun_quality st_opt_low`. Cvar defaults: `ogsr_engine/Layers/xrRender/xrRender_console.cpp:92-126`, registration from `:1009`.

### Code path (start here)

- `CRender::RenderPipScopePass` `r2_R_calculate.cpp:426-590`: FOV / res-scale setup `:477-487`, scissor + culling frustum `:489-500`, render-thread sync + `ClearState()` + `cleanup_contexts()` before (`:511-514`) and after (`:555-558`) the inner scene, inner render `:545-553`, sun-shadow sharing `:561`. Called from `:602`.
- `CRender::Calculate` `r2_R_calculate.cpp:613-`: `reuse_pip_sun` `:644-670`, `reuse_pip_rain` `:676`.
- `CRender::Render` `ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp:268-`; PiP branches at `:173, 259, 305-315, 393, 418-420, 467-538, 592` (all `m_bRenderingPipScope`).
- Lights: `r2_R_lights.cpp` `render_lights_shadowed_one` `:26`, `render_lights_shadowed` `:116`, `render_lights` `:319`; PiP branches `:33, 72, 94, 120, 142, 151, 256, 284, 339, 358`.
- Combine: `r4_rendertarget_phase_combine.cpp:223-263` (PiP branch).
- Tracy zone helpers: `pip_tracy_zones.h`.
- Architecture overview: `docs/ARCHITECTURE.md` (PiP render path section).

### Constraints

- No visible change in the scope image for anything that would be default-on. Visible changes are allowed only as opt-in.
- D3D11 render path only (`xrRenderPC_R4`); the DLSS-G bridge stays untouched; no shader-model upgrade.
- Keep the semantics of `r_3dss_pip_share_*` and the other existing `r_3dss_pip_*` cvars.
- Each optimization becomes one console cvar `r_3dss_pip_opt_<name>` so it can be toggled and measured on its own.
- Phase 3 workers are mid-tier models: prefer ideas with a clear, bounded code change.

Candidate directions (seeds, not conclusions): render-thread sync points run twice per PiP frame; shadowed local lights in PiP (skip, cap, distance cull, reuse the main view's shadow maps); `share_sun` / `share_rain` / `details` defaults; post effects in the PiP combine the lens cannot show; static submission cost under the tight PiP frustum (LOD thresholds at the magnified FOV); temporal amortization (opt-in only, visible).

### Round format

**Round 1 (independent):** up to 8 ideas. Per idea:

- **Name** (short, becomes the cvar suffix)
- **Mechanism**: what changes and why it saves time
- **Code**: `path:line` of the change, checked in the code
- **Saving**: expected CPU and GPU ms, and which measured number above it relies on
- **Visual risk**: none / low / visible (opt-in only)
- **Measure**: how phase 4 shows it worked (bench cost, Tracy zone)
- **Effort**: S / M / L

Then one short paragraph: which 2-3 ideas you would do first and why.

**Round 2 (cross-review):** read the other model's round 1 entry, check its claims against the code, and mark each idea **keep / drop / merge (with which)** with a one-line reason. Add at most 2 new ideas in the round 1 format.

**Round 3:** coordinator synthesis (ranked backlog with cvar names and owners). No round 4: disagreements the code cannot settle become a phase 3 measurement.

Rules for models: read code, don't edit it. Cite `path:line` you actually read. Say "unverified" for anything you could not check in the code. No marketing language.


## R1 - gpt-6.2-astra

Each name takes the prefix `r_3dss_pip_opt_`. Savings are unverified estimates in ms per PiP-on frame. CPU and GPU intervals overlap. For every toggle, repeat the brief's interleaved benchmark and compare the change in on-minus-off cost against 0.30 ms. The Tracy zones below can resolve smaller effects.

- **Name** `cull_light_faces`
- **Mechanism** A selected shadowed point exports six omniparts. Before atlas packing, reject individual faces whose receiver volume lies wholly outside one PiP projection plane. Bound the actual sphere-part mesh in light-local space and transform its bounds by the same matrix used for accumulation. Use the full PiP projection and an outward tolerance. Retain all off-camera casters for each surviving face. Start with standard nonvolumetric lights.
- **Code** `ogsr_engine/Layers/xrRender/light.cpp:435`, `:465` export all faces, and `:291` scales their volume. `ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_accum_omnipart_geom.cpp:15` supplies the vertices. `ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_draw_volume.cpp:23` draws them. Filter at `ogsr_engine/Layers/xrRenderPC_R4/r2_R_lights.cpp:138` before size optimization and the caster walk at `:46`.
- **Saving** CPU 0–0.35, GPU 0–0.40, assuming up to roughly a third of the 0.88 ms shadow generation CPU and 1.24 ms lighting GPU belong to rejectable faces. Baseline face mix is unverified.
- **Visual risk** Low. Repacking the atlas or changing accumulation order can affect pixels. Gate default-on on lens comparisons at seams, grazing angles and with the camera inside a light.
- **Measure** Plot input, rejected and submitted faces against `pip_rl_shadowmap_gen` and `pip_rr_gpu_lights`. The existing `pip_rl_shadowed_lights` plot at `r2_R_lights.cpp:122` counts package entries before filtering and executes only for nonempty shadow packages (`:323`).
- **Effort** M

- **Name** `tonemap_copy`
- **Mechanism** For equal-size scope output with heatvision and scope SMAA inactive, leave the tonemapped image in scene scratch. Bind scratch with the same depth target for PiP bullets and copy scratch directly into the scope texture. This removes one full-surface copy and retains the original contents outside the scissor. Keep the existing path if a bullet material samples scratch or requires generic0 to contain the tonemapped result. Modded bullet-material compatibility is unverified.
- **Code** `ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:216` writes scratch, `:217` copies it, `:225` handles heatvision, `:231` binds the bullet destination, `:242` gates SMAA, and `:253` copies to scope. `ogsr_engine/xrGame/Level.cpp:441` dispatches the bullet renderer. The next view clears generic0 at `ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp:340`.
- **Saving** CPU 0–0.01, GPU 0–0.15 out of combine's 0.15 CPU / 0.61 GPU. At 2560×1440, one RGBA16F copy reads and writes 28.1 MiB each before compression (`ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget.cpp:237`). Eligible-frame fraction and effective copy bandwidth are unverified.
- **Visual risk** Low. Require identical scope pixels including tracer frames and check the following main view.
- **Measure** Count fast-path frames, verify one fewer CopyResource in a GPU capture and compare `pip_rr_gpu_combine`. Exercise all fallback branches.
- **Effort** S

- **Name** `point_shadows_off`
- **Mechanism** During PiP export only, route a standard shadowed nonvolumetric point light to point accumulation once. Select the unshadowed accumulation shader explicitly for this case. Preserve the parent's shadow flag for the main pass. Keep volumetric and custom-material lights on their current paths.
- **Code** `ogsr_engine/Layers/xrRender/light.cpp:419`, `:425`, `:454`, `:478` identify the export fork, face materials and point destination. `ogsr_engine/Layers/xrRenderPC_R4/r2_R_lights.cpp:261`, `:305`, `:341` show map generation, spot accumulation and point accumulation. `ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_accum_point.cpp:69` checks the shadow flag inside point accumulation.
- **Saving** CPU 0–0.75, GPU 0–0.85 against 1.11 ms shadowed lighting CPU and 1.24 ms total lighting GPU. Upper estimates require eligible points to dominate. Savings overlap with face culling.
- **Visual risk** Visible (opt-in only). Occluded receivers can brighten, particularly indoors.
- **Measure** Count converted parents, rendered faces and point draws. Compare `pip_rl_shadowmap_gen` and `pip_rr_gpu_lights` in the benchmark and a point-lit interior. Verify main-view lighting with the toggle active.
- **Effort** S

- **Name** `static_lod_bias`
- **Mechanism** Multiply both static hierarchy SSA LOD crossover thresholds by a PiP-only factor (1 = current behavior). Apply locally inside normal-phase static traversal. This lets distant geometry with an authored LOD render its proxy sooner while preserving the original transition band ratio.
- **Code** `ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp:625` scales screen area by FOV and `:630` sets the crossover thresholds. `ogsr_engine/Layers/xrRender/r__dsgraph_build.cpp:544`, `:548`, `:554` select the proxy and children. `ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp:377` submits static geometry and `:417` draws queued LODs. Apply the multiplier consistently to other static traversal variants using these tests.
- **Saving** CPU 0–0.25, GPU 0–0.15 against 1.17 / 0.81 ms G-buffer. The proportion of Cordon submissions with usable proxies is unverified. More proxies can move time to scene part 1.
- **Visual risk** Visible (opt-in only). Magnification exposes tree silhouette transitions.
- **Measure** Sweep 1×, 2× and 4×. Count full-detail static draws and proxy draws, compare G-buffer plus scene part 1, and inspect foliage while panning.
- **Effort** S

Start with `cull_light_faces` and count eligible faces in the fixed save. That count also bounds the opportunity for `point_shadows_off`, the first quality tradeoff to test if points dominate. Run `tonemap_copy` independently because its bandwidth saving can combine with either lighting change.

## R1 - gemini-4-neon

Note on baseline GPU budget: `pip_render` is 3.76 ms GPU, of which instrumented GPU zones account for 2.66 ms (`pip_rr_gpu_gbuffer` 0.81 + `pip_rr_gpu_lights` 1.24 + `pip_rr_gpu_combine` 0.61); the remaining 1.10 ms is unzoned GPU work inside `CRender::Render()` (`rr_sky`, `phase_scene_prepare` clears, `rr_scene_part1` LODs + `Details`, `rr_copy_zbuffer`, `rr_wallmarks`, `rr_rain`, `rr_sun` 3 cascades + accum, `rr_emissive`; exact split among these is unverified). Also unverified: exact per-pass shadowed light count in the fixed view (Tracy plots `pip_rl_shadowed_lights` / `rl_shadowed_lights` are present at `r2_R_lights.cpp:120-129` but not yet reported in `BOARD.md`).

---

### 1. `light_cull`

- **Name**: `light_cull` (`r_3dss_pip_opt_light_cull`)
- **Mechanism**: Fix three visibility bypasses that make PiP lighting cost 2–2.6x the main pass (1.15 ms CPU / 1.24 ms GPU vs 0.53 / 0.48 ms):
  1. **Frustum-cull `OMNIPART` faces**: `light::export_to()` pushes all 6 cubemap faces (`omnipart[0..5]`) of every shadowed `POINT` light into `package.v_shadowed` without testing each face against `ViewBase`. Each `omnipart[f]` already updates `spatial.sphere` in `set_position`/`set_rotation`/`set_range` (`light.cpp:183-191, 439-446`). In the main pass, HW occlusion queries (`light_vis.cpp:62`) cull off-cone/occluded faces (`vis.visible = false`); in PiP, `vis.visible` is ignored, so all 6 faces render shadow maps and accumulate even when 3–5 faces lie outside the narrow PiP cone. Testing `RImplementation.ViewBase.testSphere_dirty(L->spatial.sphere.P, L->spatial.sphere.R)` during PiP drops off-cone faces before shadow-map packing.
  2. **Reuse main-pass `L->vis.visible` for occluded lights**: In `render_lights_shadowed` and `render_lights`, PiP ignores `L->vis.visible` unconditionally (`!m_bRenderingPipScope && !L->vis.visible`). Because the main pass tests visibility from the exact same `Device.vCameraPosition` over a wider frustum that encloses the PiP cone, any light that the main pass tested (`vis.frame2test >= Device.dwFrame`) and proved occluded (`!vis.visible`) is also occluded in PiP. To guard against `cullfragments = 4` (`light_vis.cpp:13`) culling a tiny unoccluded far light at 68° that projects larger at ~17°, only trust `!L->vis.visible` when the light's bounding sphere covers well above 4 pixels in the main view (e.g., `spatial.sphere.R / vis.distance > threshold`). Newly exported far lights that main never tested default to `vis.visible = true` (`light.cpp:41`).
  3. **Read-only `smapvis` caster culling in PiP**: Static shadowed lights skip `L->svis[ctx].begin()` in PiP, losing the invisible-caster list already solved by the main pass. Calling `L->svis[dsgraph.context_id].mark_invisible()` (made public/read-only, no state mutation, no occq queries) before `build_subspace` (`marker++` at `r__dsgraph_build.cpp:664`) culls already-known invisible shadow casters for free.
- **Code**:
  - `ogsr_engine/Layers/xrRender/light.cpp:183-191, 423-467` (frustum-test `omnipart[f]->spatial.sphere` against `RImplementation.ViewBase` when `IsRenderingPipScope()`)
  - `ogsr_engine/Layers/xrRenderPC_R4/r2_R_lights.cpp:33-36, 142-146, 339, 358` (check `L->vis.visible` with main-pass projected-size guard; call read-only `mark_invisible()` in PiP)
  - `ogsr_engine/Layers/xrRenderPC_R4/light_smapvis.h:28`, `light_smapvis.cpp:151-162` (expose read-only `mark_invisible()`)
  - `ogsr_engine/Layers/xrRender/xrRender_console.cpp:92-126, 1009-1015` (cvar)
- **Saving**: Expected **0.45–0.75 ms CPU** and **0.55–0.85 ms GPU**, relying on PiP `lights` = 1.15 ms CPU / 1.24 ms GPU (`rl_shadowmap_gen` 0.88 ms, `rl_shadowed_accum` 0.22 ms) vs main `lights` = 0.53 ms CPU / 0.48 ms GPU (`rl_shadowmap_gen` 0.41 ms, `rl_shadowed_accum` 0.08 ms). Exact ratio of `POINT` vs `SPOT` lights in the Cordon view is unverified.
- **Visual risk**: **low** — `OMNIPART` frustum culling and read-only `smapvis` have no visual risk; reusing main-pass `!vis.visible` carries low risk only for tiny distant lights near `cullfragments = 4`, mitigated by the projected-radius guard (or can be split/gated if needed).
- **Measure**: Bench PiP cost drops ~0.55–0.85 ms; Tracy `pip_rr_lights`, `pip_rl_shadowmap_gen`, `pip_rl_shadowed_accum`, `pip_rr_gpu_lights` drop toward or below main-pass values; `pip_rl_shadowed_lights` plot drops.
- **Effort**: **S**

---

### 2. `share_light_smap`

- **Name**: `share_light_smap` (`r_3dss_pip_opt_share_light_smap`)
- **Mechanism**: Reuse local-light shadow maps already rendered during the PiP pass in the main pass on the same frame.
  - `CRender::Calculate` runs `RenderPipScopePass()` immediately before main `CalculateInternal()`/`Render()` on the same `Device.dwFrame` (`r2_R_calculate.cpp:602-603`).
  - `light::optimize_smap_size()` (`light.cpp:302-395`) depends only on `Device.vCameraPosition`, `spatial.sphere`, `range`, `color`, and `cone` — it has **zero dependency on `Device.fFOV`**. Thus `X.S.view`, `X.S.project`, `X.S.combine`, and `X.S.size` are identical between PiP and main.
  - `rt_smap_lights` is a `Texture2DArray` of `R__NUM_CONTEXTS` slices at `o.lights_smapsize` (default 3072×3072, `xrRender_console.cpp:19`) and nothing outside `render_lights_shadowed` touches it (`r4_rendertarget.cpp:351`, `r4_rendertarget_phase_smap_S.cpp:3-28`).
  - At the end of each batch in PiP `render_lights_shadowed` (`r2_R_lights.cpp:270-290`), stamp every light in `L_spot_s` with `pip_smap_frame = Device.dwFrame` and `pip_smap_batch = last_pip_batch_id` (incremented per batch so only lights still intact in `rt_smap_lights` after PiP's final batch are valid).
  - In main's `render_lights_shadowed`, **before** calling `optimize_smap_size()` (which zeroes `X.S.posX/posY` at `light.cpp:334-335`) and **before** `phase_smap_spot_clear`, partition `source` into `reused` (`pip_smap_frame == Device.dwFrame && pip_smap_batch == last_pip_batch_id`) and `remaining`. Accumulate `reused` immediately from `rt_smap_lights` using their preserved `vis.smap_ID` and `X.S.*` (skipping `Lights_LastFrame` push for them on reused frames), then run normal clear + shadow-map gen + accumulation only on `remaining`.
- **Code**:
  - `ogsr_engine/Layers/xrRender/light.h:64-91` (add `u32 pip_smap_frame{}; u32 pip_smap_batch{};`)
  - `ogsr_engine/Layers/xrRenderPC_R4/r2_R_lights.cpp:138-157, 174-316` (stamp final-batch PiP lights; in main pass, pre-accumulate matching lights before clearing `rt_smap_lights`)
  - `ogsr_engine/Layers/xrRender/xrRender_console.cpp:92-126, 1009-1015` (cvar)
- **Saving**: Expected **0.20–0.38 ms CPU** and **0.25–0.42 ms GPU** saved from the **main pass while PiP is on** (directly reducing `frame_on - frame_off` cost), relying on main `rl_shadowmap_gen` = 0.41 ms CPU and main `rr_gpu_lights` = 0.48 ms GPU. Fraction of main shadowed lights that overlap PiP's cone in the Cordon view is unverified; savings scale with that overlap and require PiP lights to fit in 1 batch (expected once `light_cull` is on).
- **Visual risk**: **none** — identical light frustum, resolution, and frame; PiP's shadow casters are a superset of main's (or identical with `smap_main_lod`).
- **Measure**: Bench PiP cost drops ~0.25–0.42 ms; Tracy **main-pass** `rl_shadowmap_gen` and `rr_gpu_lights` drop during PiP-on segments compared to PiP-off segments (while `pip_*` zones stay unchanged).
- **Effort**: **M**

---

### 3. `tight_lens_bounds`

- **Name**: `tight_lens_bounds` (`r_3dss_pip_opt_tight_lens_bounds`)
- **Mechanism**: Replace the oversized hardcoded PiP scissor rect and culling frustum heuristic with the actual projected screen-space bounds of the 3D scope lens.
  - Currently, `r2_R_calculate.cpp:492-509` computes `base_hy = 0.17 * ls + 0.13` and `base_hx = base_hy * fASPECT + 0.06`. At defaults (`ls = 1.85`, `rs = 1.0`, `hud_fov = 55`, `fASPECT = 0.5625`), this produces `sc_hy = 0.4745` (**94.9% of screen height**) and `sc_hx = 0.340` (**68.0% of screen width**), scissoring **64.5% of the 2560×1440 screen**, and builds `ViewBase` at `base_hy * 2.2 = 97.8%` vertical × `68.2%` horizontal of full PiP FOV (`:526-533`).
  - In the baseline screenshot (`docs/optimization/screens/baseline_seg3.jpg`), the actual PSO glass spans only ~34% height × ~19% width (~6.5% bounding area, ~5.1% circular area). For true optical zoom (`s3ds_pip_params.y > 1.5`), `3dss_reticle_pso.ps:1034-1050` samples `scope_tc = (screen_tc - 0.5) * pip_res_scale + 0.5` plus minor rim refraction/chroma (~1–2% UV).
  - During the main pass, `PipEyecup_OnLensInserted(pVisual, xform)` (`r__dsgraph_build.cpp:248`, `SkeletonX.cpp:1627-1665`) already has the lens visual and transform (and `PEC_C`/`PEC_A`/`PEC_T` give exact HUD view-space center and scaled radius `K * R * fit` matching `3dss_reticle.gs:62-66`; for non-eyecup lenses, `xform * vis.sphere` scaled by `K * 1.15` gives conservative bounds). Project those bounds through `Device.mView_hud` and `Device.mProject_hud` (`device.h:81-82`) to cache the lens screen UV box `[u_min..u_max, v_min..v_max]` with frame stamp `Device.dwFrame`.
  - On the next frame in `RenderPipScopePass`, when `g_3dss_pip_aim_k >= 0.999f` and the cached box is from `Device.dwFrame - 1`, add a safety pad (e.g., +0.04 UV on each side for 1-frame weapon sway/recoil + rim refraction/chroma; fall back to the existing formula when raising/lowering or on first zoomed frame). Map into PiP RT coords via `(uv - 0.5) * rs + 0.5` for `m_PipScissorRect`, and derive `cull_tan_y` / `cull_tan_x` for `ViewBase` from the padded half-extents (~42% × 27% = **11.3% of screen pixels**, **~5.7x fewer shaded pixels** and **~4–5x smaller `ViewBase` frustum solid angle**).
- **Code**:
  - `ogsr_engine/Layers/xrRender/SkeletonX.cpp:1355-1365, 1627-1665` and `PipEyecup.h:24-40` (record projected lens screen UV bounds from `Device.mView_hud` / `Device.mProject_hud` before the `pec_is_eyecup_scope` early-out so all scopes get bounds)
  - `ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp:489-509, 525-533` (consume cached bounds + safety pad to build `m_PipScissorRect` and `ViewBase`)
  - `ogsr_engine/Layers/xrRender/xrRender_console.cpp:92-126, 1009-1015` (cvar)
- **Saving**: Expected **0.35–0.65 ms CPU** and **0.55–0.95 ms GPU**, relying on PiP G-buffer (1.17 CPU / 0.81 GPU), PiP combine (0.61 GPU, including `combine_1` SSDO/GTAO/fog and `combine_tonemap` — all scissored), PiP lights (1.15 CPU / 1.24 GPU — tighter `ViewBase` culls lights and shrinks light accum pixels), and PiP sun accumulation (scissored in `render_phase_sun.cpp:354-380`). Note: exact fraction of G-buffer GPU and combine GPU that is pixel-bound vs vertex/copy-bound is unverified.
- **Visual risk**: **none** — with a +0.04 UV safety margin (tunable) and automatic fallback during raise/lower (`aim_k < 0.999`) or missing previous-frame bounds; verify rapid flick/recoil and edge dispersion during Phase 4 testing.
- **Measure**: Bench PiP cost drops ~0.55–0.95 ms; Tracy `pip_rr_gbuffer`, `pip_rr_gpu_gbuffer`, `pip_rr_gpu_combine`, `pip_rr_lights`, `pip_rr_gpu_lights`, and `pip_render` all drop.
- **Effort**: **S**

---

### 4. `hom`

- **Name**: `hom` (`r_3dss_pip_opt_hom`)
- **Mechanism**: Re-enable software HOM occlusion culling during PiP by running `HOM.DispatchRender()` once per frame on the main frustum before PiP instead of bypassing HOM in PiP.
  - Currently, `HOM.cpp:290, 327` return `TRUE` whenever `RImplementation.IsRenderingPipScope()`, and `r2_R_calculate.cpp:44-45` skips `HOM.DispatchRender()` in PiP. As a result, static meshes (`r__dsgraph_build.cpp:506, 609`), dynamic objects (`r4_R_render.cpp:222`), portals (`r4_R_render.cpp:118`), and local lights (`r2_R_calculate.cpp:353`) behind Cordon's houses are never occlusion-culled in PiP.
  - Because `RenderPipScopePass()` runs before the main pass while `Device.mFullTransform` still holds the main 68° transform (`saved_full`, `r2_R_calculate.cpp:465`), run `HOM.DispatchRender()` once at the start of `RenderPipScopePass()` (recording `hom_dispatch_frame = Device.dwFrame`) before overwriting `Device.mFullTransform`, and skip `HOM.DispatchRender()` in main's `render_main::calculate_static()` when `hom_dispatch_frame == Device.dwFrame`.
  - Because `HOM`'s `m_xform_01` and 64×64 `Raster` (`occRasterizer.h:5`) correspond to `saved_full` from the exact same `Device.vCameraPosition`, PiP and main safely share both the raster and the per-frame `vis.hom_tested == Device.dwFrame` / `vis.hom_frame` cache (`HOM.cpp:293-317`) with zero extra HOM rasterization cost and no data race (`HOM.DispatchRender()` completes before `CalculateInternal()` launches `ExportLights()` and `calculate_static()`).
- **Code**:
  - `ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp:44-45, 511-524` (call `HOM.DispatchRender()` before PiP overwrites `Device.mFullTransform`, track `hom_dispatch_frame`, skip redundant call in main `calculate_static()`)
  - `ogsr_engine/Layers/xrRender/HOM.cpp:290, 327` (gate the `IsRenderingPipScope()` bypass on `!ps_r_3dss_pip_opt_hom`)
  - `ogsr_engine/Layers/xrRender/xrRender_console.cpp:92-126, 1009-1015` (cvar)
- **Saving**: Expected **0.25–0.50 ms CPU** and **0.20–0.45 ms GPU**, relying on PiP G-buffer (1.17 CPU / 0.81 GPU) and PiP lights (1.15 CPU / 1.24 GPU) in Cordon village (houses in foreground occluding buildings/trees/lights behind). Exact density of `level.hom` occluders in Cordon village is unverified.
- **Visual risk**: **low** — main-view 64×64 HOM has ~1° texels (`occ_dim_0 = 64` at 68° FOV); an object visible only through a <1° gap between two HOM occluder triangles could be culled in PiP (same as it is already culled in the main view). If any pop-in appears on narrow slits, a fallback variant can rasterize a dedicated PiP-frustum HOM buffer without mutating `vis.hom_frame`.
- **Measure**: Bench PiP cost drops ~0.20–0.45 ms; Tracy `pip_rr_gbuffer`, `pip_rr_gpu_gbuffer`, `pip_rr_lights`, `pip_rr_gpu_lights` drop; main-pass `rr_gbuffer` may also slightly drop because `HOM.DispatchRender()` already completed before main's static pass.
- **Effort**: **S**

---

### 5. `combine_trim`

- **Name**: `combine_trim` (`r_3dss_pip_opt_combine_trim`)
- **Mechanism**: Remove dead post-process work and full-screen 2560×1440 `CopyResource` traffic in the PiP combine and depth-copy path:
  1. **Skip dead `phase_bloom` in PiP**: `r4_rendertarget_phase_combine.cpp:202-212` disables scissor, runs `phase_bloom` (writing `rt_Bloom_1`, skipping `phase_luminance` at `r4_rendertarget_phase_bloom.cpp:87`), and re-enables scissor. Verified in `combine.s:36-49` and `combine_tonemap.ps:1-72`: `s_combine->E[2]` (`combine_tonemap`) never reads `rt_Bloom_1` (`$user$bloom1` is only read by `combine_2_naa` at `:386` in the main pass after PiP returns at `:266`, and main runs `phase_bloom` again).
  2. **Eliminate two full-screen RGBA16F copies at tonemap/output**: Currently, `combine_tonemap` writes `rt_Generic_scene_scratch` (`:216`), copies full 2560×1440 `rt_Generic_scene_scratch -> rt_Generic_0` (`:217`, 29.5 MB R + 29.5 MB W), renders `RenderPipBullets` to `rt_Generic_0` (`:231-239`), then copies full 2560×1440 `rt_Generic_0 -> rt_Generic_combine_scope` (`:253`, another 29.5 MB R + 29.5 MB W). When `!need_heatvision && !pip_smaa && same_dims` (the default baseline!), render `combine_tonemap` and `RenderPipBullets` directly into `rt_Generic_combine_scope`, eliminating both copies (118 MB/frame).
  3. **Scissor-clip remaining PiP copies via `CopySubresourceRegion`**: Replace full-screen `CopyResource` at `r4_rendertarget_phase_combine.cpp:102` (`rt_Generic_0 -> rt_Generic_0_temp`) and any fallback PiP copies (`:128, 198, 217, 253`) with `CopySubresourceRegion` bounded to `m_PipScissorRect` (using a `D3D11_BOX` from `m_PipScissorRect`, which multiplies nicely with `tight_lens_bounds`).
  4. **Skip dead `rt_zbuffer` copy in PiP when puddles are inactive**: Verified across all shaders (`effects_water_puddles.s:22`, `temporal_antialiasing.s:8`) and C++ (`RenderTargetPhaseAA.cpp:412, 799`, `r4_rendertarget_phase_combine.cpp:514`): TAA/DLSS/FSR3/DLSS-G never run in PiP, so `rt_zbuffer` (`r4_R_render.cpp:443-451`) is only read in PiP by `s_puddles` when `R2FLAGEXT_SSLR && !fis_zero(Env.wetness_factor) && !current_level_puddles.empty()` (`r4_R_render.cpp:622-636`). Skip the copy otherwise (and clip to `m_PipScissorRect` when wet with puddles).
- **Code**:
  - `ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:102, 128, 198, 202-261` (skip `phase_bloom` in PiP; direct tonemap + bullets to `rt_Generic_combine_scope` on fast path; `CopySubresourceRegion` helper using `m_PipScissorRect`)
  - `ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp:443-451` (guard `rt_zbuffer` copy in PiP on puddles-active, clip to `m_PipScissorRect`)
  - `ogsr_engine/Layers/xrRender/xrRender_console.cpp:92-126, 1009-1015` (cvar)
- **Saving**: Expected **0.03–0.06 ms CPU** and **0.20–0.40 ms GPU**, relying on `pip_rr_gpu_combine` = 0.61 ms GPU (eliminating 4+ full-screen 2560×1440 texture passes/copies ~150–180 MB of VRAM traffic at 2560×1440) plus `rr_copy_zbuffer` inside the 1.10 ms unzoned PiP GPU.
- **Visual risk**: **none** — every skipped or clipped target is provably unread outside `m_PipScissorRect` in PiP.
- **Measure**: Bench PiP cost drops ~0.20–0.40 ms; Tracy `pip_rr_gpu_combine` and `pip_render` drop directly.
- **Effort**: **S**

---

### 6. `smap_main_lod`

- **Name**: `smap_main_lod` (`r_3dss_pip_opt_smap_main_lod`)
- **Mechanism**: Use the main-view FOV (`m_fPipSavedFov`) rather than PiP's narrow `Device.fFOV` for shadow-map caster culling (`r_ssaDISCARD` and `GetDistFromCamera` in `PHASE_SMAP` / `PHASE_SMAP_LIGHTS`).
  - In `CRender::CalculateInternal` (`r2_R_calculate.cpp:625-628`), `fov_factor = _sqr(90.f / Device.fFOV)` inflates `g_fSCREEN` by ~16x for a 4x PSO scope (~17° vs ~68°), making `r_ssaDISCARD` 16x smaller. Likewise, `GetDistFromCamera()` (`r__dsgraph_build.cpp:89-96`) divides distance by `BASE_FOV / Device.fFOV` (~4x smaller).
  - Both thresholds are applied during shadow-map graph building (`r__dsgraph_build.cpp:107-127, 335`) for local lights (`PHASE_SMAP_LIGHTS`, `r2_R_lights.cpp:38-46`) and sun cascades (`PHASE_SMAP`, `render_phase_sun.cpp:233-239`), even though shadow-map texel density (`2048`/`3072`) is **completely independent of camera FOV**!
  - Consequently, PiP shadow maps pull in sub-texel static casters up to 4x farther away than the main pass does. This also severely penalizes `r_3dss_pip_share_sun 1`: `render_phase_sun.cpp:52` builds the 68° main sun cascades while `Device.fFOV` is 17°, over-submitting tiny casters across the entire 68° box.
  - Store `r_ssaDISCARD_smap` computed from `m_fPipSavedFov` during PiP; in `IsValuableToRender` when `sm == true`, use `m_fPipSavedFov` in `GetDistFromCamera`; in `r_dsgraph_insert_static` when `phase != CRender::PHASE_NORMAL`, test against `r_ssaDISCARD_smap`.
- **Code**:
  - `ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp:625-629` (compute `r_ssaDISCARD_smap` using `m_fPipSavedFov` when `m_bRenderingPipScope`)
  - `ogsr_engine/Layers/xrRender/r__dsgraph_build.cpp:89-127, 334-336` (use `m_fPipSavedFov` when `sm == true` in `IsValuableToRender`, and `r_ssaDISCARD_smap` when `phase != CRender::PHASE_NORMAL` in `r_dsgraph_insert_static`)
  - `ogsr_engine/Layers/xrRender/xrRender_console.cpp:92-126, 1009-1015` (cvar)
- **Saving**: Expected **0.15–0.35 ms CPU** and **0.15–0.30 ms GPU** with default `r_3dss_pip_share_sun 0`, relying on `pip_rl_shadowmap_gen` = 0.88 ms CPU, `pip_rr_sun` = 0.29 ms CPU, and shadow-map GPU inside `pip_rr_gpu_lights` (1.24 ms) and the 1.10 ms unzoned PiP GPU. Also removes the caster-inflation penalty when testing `r_3dss_pip_share_sun 1` (which itself eliminates ~0.29 ms CPU + unverified ~0.4–0.7 ms GPU of duplicate sun cascades). Note: exact `opt_static_geom` / `opt_shadow_geom` cvar values in the test `user_ogsr.ltx` are unverified (`r_ssaDISCARD` applies unconditionally).
- **Visual risk**: **none** — shadow-map casters match the exact culling rules used for the main view's identically-sized shadow maps.
- **Measure**: Bench PiP cost drops ~0.15–0.30 ms (and larger when paired with `r_3dss_pip_share_sun 1`); Tracy `pip_rl_shadowmap_gen`, `pip_rr_sun`, `pip_rr_gpu_lights`, and `pip_render` drop.
- **Effort**: **S**

---

### 7. `gbuffer_mrt_trim`

- **Name**: `gbuffer_mrt_trim` (`r_3dss_pip_opt_gbuffer_mrt_trim`)
- **Mechanism**: Unbind and skip clearing unused G-buffer MRTs (`rt_Velocity` always in PiP; `rt_heat` when thermal vision is off) during the PiP pass.
  - Currently, PiP clears and writes 4 G-buffer RTs (`r4_rendertarget_phase_scene.cpp:13-16, 32`) totaling 20 B/px: `rt_Position` (RGBA16F, 8 B/px), `rt_Color` (RGBA8, 4 B/px), `rt_Velocity` (RG16F, 4 B/px), and `rt_heat` (RGBA8, 4 B/px), plus clears/binds `rt_Velocity` in `rr_sky` (`r4_R_render.cpp:341, 343`) and binds `rt_heat` in forward (`r4_rendertarget_phase_combine.cpp:163`).
  - Verified across all shaders and C++: `rt_Velocity` (`$user$velocity`) is only read by TAA, DLSS, FSR3, DLSS-G, and motion blur — none of which run in PiP. `rt_heat` (`$user$heat`) is only read in PiP by `phase_heatvision` when `ps_pnv_mode == 2 || ps_pnv_mode == 3` (`r4_rendertarget_phase_combine.cpp:220-225`); the main-pass `3dss` shader reads main's `rt_heat`, which main overwrites after PiP.
  - In D3D11, binding `nullptr` to trailing RTV slots (`u_setrt` at `r4_rendertarget.cpp:37-40`) causes the OM stage to discard writes to `SV_Target2`/`SV_Target3` with no shader changes needed, cutting PiP G-buffer color write bandwidth by 40% (20 -> 12 B/px) and eliminating 2 full-screen RT clears.
- **Code**:
  - `ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp:341-343` (skip `ClearRT(rt_Velocity)` and pass `nullptr` for slot 1 in PiP sky)
  - `ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_scene.cpp:16, 32` (in PiP: skip `ClearRT(rt_heat)` when `!need_heatvision`; bind `rt_Position, rt_Color, nullptr, need_heatvision ? rt_heat : nullptr`)
  - `ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:163` (pass `nullptr` for `rt_heat` in PiP forward when `!need_heatvision`)
  - `ogsr_engine/Layers/xrRender/xrRender_console.cpp:92-126, 1009-1015` (cvar)
- **Saving**: Expected **~0.01 ms CPU** and **0.12–0.25 ms GPU**, relying on `pip_rr_gpu_gbuffer` = 0.81 ms GPU plus sky/prepare clears inside the 1.10 ms unzoned PiP GPU. Exact GPU ROP-bandwidth fraction of `pip_rr_gpu_gbuffer` (especially after `tight_lens_bounds` shrinks pixel count) is unverified.
- **Visual risk**: **none** — neither unbound target is read during PiP (and `rt_heat` stays bound whenever `ps_pnv_mode == 2 || 3`).
- **Measure**: Bench PiP cost drops ~0.12–0.25 ms; Tracy `pip_rr_gpu_gbuffer` and `pip_render` drop.
- **Effort**: **S**

---

### 8. `lod_bias`

- **Name**: `lod_bias` (`r_3dss_pip_opt_lod_bias`)
- **Mechanism**: Dampen PiP's 16x `g_fSCREEN` inflation (`fov_factor = _sqr(90.f / Device.fFOV)` at `r2_R_calculate.cpp:625-636`) and 4x `GetDistFromCamera()` shrinking (`r__dsgraph_build.cpp:92`, `r4_R_render.cpp:28`) via a configurable blend toward `m_fPipSavedFov` (plus clamping `r_dtex_paralax_range` to main-pass range).
  - At 4x zoom (~17° vs ~68°), `g_fSCREEN` is 16x larger in PiP, which simultaneously:
    1. Shrinks `r_ssaLOD_A`/`r_ssaLOD_B` by 16x -> trees up to 4x farther switch from batched 2-tri `FLOD` billboards to full 3D `MT_TREE_PM`/`MT_TREE_ST` meshes (`r__dsgraph_build.cpp:544-559`), directly driving Finding #2 (PiP G-buffer CPU 1.17 ms > main 1.09 ms; 2026-12-09 trace showed 289 tree + 416 static visual draws per PiP frame).
    2. Shrinks `r_ssaGLOD_start`/`r_ssaGLOD_end` by 16x -> `light::get_LOD()` (`light.cpp:494-503`) lets distant shadowed lights up to 4x farther enter `ExportLights()` (`r2_R_calculate.cpp:346`).
    3. Inflates `r_dtex_paralax_range` linearly by 16x (`:636`) -> forces `SE_R2_NORMAL_HQ` (steep parallax + detail bump) on nearly every static/dynamic object out to the far plane (`r4.cpp:30, 47`), increasing both PS cost and shader-bucket state changes.
  - Using an effective LOD FOV `lerp(Device.fFOV, m_fPipSavedFov, bias)` (float cvar in `[0..1]`, e.g., `0.5` = ~2x linear LOD boost instead of 4x, `1.0` = main-pass LODs) and clamping `r_dtex_paralax_range` to main-pass range reduces tree/static draw calls, HQ shader cost, and distant shadowed lights.
- **Code**:
  - `ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp:624-636` (compute PiP `g_fSCREEN`, `r_ssa*`, and `r_dtex_paralax_range` using blended FOV; clamp `r_dtex_paralax_range` to main-pass value)
  - `ogsr_engine/Layers/xrRender/r__dsgraph_build.cpp:89-96` and `ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp:25-32` (use the same blended FOV in `GetDistFromCamera`)
  - `ogsr_engine/Layers/xrRender/xrRender_console.cpp:92-126, 1009-1015` (cvar)
- **Saving**: Expected **0.30–0.60 ms CPU** and **0.20–0.45 ms GPU** (at `bias = 0.5–1.0`), relying on PiP G-buffer (1.17 CPU / 0.81 GPU) and distant PiP lights (1.15 CPU / 1.24 GPU).
- **Visual risk**: **visible (opt-in only)** — biasing `r_ssaLOD_A/B` keeps distant trees as `FLOD` billboards closer when magnified and fades far local lights earlier. Note: clamping `r_dtex_paralax_range` alone is **low** visual risk (parallax beyond ~50–100 m is sub-pixel even at 4x) and could be separated as default-on if desired.
- **Measure**: Bench PiP cost drops ~0.25–0.50 ms; Tracy `pip_rr_gbuffer`, `pip_rr_gpu_gbuffer`, `dsgraph_render_static`, `render_static_visual_trees`, and `pip_rr_lights` drop.
- **Effort**: **S**

---

### What to do first

Start with **`light_cull`**, **`tight_lens_bounds`**, and **`combine_trim`** (all effort **S**, zero-to-low visual risk, and together they hit the three biggest GPU buckets in the GPU-bound 3.76 ms PiP pass): `light_cull` attacks the single largest hotspot (`pip_rr_gpu_lights` 1.24 ms / `pip_rr_lights` 1.15 ms CPU) by stopping off-cone `OMNIPART` faces and occluded lights from generating shadow maps; `tight_lens_bounds` cuts the PiP scissor area ~5.7x (from 64.5% of screen to ~11.3%) and shrinks the `ViewBase` culling cone ~4–5x across G-buffer, lights, sun accum, and combine simultaneously; and `combine_trim` banks a guaranteed, zero-risk ~0.20–0.40 ms GPU win by removing dead `phase_bloom`, two full-screen 2560×1440 RGBA16F copies, and the unused dry-weather `rt_zbuffer` copy. Combined, those three alone should comfortably exceed the 1.02 ms target (3.39 -> <= 2.37 ms) before even adding **`share_light_smap`**, **`hom`**, or **`smap_main_lod`** (plus evaluating existing `r_3dss_pip_share_sun 1` once `smap_main_lod` removes its over-submission bug).

## R2 - gpt-6.2-astra

Cross-review of Gemini R1. Paths prefixed with `R4/`, `R/` and `shaders/` are relative to `ogsr_engine/Layers/xrRenderPC_R4/`, `ogsr_engine/Layers/xrRender/` and `Game/Resources_SoC_1.0006/gamedata/shaders/r3/`, respectively. All timing estimates and the combined 1.02 ms saving are unverified.

1. **Merge `light_cull` with `cull_light_faces`** for conservative receiver-volume rejection only. At unit range a face corner is 0.827 from the proposed sphere center, outside its 0.707 radius (`R4/du_sphere_part.cpp:9`, `R/light.cpp:188`, `R/light.cpp:291`); PiP precedes main, `frame2test` schedules a future query, and even a large light can expose only four fragments (`R4/r2_R_calculate.cpp:602`, `R4/light_vis.cpp:84`, `R4/light_vis.cpp:95`); `mark_invisible()` writes per-context visual markers and statistics, and equivalence of the cached caster set is unverified (`R4/light_smapvis.cpp:156`, `R4/light_smapvis.cpp:161`).
2. **Drop `share_light_smap` as proposed.** Final-batch slice tracking can preserve atlas data across clears, but grass caster inclusion tests the current `ViewBase`, and static caster selection uses FOV-dependent SSA; even a PiP map with extra casters can darken the main view. Matching the light matrix and tile size establishes neither caster nor image equivalence (`R4/r2_R_lights.cpp:13`, `R4/r2_R_lights.cpp:65`, `R4/r2_R_lights.cpp:261`, `R4/r2_R_calculate.cpp:628`, `R/r__dsgraph_build.cpp:335`).
3. **Keep `tight_lens_bounds` as a measured prototype.** The stated settled inputs do yield 94.9% height × 68.0% width ≈ 64.5% area, but effective scale can vary by weapon; the screenshot supports a much smaller glass footprint, while 11.3% is a proposed rectangle and 5.7× is an area ratio. Derive bounds for current-frame samples, including bezel reflections and reticle-specific UV shifts, before enabling by default; coverage from last frame plus 0.04 UV is unverified (`R4/r2_R_calculate.cpp:490`–509, `ogsr_engine/xrGame/Weapon.cpp:2515`, `shaders/3dss_reticle_pso.ps:627`, `shaders/3dss_reticle_pso.ps:1055`).
4. **Keep `hom` as opt-in pending visibility comparisons.** Dispatch synchronously constructs a raster from the active transform, so building once under the restored main-camera transform is feasible after synchronizing outstanding work; moving it from the static worker adds critical-path work, and the shared per-visual cache can carry a PiP test into main. Compare both views through narrow openings and time the entire frame (`R4/r2_R_calculate.cpp:40`, `R4/r2_R_calculate.cpp:511`, `R/HOM.cpp:220`–224, `R/HOM.cpp:293`–315).
5. **Merge `combine_trim` with `tonemap_copy` for the output-copy change.** Keep the stock 256² bloom skip and dry/no-puddle depth-copy skip as independently measurable toggles: PiP skips luminance, main overwrites bloom with blending disabled, and the stock puddle shader reads copied depth (`R4/r2_types.h:117`, `R4/r4_rendertarget_phase_bloom.cpp:87`, `shaders/bloom_filter.s:5`, `shaders/combine.s:43`, `R4/r4_R_render.cpp:449`, `R4/r4_R_render.cpp:625`, `shaders/water_puddles.ps:148`). Keep the full depth copy when needed; blanket scissor-clipped copies and direct-to-scope output leave different pixels outside the rectangle, with wet SSR, distortion, resizing and offset lens reads to account for (`R4/r4_rendertarget_phase_combine.cpp:114`, `:197`, `:216`, `:247`–259, `shaders/3dss_reticle_pso.ps:627`); equivalence for custom materials is unverified.
6. **Keep `smap_main_lod` as an opt-in caster-quality setting.** The installed test config has both geometry optimization switches at zero (`E:/Gry/OGSR-GA/_appdata_/user_ogsr.ltx:66`–67), so the distance cutoff buys nothing there; SSA discard still applies to dynamic and static insertion, and switching thresholds can remove a shadow visible through the scope or in the main view with shared sun (`R/r__dsgraph_build.cpp:103`, `:109`, `:219`, `:335`, `R4/r2_R_calculate.cpp:628`, `R4/render_phase_sun.cpp:52`).
7. **Keep `gbuffer_mrt_trim` for the stock PiP path.** Omit velocity and omit heat only outside thermal modes, covering the sky clear/bind, G-buffer and forward bind; main clears again, and the PiP branch returns before temporal output. The nominal 20 → 12 B/pixel reduction applies to bound G-buffer color formats; actual GPU traffic and time saved are unverified (`R4/r4_R_render.cpp:341`–343, `R4/r4_rendertarget_phase_scene.cpp:16`, `:32`, `R4/r4_rendertarget_phase_combine.cpp:163`, `:220`, `:266`, `R4/r4_rendertarget.cpp:230`, `:234`, `:277`, `:285`).
8. **Merge `lod_bias` with `static_lod_bias` for opt-in static proxy transitions.** Keep the first benchmark limited to the two static thresholds: changing the shared screen factor also changes discard, shadowed-light fade and HQ material selection, so a timing delta from the broad knob cannot identify a tree-LOD saving (`R4/r2_R_calculate.cpp:625`–636, `R/r__dsgraph_build.cpp:548`, `R/light.cpp:496`–501, `R4/r4.cpp:47`).

No new ideas.

## R2 - gemini-4-neon

### Cross-review of `R1 - gpt-6.2-astra`

- **`cull_light_faces`** — **merge (with `light_cull`)**: All citations verified (`light.cpp:291-296, 435, 465`, `r4_rendertarget_accum_omnipart_geom.cpp:15`, `r4_rendertarget_draw_volume.cpp:23`, `r2_R_lights.cpp:46, 122, 138, 323`), and per-face rejection is artifact-free because each `OMNIPART` only shades pixels inside its `du_sphere_part` volume (`r4_rendertarget_accum_spot.cpp:25-35, 143`); crucially, its mesh-bound check catches a real corner under-bound in `light_cull`'s `spatial.sphere` check (`light.cpp:4, 188-190` uses `RSQRTDIV2 = 0.7071*range`, while `du_sphere_part.cpp:9` corners at `{±0.57735}*range` sit `0.8267*range` from `spatial.sphere.P`), so adopt exact `du_sphere_part` bounds (axis-aligned via `cmDir`/`cmNorm` at `light.cpp:398-399`) inside `light_cull`'s broader culling pass (baseline point-vs-spot face mix remains unverified, so its 0–0.35 CPU / 0–0.40 GPU range is appropriately conservative).
- **`tonemap_copy`** — **merge (with `combine_trim`)**: Citations and 28.125 MiB RGBA16F size verified (`r4_rendertarget_phase_combine.cpp:216-217, 225, 231, 242, 249-253`, `r4_rendertarget.cpp:237, 295`, `Level.cpp:441`, `r4_R_render.cpp:340`), and stock `effects_bullet_tracer.s:1-10` (`Tracer.cpp:19-21`) reads only `s_base` and `$user$position` (modded overrides unverified); however, `tonemap_copy` only removes 1 of 2 full-surface copies (keeping `:253`), whereas on the same fast-path guard (`rt_Generic_combine_scope && same_dims && !need_heatvision && !pip_smaa`), `combine_trim` writes `combine_tonemap` (`combine.s:36-49` never reads `$user$generic_combine_scope`) and `RenderPipBullets` directly to `rt_Generic_combine_scope`, removing both copies (`:217` and `:253`) plus dead `phase_bloom` (`:208`) and dry `rt_zbuffer` copy (`r4_R_render.cpp:449`).
- **`point_shadows_off`** — **keep**: Verified (`light.cpp:419, 425-466, 454-455, 478`, `r2_R_lights.cpp:261, 305, 341`, `r4_rendertarget_accum_point.cpp:69-81`, `accum_omni.s:24, 28, 32`) — explicitly forcing `SE_L_UNSHADOWED` in `accum_point` is necessary when preserving `L->flags.bShadow` for main; clean S-effort opt-in knob distinct from `light_cull` (note: also apply `L->get_LOD()` to `L_clr` in the PiP path to match `r4_rendertarget_accum_spot.cpp:108`, since `r4_rendertarget_accum_point.cpp:30` omits it; upper 0–0.75 CPU / 0–0.85 GPU savings depend on unverified shadowed point-light share of 1.11 ms CPU / 1.24 ms GPU).
- **`static_lod_bias`** — **merge (with `lod_bias`)**: Citations verified (`r2_R_calculate.cpp:625, 630`, `r__dsgraph_build.cpp:544-559`, `r4_R_render.cpp:377, 417`), but applying the multiplier *locally inside static traversal only* breaks `r__dsgraph_render_lods.cpp:25, 62-65`, which reads global `r_ssaLOD_A`/`r_ssaLOD_B` to compute billboard fade alpha `uA` — proxies queued with `P.ssa >= r_ssaLOD_A` would render with `uA = 0` (invisible) while children are skipped; fold into `lod_bias` scaling the globals at `r2_R_calculate.cpp:630-631` (keeping `r__dsgraph_render_lods.cpp:25, 62`, `r__dsgraph_build.cpp:464`, and `r__sector_traversal.cpp:71, 78, 166-168` consistent).

### Revisions to `R1 - gemini-4-neon`

- **`light_cull`**: Replace `omnipart[f]->spatial.sphere` testing with exact `du_sphere_part` bounds (`du_sphere_part.cpp:9`, `light.cpp:291-296, 398-399`) to avoid the `0.7071` vs `0.8267` corner under-bound in `light.cpp:188-190`, and skip PiP `render_flare` (`r4_rendertarget_accum_spot.cpp:148-149`, unread in PiP per `combine.s:62`).
- **`combine_trim`**: Include `rt_Generic_combine_scope != nullptr` (`r4_rendertarget_phase_combine.cpp:249`) in the direct-tonemap fast-path guard; confirmed stock `effects_bullet_tracer.s:1-10` does not read `$user$generic0` or `$user$generic_combine_scope` (modded bullet shaders unverified).
- **`lod_bias`**: Confirmed modifying globals `r_ssaLOD_A`/`r_ssaLOD_B` at `r2_R_calculate.cpp:630-631` is required so `r__dsgraph_render_lods.cpp:25, 62` produces valid proxy alpha (and can expose static-only vs full FOV-blend if desired).

### New ideas

#### 1. `pip_details_cull`

- **Name**: `pip_details_cull` (`r_3dss_pip_opt_pip_details_cull`)
- **Mechanism**: Frustum-cull detail/grass slots against PiP `ViewBase` inside `CDetailManager::render_items` during the PiP normal pass. `CDetailManager::UpdateVisibleM()` builds `m_visibles` once per frame against the 68° main frustum (`Device.mFullTransformSaved`), so PiP (`r_3dss_pip_details 1` in the test install) currently maps dynamic instance VBs, `memcpy`s, and submits all 68°-frustum grass instances even though ~85–95% lie outside the narrow PiP cone (17° vs 68° ≈ 1/16 solid angle, tighter still with `tight_lens_bounds`). Store each slot's `vis.sphere` alongside `SlotItemVec*` in `vis_list_inner` and skip slots failing `RImplementation.ViewBase.testSphere_dirty(entry.sphere.P, entry.sphere.R)` when `!shadows && RImplementation.IsRenderingPipScope()`.
- **Code**: `ogsr_engine/Layers/xrRender/DetailManager.h:77, 103-107` (store `Fsphere` with `SlotItemVec*` in `vis_list_inner`), `ogsr_engine/Layers/xrRender/DetailManager.cpp:188-189, 325-334` (populate sphere from `S.vis.sphere`), `ogsr_engine/Layers/xrRenderDX10/dx10DetailManager_VS.cpp:79, 125-167` (cull slots against `RImplementation.ViewBase` when `!shadows && RImplementation.IsRenderingPipScope()`), `ogsr_engine/Layers/xrRender/xrRender_console.cpp:92-126, 1009-1015` (cvar).
- **Saving**: Expected **0.03–0.08 ms CPU** and **0.10–0.30 ms GPU**, relying on `pip_rr_scene_part1` (0.11 ms CPU) and the grass vertex/pixel share of the 1.10 ms unzoned PiP GPU inside `pip_render` (exact grass GPU share in Cordon is unverified; multiplies with `tight_lens_bounds`).
- **Visual risk**: **none** — uses the same `ViewBase` frustum that already culls all static/dynamic PiP geometry, and leaves `shadows == true` untouched so off-camera grass still casts shadows.
- **Measure**: Compare submitted PiP grass instance count (`dwBatchTotal` at `dx10DetailManager_VS.cpp:71`), `pip_rr_scene_part1` CPU, `pip_render` GPU, and benchmark cost.
- **Effort**: **S**

#### 2. `pip_sun_tight_frustum`

- **Name**: `pip_sun_tight_frustum` (`r_3dss_pip_opt_pip_sun_tight_frustum`)
- **Mechanism**: When `r_3dss_pip_share_sun == 0` (baseline default), build PiP's 3 sun shadow cascades from the inverse of the tight lens culling frustum (`cull_full` from `r2_R_calculate.cpp:532`) instead of the full 16:9 `Device.mInvFullTransform`. `compute_caster_model_fixed` keeps each cascade's fixed ortho size (`ps_ssfx_shadow_cascades.x/y/z`, preserving shadow texel density) while extruding `view_frustum_rays` along `light_ray.D` to construct `cull_planes` — shrinking the caster culling corridor across all 3 cascades to only geometry that can cast shadows into the scope lens cone, stacking with `tight_lens_bounds` and `smap_main_lod`.
- **Code**: `ogsr_engine/Layers/xrRenderPC_R4/r4.h:141` (add `m_mPipCullInvFull` and getter), `ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp:530-533` (`m_mPipCullInvFull.invert_44(cull_full)`), `ogsr_engine/Layers/xrRenderPC_R4/render_phase_sun.cpp:52, 108-117` (select `m_mPipCullInvFull` when `IsRenderingPipScope() && !ps_r_3dss_pip_share_sun`; verified against `ogsr_engine/Layers/xrRenderPC_R4/r4_R_sun_support.h:120-244`), `ogsr_engine/Layers/xrRender/xrRender_console.cpp:92-126, 1009-1015` (cvar).
- **Saving**: Expected **0.08–0.18 ms CPU** and **0.10–0.25 ms GPU**, relying on `pip_rr_sun` (0.29 ms CPU) and the unverified sun-cascade share of the 1.10 ms unzoned PiP GPU inside `pip_render` (scales up with `tight_lens_bounds`).
- **Visual risk**: **low** — cascade ortho size and texel density are unchanged and extruded planes retain all casters projecting onto `cull_full`, though narrower rays slightly alter `lightXZshift` (`r4_R_sun_support.h:120-181`), which can shift cascade split boundaries slightly; verify lens edges and cascade seams.
- **Measure**: Compare `pip_rr_sun` CPU, `pip_render` GPU, and benchmark cost with `r_3dss_pip_share_sun 0` (standalone and paired with `tight_lens_bounds`).
- **Effort**: **S**

## R3 - coordinator synthesis (claude-opus-5-5)

Ranked backlog. Order: default-on candidates (no visible change expected) by expected saving / effort, then opt-in items. All savings are the models' unverified estimates; phase 4 ablation decides. Cvar prefix `r_3dss_pip_opt_`, default 1 for default-on items, 0 for opt-in. Owners per the plan: **muse** = `muse` / `muse-spark-1.3` `reasoningEffort: high` (PiP/main shared state); **glm** = `acpRegistry_glm_agent` / `glm-5.3-flash` (Z.ai) `thought_level: high` (bounded edits).

Coordinator check: the current scissor and cull frustum are near full-screen at the test settings. With `ls` 1.85 and `rs` 1.0, `r2_R_calculate.cpp:492-509` gives a scissor of 94.9% x 68.0% of the screen, and `:526-527` gives a cull frustum of ~98% of the PiP FOV vertically. Gemini's 64.5% figure is right; the glass in the baseline screenshot is far smaller.

| # | Cvar | What (merged from) | Est. saving CPU / GPU ms | Visual risk | Effort | Owner |
|---|---|---|---|---|---|---|
| 1 | `lens_bounds` | Scissor + `ViewBase` from the projected 3D lens bounds instead of the fixed formula; padded; falls back to the current formula while raising/lowering, on the first zoomed frame, or when bounds are missing (Gemini `tight_lens_bounds`; GPT R2: prefer current-frame bounds, cover bezel reflection and reticle UV shifts) | 0.35-0.65 / 0.55-0.95 | low; default-on only if A/B screenshots match, incl. fast flicks and recoil | M | muse |
| 2 | `light_faces` | Reject shadowed point-light faces whose exact `du_sphere_part` volume is outside the PiP frustum, before atlas packing; add Tracy plots of input / rejected / submitted faces per pass (GPT `cull_light_faces` + the face part of Gemini `light_cull`, with GPT's exact bounds) | 0-0.35 / 0-0.40 (unknown point/spot mix) | low | M | muse |
| 3 | `combine_direct` | On the fast path (`rt_Generic_combine_scope` exists, same dims, no heatvision, no PiP SMAA) write tonemap + PiP bullets straight into `rt_Generic_combine_scope`, removing the two full-screen RGBA16F copies (`r4_rendertarget_phase_combine.cpp:217, 253`) (Gemini `combine_trim` part 2 + GPT `tonemap_copy`). Must give identical pixels inside and outside the scissor as read by the lens shader | 0.01 / 0.10-0.25 | none expected; verify the lens image | S | glm |
| 4 | `skip_dead` | Skip PiP `phase_bloom` (bloom not read by the PiP combine) and the PiP `rt_zbuffer` copy when puddles cannot be drawn (dry, no SSLR or no puddles) (Gemini `combine_trim` parts 1 and 4; both models confirmed) | ~0 / 0.05-0.15 | none | S | glm |
| 5 | `mrt_trim` | In PiP, bind null for `rt_Velocity` always and for `rt_heat` outside thermal modes; skip their clears (sky, G-buffer, forward binds) (Gemini `gbuffer_mrt_trim`; GPT keep) | ~0 / 0.12-0.25 | none | S | glm |
| 6 | `details_cull` | Cull grass slots against PiP `ViewBase` in the detail render (normal pass only, not shadows) (Gemini R2 new; not cross-reviewed: worker verifies that `m_visibles` really uses the main frustum) | 0.03-0.08 / 0.10-0.30 | none expected | S | glm |
| 7 | `sun_frustum` | Build PiP sun cascades' caster culling from the tight cull frustum instead of the full 16:9 inverse when `share_sun 0` (Gemini R2 new; not cross-reviewed). Do after #1, which makes the cull frustum actually tight | 0.08-0.18 / 0.10-0.25 | low (cascade split shift) | S-M | muse |
| 8 | `point_shadows_off` | Opt-in: shadowed point lights render unshadowed in PiP (`SE_L_UNSHADOWED` forced in `accum_point`, main flags untouched) (GPT; Gemini keep) | 0-0.75 / 0-0.85 | visible (opt-in) | S | glm |
| 9 | `lod_bias` | Opt-in float 0..1: blend the FOV used for the static LOD thresholds `r_ssaLOD_A/B` toward the main FOV (global values, so `r__dsgraph_render_lods.cpp` fade stays consistent); first version touches only these two thresholds (GPT `static_lod_bias` + Gemini `lod_bias`; GPT R2 scope limit) | 0-0.6 / 0-0.45 | visible (opt-in) | S | glm |
| 10 | `hom` | Opt-in: share the main-view HOM raster with PiP (Gemini; GPT: opt-in, check narrow openings, measure the whole frame) | 0.25-0.50 / 0.20-0.45 | low-visible (opt-in) | M | muse, only if #1-#7 miss the target |

Dropped:

- `share_light_smap` (Gemini): PiP and main caster sets differ (FOV-dependent SSA, grass tested against PiP `ViewBase`), so reused maps can change main-view shadows (GPT R2).
- Reuse of main-pass `L->vis.visible` in PiP (part of Gemini `light_cull`): PiP runs before the main pass, so the value is from the previous frame, and the occlusion query uses only a few fragments (GPT R2, `r2_R_calculate.cpp:602`, `light_vis.cpp:84, 95`).
- Read-only `smapvis::mark_invisible()` in PiP (part of Gemini `light_cull`): it writes per-context markers and statistics; equivalence unverified (GPT R2).
- Scissor-clipped `CopySubresourceRegion` copies (Gemini `combine_trim` part 3): pixels outside the rect are read by distortion / wet SSR / lens offsets (GPT R2).
- `smap_main_lod` (Gemini): the test install has the geometry optimization switches at 0, so the distance cutoff saves nothing there, and it changes shadow casters (GPT R2). Revisit only with `share_sun 1`.

Expected total of default-on items #1-#7 (upper halves overlap): roughly 0.5-1.3 ms CPU and 1.0-2.3 ms GPU; the PiP pass is GPU-bound, so the GPU side counts. That reaches the 1.02 ms target only if `lens_bounds` and `light_faces` deliver; the opt-in items are the reserve.

Phase 3 order: #1 and #2 first (largest, muse, run in sequence because both touch the PiP pass), #3-#5 by one glm worker in sequence (all touch `r4_rendertarget_phase_combine.cpp`) in parallel with #6 by another (detail manager files), then #7, then the opt-in items. Each item: build + 44+ tests at the gate, Tracy zone/plot named in its brief, documented in `.github/PIP_DLSSG.md`.
