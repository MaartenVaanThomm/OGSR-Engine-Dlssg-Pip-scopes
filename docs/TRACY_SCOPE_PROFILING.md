# Performance Profiling for the PiP Scope Passes (Tracy)

**Verdict: Yes — add it, but minimal: 3 CPU zones + 1 GPU zone + 2 plots, ~10 lines across 1 file, no build-system changes.** The infrastructure (Tracy client, GPU timestamp context, CI `ReleaseTracyProfiler` build) already exists and is wired engine-wide; the PiP pass is currently the one major render path with **zero dedicated zones**, so "how much does the scope cost?" is unanswerable today. Everything below is verified from code unless marked *unverified*.

---

## Q1 — Is the PiP pass separately visible in Tracy today?

**No. It blends in completely.**

- `CRender::RenderPipScopePass` ([r2_R_calculate.cpp:410-543](../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L410)) contains **no** `ZoneScoped`/`TracyD3D11Zone` at all.
- It runs a full `CalculateInternal()` (:510) + `Render()` (:511). Those emit `ZoneScopedN("r2_calculate")` ([r2_R_calculate.cpp:567](../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L567)) and `ZoneScoped` + `TracyD3D11Zone(HW.profiler_ctx, "Render")` ([r4_R_render.cpp:268-270](../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L268)). Since `CRender::Calculate` calls `RenderPipScopePass()` **before** the main `CalculateInternal()` ([r2_R_calculate.cpp:556-557](../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L556)), a PiP frame shows **two identically-named `r2_calculate` / `Render` zone pairs**, distinguishable only by timeline order.
- Same duplication for `phase_combine`: one anonymous `ZoneScoped` at [r4_rendertarget_phase_combine.cpp:12](../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp#L12); the function runs twice per PiP frame (PiP branch :223-263, main branch :265+).
- `pec_update_view` ([SkeletonX.cpp:1256](../ogsr_engine/Layers/xrRender/SkeletonX.cpp#L1256)) has no zone either — but see Q2: it is O(1) per frame, not the expensive part.

## Q2 — Minimal zone/plot insertion points

**CPU (all `ZoneScopedN`, literal strings — required, see Q5):**

| # | Zone | Insert at | What it answers |
|---|------|-----------|-----------------|
| 1 | `ZoneScopedN("pip_scope_pass")` | [r2_R_calculate.cpp:429](../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L429) — after the early-return guards (:421-428), before state save (:430) | Total CPU cost of the whole scope pass incl. sync/cleanup/restore |
| 2 | `ZoneScopedN("pip_inner_scene")` | wrapping the `CalculateInternal(); Render();` pair at [r2_R_calculate.cpp:510-511](../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L510) | Split "second full scene render" from surrounding bookkeeping (`r_main.sync()`, `ClearState`, `cleanup_contexts` at :477-481/:513-518 can stall on the GPU) |
| 3 | `ZoneScopedN("pip_combine")` *(optional)* | inside the PiP branch at [r4_rendertarget_phase_combine.cpp:223](../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp#L223) | PiP-side combine (bullets, SMAA, `CopyResource` into `rt_Generic_combine_scope` :245-257). Low value — already inside the zone-covered `phase_combine`; skip unless combine looks suspicious |

Tracy nests CPU zones by thread/time, so #2's children (the inner `r2_calculate`, `Render`, lights zones) automatically appear under `pip_scope_pass` — no signature changes to `CalculateInternal` needed.

**Skip `pec_update_view`** in the minimal set: it is guarded once-per-frame ([SkeletonX.cpp:1303](../ogsr_engine/Layers/xrRender/SkeletonX.cpp#L1303) `V.pupil_frame != F`), cost is a few transforms, a small spring sim and a 16x16 coverage sample for `r_3dss_pip_pupil_info`, independent of scene complexity. It will not answer "what does the scope cost" (that is the second scene render). Add a zone there later only if eye-cup tuning shows CPU spikes.

**GPU (`TracyD3D11Zone`) — works fine with the bridge:**

| # | Zone | Insert at |
|---|------|-----------|
| 4 | `TracyD3D11Zone(HW.profiler_ctx, "pip_render")` | around the `Render()` call at [r2_R_calculate.cpp:511](../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L511) |

Feasibility verified: `TracyD3D11Zone` works by inserting D3D11 timestamp queries into the **D3D11 immediate context** (`m_immediateDevCtx->End(query)`, [TracyD3D11.hpp:345-346, 371-372](../3rd_party/Src/tracy/public/tracy/TracyD3D11.hpp#L345)), created from the engine's own D3D11 device at [dx10HW.cpp:223](../ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp#L223). The DLSS-G bridge does **not** replace the D3D11 device/context — all engine scene drawing (including the PiP pass) still executes on D3D11; the D3D12 side only copies the shared backbuffer and presents on its own queues ([ARCHITECTURE.md:26-32, :60](ARCHITECTURE.md)). So GPU zones for the PiP pass behave exactly like the existing `"Render"` GPU zone at [r4_R_render.cpp:270](../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L270) (which is *already* doubled per PiP frame for the same reason). Query collection is already handled per-frame by `TracyD3D11Collect` at [r4.cpp:1099](../ogsr_engine/Layers/xrRenderPC_R4/r4.cpp#L1099) — nothing new needed. **What stays invisible:** D3D12-side work (NGX eval, copies, present) — that is a DLSS-G question, out of scope here.

## Q3 — Plots

**Confirmed: `TracyPlot`/`TracyAlloc` are unused in engine code** (0 matches under `ogsr_engine/`; they exist only as macro definitions in `3rd_party/Src/tracy/public/tracy/Tracy.hpp:67-68, 76`). `ZoneValue` *is* used ([r2_R_lights.cpp:277,310,328](../ogsr_engine/Layers/xrRenderPC_R4/r2_R_lights.cpp#L277)); `FrameMark` exactly once ([device.cpp:386](../ogsr_engine/xr_3da/device.cpp#L386)).

The zones alone already answer "how much does the scope pass cost" (presence + duration per frame; PiP on/off is visible as the zones appearing/disappearing). Plots are only worth it for **correlating cost with config**, and they are free when disconnected (Q4). Minimal set, both inside `RenderPipScopePass`:

- `TracyPlot("pip_res_scale", rs)` after the effective scale is computed at [r2_R_calculate.cpp:453](../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L453) — correlates `r_3dss_pip_res_scale` against pass duration.
- `TracyPlot("pip_aim_k", g_3dss_pip_aim_k)` — the aim ramp that forces the full-screen PiP rect ([r2_R_calculate.cpp:464-465](../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L464)); explains worst-case frames while raising the weapon.

Skip a PiP-on/off plot — redundant with the zones.

## Q4 — Overhead when profiling is disabled

Two levels, both verified:

1. **Normal Release build: zero.** `TRACY_ENABLE` is defined **only** when env var `CONFIGURATION_GA=ReleaseTracyProfiler` ([Engine_properties.props:30-39](../ogsr_engine/Engine_properties.props#L30), identical in [Engine_lib_properties.props:30-39](../ogsr_engine/Engine_lib_properties.props#L30)). Without it, every macro expands to nothing ([Tracy.hpp:19-127](../3rd_party/Src/tracy/public/tracy/Tracy.hpp#L19), [TracyD3D11.hpp:4-31](../3rd_party/Src/tracy/public/tracy/TracyD3D11.hpp#L4)) — no code emitted. `TracyClient.cpp` is compiled unconditionally into xrCore ([xrCore.vcxproj:139](../ogsr_engine/xrCore/xrCore.vcxproj#L139)) but its body is `#ifdef TRACY_ENABLE`-guarded ([TracyClient.cpp:16](../3rd_party/Src/tracy/public/TracyClient.cpp#L16)).
2. **Tracy build, GUI not connected: near-zero.** The props also define `TRACY_ON_DEMAND` ([Engine_properties.props:35](../ogsr_engine/Engine_properties.props#L35)); CPU zones gate on `GetProfiler().IsConnected()` ([TracyScoped.hpp:26-27](../3rd_party/Src/tracy/public/client/TracyScoped.hpp#L26)), GPU zones likewise ([TracyD3D11.hpp:358-363](../3rd_party/Src/tracy/public/tracy/TracyD3D11.hpp#L358)) — no queries, no queue writes when disconnected.

So the change is safe for the shipping `Release` CI artifact ([push.yml:27](../.github/workflows/push.yml#L27)).

## Q5 — Naming collisions & gotchas

- **No collisions possible with zones:** Tracy keys CPU zones by source location (file/line/function) + name, so even duplicate names at different sites render as separate timeline entries. Existing R4 names to stay consistent with: `r2_calculate`, `Render`, `Cleanup`/`PresentWait`/`fps_lock`/`Present` ([r4.cpp:1029-1086](../ogsr_engine/Layers/xrRenderPC_R4/r4.cpp#L1029)), `DoRender`/`seqParallel`/`seqFrameMT` ([device.cpp:280-329](../ogsr_engine/xr_3da/device.cpp#L280)). A `pip_` prefix is clean. Only **plot** names are global — the two proposed names do not exist anywhere.
- `ZoneScopedN` requires a string **literal** — you cannot conditionally rename the inner `r2_calculate` zone per pass. That is precisely why zones go at the *call site* (`RenderPipScopePass`), relying on nesting, rather than modifying `CalculateInternal`.
- Includes are already in place: [xrRenderPC_R4/stdafx.h:21](../ogsr_engine/Layers/xrRenderPC_R4/stdafx.h#L21) pulls `TracyD3D11.hpp`; `Tracy.hpp` via [xrCore.h:87](../ogsr_engine/xrCore/xrCore.h#L87); the include dir is set layer-wide ([Engine_properties.props:16](../ogsr_engine/Engine_properties.props#L16)). `SkeletonX.cpp` includes `stdafx.h` ([SkeletonX.cpp:5](../ogsr_engine/Layers/xrRender/SkeletonX.cpp#L5)) if the optional zone is ever wanted.
- Minor: the commented-out `TracyD3D11Zone` examples at [render_phase_sun.cpp:271,346](../ogsr_engine/Layers/xrRenderPC_R4/render_phase_sun.cpp#L271) show the pattern for sun cascades — leave them as-is; sun sharing is a separate question.

## Q6 — Effort & verification

**Effort: < 1 hour** (≈6 zone lines + 2 plot lines in `r2_R_calculate.cpp` only; no headers, no build files, no CI changes).

**Verify:**

1. CI already produces the instrumented build: the matrix builds `ReleaseTracyProfiler` with `CONFIGURATION_GA` set ([push.yml:27,34-35,56](../.github/workflows/push.yml#L27)) → grab that artifact. Locally: set `CONFIGURATION_GA=ReleaseTracyProfiler` in the environment before `msbuild` (note [build.bat:6](../build.bat#L6) hardcodes `-p:Configuration=Release`; the Tracy gate is the *env var*, not the VS configuration — worth a one-line doc note).
2. Connect the Tracy GUI, load the test kit (`tools/prepare_scope_test.ps1`, then in-game `cfg_load pip_test` — [SCOPE_TEST_PLAN.md:11-15](SCOPE_TEST_PLAN.md)), aim the PSO scope. Expect: the `pip_scope_pass` zone appears only while zoomed; compare frame width with `r_3dss_pip 0` vs `1`; toggle `r_3dss_pip_res_scale` and watch the plot.
3. Sanity: confirm the plain `Release` CI artifact is unaffected (macros compile out — Q4) and that `tests\run_tests.cmd` is unaffected (no engine code touched by tests).

**Risks:** essentially none — all additions are no-ops in shipping builds; the only behavioral surface is the `ReleaseTracyProfiler` build, where `TRACY_ON_DEMAND` keeps disconnected overhead near zero. The one judgment call: zone #1 placed after the guards (:429) means the zone is *absent* when PiP is off — that is intentional (clean timeline); if you would rather see "function called, returned early" every frame, move it to :411.

---

*Investigation performed by: **Qwen4 35B-A3B Q4_K_M (llama.cpp, 130k)** (`llamacpp/qwen4-35b-q4_k_m-130k`), max reasoning.*