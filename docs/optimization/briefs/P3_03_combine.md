# Items 3-5: `combine_direct`, `skip_dead`, `mrt_trim` (each default 1)

Read `docs/optimization/briefs/COMMON.md` first. Do the three items **in order, one cvar each**. BOARD.md entries: R1 gemini-4-neon "5. `combine_trim`" and "7. `gbuffer_mrt_trim`", R1 gpt-6.2-astra `tonemap_copy`, both R2 entries, R3 rows 3-5.

## 3. `r_3dss_pip_opt_combine_direct`

In the PiP branch of `ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp` (around `:217-263`), the tonemap output and the PiP bullets are drawn into an intermediate target and then copied full-screen (RGBA16F) into `rt_Generic_combine_scope` (copies at about `:217` and `:253`). When the cvar is 1 and the fast path is safe, render them straight into `rt_Generic_combine_scope` and drop the copies.

- Fast path only when: `rt_Generic_combine_scope` exists, has the same dimensions and format as the source, no heatvision / thermal mode, no PiP SMAA (check every condition the existing code branches on). Otherwise run today's code.
- The final content of `rt_Generic_combine_scope` must be identical inside **and outside** the scissor rect (the lens shader reads outside it). Check what the copy overwrote that direct rendering might not (pixels outside the scissor, alpha, previous-frame contents).
- If any later pass reads the intermediate target expecting the PiP image, keep that working or keep the copy.

## 4. `r_3dss_pip_opt_skip_dead`

In the PiP pass only:
- Skip `phase_bloom` (the PiP combine does not read bloom; verify every consumer of the bloom targets during the PiP pass, including the lens shader and the main pass that follows).
- Skip the PiP `rt_zbuffer` copy when puddles cannot be drawn (dry weather, SSLR off, or no puddles; use the same conditions the puddle code uses).

## 5. `r_3dss_pip_opt_mrt_trim`

In the PiP pass only, bind null instead of `rt_Velocity` (always) and `rt_heat` (outside thermal/heat modes) in the G-buffer, sky and forward MRT binds, and skip their clears. Find the binds in `r4_rendertarget*.cpp` (`phase_scene_prepare`, `phase_scene_begin`, sky / forward phases) and `r4_R_render.cpp`. Verify: no shader in the PiP pass writes something to those slots that is read later in the PiP pass or by the main pass (motion vectors for DLSS / TAA come from the main pass; check the main pass does not depend on PiP-written velocity), and that null-binding an MRT slot a pixel shader writes is legal in D3D11 (it is: writes are discarded) without reordering the remaining slots.

## Tracy

No new zones needed; existing PiP zones cover these. If you add one, name it `pip_opt_<name>`.

## Ownership

`r4_rendertarget_phase_combine.cpp`, `r4_rendertarget*.cpp` (bloom, scene prepare/begin, MRT binds), `r4_R_render.cpp` only at the bloom call and MRT/clear sites, plus the shared files per COMMON rule 4. Others are editing `r2_R_calculate.cpp` (scissor / frustum), lens code, and `ogsr_engine/Layers/xrRender/DetailManager*` at the same time: do not touch them.

## Report extra

Per item: the exact conditions of the fast path / skip, and every consumer you checked.
