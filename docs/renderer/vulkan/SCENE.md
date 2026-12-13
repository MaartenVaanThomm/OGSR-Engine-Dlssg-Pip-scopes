# Phase 4B.1 · Scene selection, live path and Vulkan integration map

**Author — Claude Sonnet 5.5** · 13 December 2026

[Architecture](ARCHITECTURE.md) · [Decisions](DECISIONS.md) · [Coverage](COVERAGE.md) · [Plan](../../VULKAN_RESEARCH_PLAN.md)

Offline study for Phase 4B milestone 1. Nothing was launched, built or committed. The only runtime input is existing logs and hashes from the private stationary control. Source paths are from `vulkan-research` at `814664b3b`; `origin/dx12-research` was read at `12e1b4bea`. Line numbers are from those trees and drift quickly.

**Follow-up by GPT-6.3 Astra (Codex)** · The original Escape inventory remains the gameplay target. The later [yard and twin](INTEGRATION.md) cover narrower paths.

## Naming used below

| Term | Meaning |
| --- | --- |
| **Native** | Pixels produced by Vulkan shader execution into a Vulkan-owned image from Vulkan-owned pipelines. |
| **Imported** | Pixels produced by D3D11 and made visible to Vulkan through a shared handle. Useful for presentation and comparison. It is never counted as a rendered Vulkan pass. |
| **Twin** | A native pass run beside the unchanged D3D11 pass in the same frame, then compared. The D3D11 result still drives the game. |

Milestone 4B.3 ("render the complete scene with main and PiP on Vulkan") requires the complete native scene. Unsupported required passes keep the gate open. A hybrid in which R4 renders and Vulkan only presents cannot close it.

## 1 · Selected scene

The smallest *complete* real scene already pinned for Phase 1A and reused by Phases 2–4.

| Item | Value | Evidence |
| --- | --- | --- |
| Save and profile | private `test.sav` (`7bd26e88…`), profile `LN64.ltx` (`cdb53f3c…`) | [run.json](../../VULKAN_CHECKPOINT.md#private-stationary-control); install `D:/Gry/OGSR-GA-vulkan-research` has `_appdata_/savedgames/test.sav` (886,447 bytes) |
| Level | `l01_escape` | `E:/Build/r4-p3-freeze-8a0cc05c7-0/LN64/game.log:1030` |
| Weapon and scope | AK-74 with `wpn_addon_scope_pso` (PSO-1), zoom 3.64, PiP lens fitted | `game.log:1144`, `:1170` |
| Camera | Stationary, replayed from `r4_static.imr`, 400 counted frames, fixed dt 0.01 | `game.log:1151`, `:31632` |
| Resolution and AA | 2560×1440 scene and scope target, DLSS in DLAA mode (`r_aa_mode st_opt_dlss`), DLSS-G off | `game.log:329-331`; profile `r_aa_mode`, `r_dlssg off` |
| Per-frame work at offset 64 | PiP static 276 / dynamic 37; main static 1061 / dynamic 130 calls; PiP sun caster lists 281 / 730 / 1554 | `game.log:1175, :3156, :3194, :9568, :9701, :10888, :13984` |
| Environment | Sun on, no rain drops, volumetric lights off, SSDO, tonemap on, lens flare on, wet surfaces and volumetric smoke on | profile `r2_*`, `r3_*`, `r_ao_mode`, `r_lens_flare` |
| Hardware | RTX 3090 (Vulkan 1.4.351, driver 617.42); integrated Radeon only for functional coverage | [checkpoint](../../VULKAN_CHECKPOINT.md#hardware-and-tools) |

Why this scene and not a smaller one: it is the only scene with accepted R4 baselines, three launch-local ledgers, frozen archives and Vulkan opaque, sun0 and partial lens replays. A synthetic or menu scene would drop the PiP second scene, which is the point of the fork. Single-frame cost is high (≈1,500 submitted calls plus ≈5,500 caster calls), so the first live spike should not target this whole frame (section 6).

Reductions that keep the scene complete yet lower the pass count are candidates for the first live run only after a baseline is captured with them. Names exist in `xrRender_console.cpp`: `r_aa_mode` (`st_opt_off`, `st_opt_dlss`, `st_opt_fsr3`, `st_opt_taa`, `st_opt_smaa`, line 37 and 1004), `r_ao_mode` (`st_gtao`, `st_ssdo`, 160 and 988), `r2_ssao` (989), `r2_mblur` (942), `r2_volumetric_lights` (974), `r3_volumetric_smoke` (1074), `r_lens_flare` (1198). Each removes a pass from the inventory but also changes the scene; record it as a separate scene id, never as the stationary baseline.

## 2 · Live startup, renderer selection and presentation today

| Stage | What happens | Evidence |
| --- | --- | --- |
| Renderer selection | **Fixed at link time.** `CEngineAPI::Initialize` calls `AttachRender()` (R4 only), sets `g_current_renderer = 4`, then runs the console command `renderer renderer_r4`. That command is not registered: the log prints `! Unknown command: renderer`. There is no run-time selector to extend. | [EngineAPI.cpp:43-52](../../../ogsr_engine/xr_3da/EngineAPI.cpp#L43-L52), [xrRender_R4.cpp:8-16](../../../ogsr_engine/Layers/xrRenderPC_R4/xrRender_R4.cpp#L8-L16), `game.log:139` |
| Opt-in precedent | Command-line switches are read by `strstr(Core.Params, "-…")`, for example `-nodlssg`. Whether `Core.Params` is filled before `EngineAPI::Initialize` (`x_ray.cpp:37`) is unverified. | [dx11_dlssg_bridge.cpp:771](../../../ogsr_engine/Layers/xrRenderDX10/dx11_dlssg_bridge.cpp#L771), [x_ray.cpp:37](../../../ogsr_engine/xr_3da/x_ray.cpp#L37), `Core.Params` logged at `xrCore.cpp:83` |
| Window | Created by the engine before the renderer: a 640×480 bordered, `WS_EX_TOPMOST` window titled "OGSR Engine"; the same `HWND` is later passed to the renderer. | [Device_Initialize.cpp:70-75](../../../ogsr_engine/xr_3da/Device_Initialize.cpp#L70-L75) |
| Device creation | `CRenderDevice::Create` → `m_pRender->Create` → `dxRenderDeviceRender::Create` → `HW.CreateDevice(hWnd)` → `D3D11CreateDevice`, then `CreateSwapChain2`. | [x_ray.cpp:226](../../../ogsr_engine/xr_3da/x_ray.cpp#L226), [Device_create.cpp:43-70](../../../ogsr_engine/xr_3da/Device_create.cpp#L43-L70), [dxRenderDeviceRender.cpp:147](../../../ogsr_engine/Layers/xrRender/dxRenderDeviceRender.cpp#L147), [dx10HW.cpp:158-208](../../../ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp#L158-L208) |
| Swapchain | `DXGI_SWAP_EFFECT_FLIP_DISCARD`, RGBA8, `r_back_buffer_count` buffers, tearing and waitable-latency flags. When DLSS-G is enabled the bridge creates the swapchain on a D3D12 device instead. | [dx10HW.cpp:103-156](../../../ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp#L103-L156) |
| Backbuffer binding | The base render target (`rt_base[0]`) *is* the swapchain buffer (`AcquireBackBufferSurface`, created with `CRT::CreateBase`). Everything the engine draws last, including UI, targets it. | [r4_rendertarget.cpp:221-226](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget.cpp#L221-L226), [dx10SH_RT.cpp:77](../../../ogsr_engine/Layers/xrRenderDX10/dx10SH_RT.cpp#L77), [dx10HW.cpp:671-678](../../../ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp#L671-L678) |
| Frame loop | `Begin()` (device-state check, `Render->Begin`) → `seqRender` (game scene and UI) → `End()` → `Render->End`. | [Device.cpp:311-331](../../../ogsr_engine/xr_3da/Device.cpp#L311-L331), [Device.cpp:35-107](../../../ogsr_engine/xr_3da/Device.cpp#L35-L107) |
| Present | `CRender::End`: sync workers, per-context `OnFrameEnd`, `WaitOnSwapChain`, FPS limiter, `PresentSwapChain(1,0)` or `(0, ALLOW_TEARING)`, then capture and pacing hooks. | [r4.cpp:1068-1175](../../../ogsr_engine/Layers/xrRenderPC_R4/r4.cpp#L1068-L1175), [dx10HW.cpp:680-692](../../../ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp#L680-L692) |
| Resize / reset | `Device.Reset` → `dxRenderDeviceRender::Reset` → `HW.ResetDevice` → `ResizeTarget` + `ResizeBuffers` + `SetFullscreenState`, bracketed by `Resources->reset_begin/end`. | [Device_destroy.cpp:60](../../../ogsr_engine/xr_3da/Device_destroy.cpp#L60), [dxRenderDeviceRender.cpp:70-90](../../../ogsr_engine/Layers/xrRender/dxRenderDeviceRender.cpp#L70-L90), [dx10HW.cpp:339-356](../../../ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp#L339-L356), [dx10HW.cpp:695-712](../../../ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp#L695-L712) |
| Alt-tab | `WM_ACTIVATE` → `OnWM_Activate` → `seqAppActivate/Deactivate`. Move, size, maximize are swallowed. No swapchain action is taken in the message handler itself. | [Device_wndproc.cpp:10-25](../../../ogsr_engine/xr_3da/Device_wndproc.cpp#L10-L25), [Device.cpp:580-606](../../../ogsr_engine/xr_3da/Device.cpp#L580-L606) |
| Shutdown | `Device.Destroy` → `DestroyRenderDeviceRender` → `HW.DestroyDevice`. | [x_ray.cpp:182](../../../ogsr_engine/xr_3da/x_ray.cpp#L182), [Device_destroy.cpp:22-52](../../../ogsr_engine/xr_3da/Device_destroy.cpp#L22-L52) |

Consequences for Vulkan:

- A `renderer_r5_vk` selector is a new compile-time and command-line decision. The engine statically links one renderer, so the first build is the R4 target plus an optional Vulkan module, not a second renderer DLL.
- The D3D11 device cannot be dropped in the first build. The resource manager, shader loader, texture loader, vertex and index pools, UI and ImGui all hold D3D11 objects. Any early Vulkan work coexists with D3D11.
- One `HWND` should not host a DXGI swapchain and a Vulkan surface at the same time. This is a platform expectation and unverified here. The first Vulkan present test therefore uses a separate window (section 6, S3).

## 3 · Pass inventory for the selected scene

"Vulkan evidence" refers to executed standalone work in this repository, not to engine integration. None of it runs in the engine today.

| # | R4 pass | Engine location | Vulkan evidence today | Gap for a native scene |
| --- | --- | --- | --- | --- |
| 1 | Frame begin, state, upload flush | [r4.cpp:1036-1056](../../../ogsr_engine/Layers/xrRenderPC_R4/r4.cpp#L1036-L1056) | Fixture upload retirement ([LIFETIME_SETUP](LIFETIME_SETUP.md)) | Live dynamic uploads (DISCARD/NO_OVERWRITE streams, constant buffers) |
| 2 | Scope second scene (PiP view) | [r2_R_calculate.cpp:645-935](../../../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L645-L935) | Two-view fixture; PiP opaque draw | Whole nested pass chain, section 4 |
| 3 | Sky | [r4_R_render.cpp:361](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L361) | None | Environment geometry, textures, params |
| 4 | G-buffer static + dynamic opaque | [r4_R_render.cpp:377-399](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L377-L399) | One non-instanced static indexed draw reproduced across all attachments; 64 terrain replays | 664 eligible static draws only partly shaped; 319 instanced, 169 dynamic, 141 unsupported calls are fallbacks ([COVERAGE](COVERAGE.md)); skinned, instanced, tessellation (`r4_enable_tessellation on`) |
| 5 | Occlusion queries | [r4_R_render.cpp:420](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L420) | None | Query heap, resolution policy; main view only |
| 6 | LODs, details, wallmarks | [r4_R_render.cpp:437-440, :502](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L437) | None | Instanced detail geometry |
| 7 | HUD weapon and scope-depth pass; z-buffer copies | [r4_R_render.cpp:447-460](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L447-L460) | None | Weapon skinning; `rt_tempzb` copy the lens shader reads |
| 8 | Rain | [r4_R_render.cpp:516](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L516) | None | Not active in this scene; list as unsupported |
| 9 | Sun shadow cascades, caster lists | [r4_R_render.cpp:525-545](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L525-L545), [render_phase_sun.cpp](../../../ogsr_engine/Layers/xrRenderPC_R4/render_phase_sun.cpp) | Four original sun0 draws matched ([SUN](SUN.md)); shadow twins | Full ordered cascade lists (1,554 PiP draws on one cascade), caster instancing |
| 10 | Lights accumulation (point/spot), emissive | [r4_R_render.cpp:566-616](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L566-L616) | One captured light proof | Light volumes, stencil, shadow maps, geometry shader variants |
| 11 | Combine + forward, sorted geometry, particles | [r4_rendertarget_phase_combine.cpp:13+](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp#L13), [r4_R_render.cpp:647+](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L647) | Detached combine_1 replay fails exact color, see [Phase 3](PHASE_3.md) | HDR combine, fog, volumetrics, puddles |
| 12 | Post: bloom, blur, DOF, LUT, fakescope, rain drops, PP | combine `:224, :387-457` | None | ≈10 full-screen passes; `postprocess_taa.ps` and SSDO included |
| 13 | AA / upscale (DLSS DLAA) | [RenderTargetPhaseAA.cpp:458-577](../../../ogsr_engine/Layers/xrRender/RenderTargetPhaseAA.cpp#L458-L577) | None | NGX D3D11/D3D12 wrappers only. Native needs NGX Vulkan or a fallback (`st_opt_off`, `st_opt_taa`, `st_opt_smaa`, `st_opt_fsr3` are existing alternatives). Mark DLSS and DLSS-G as unsupported until tested. |
| 14 | Scope lens: base + zwrite + reticle (GS) + lplanes | `shaders/r3/3dss.s`, `3dss_*.{vs,gs,ps}` | Linked lens replayed; **precision difference still open** ([LINKED](LINKED.md)) | Live eyecup/disc registration, clamp rect, `s_prev_frame` sources |
| 15 | UI, HUD 2D, ImGui, fonts | [Device.cpp:100-107](../../../ogsr_engine/xr_3da/Device.cpp#L100-L107), [r4.cpp:275-291](../../../ogsr_engine/Layers/xrRenderPC_R4/r4.cpp#L275-L291) | None | Fully D3D11-resource based (`ImGui_ImplDX11`) |
| 16 | Present | [r4.cpp:1139-1153](../../../ogsr_engine/Layers/xrRenderPC_R4/r4.cpp#L1139-L1153) | No engine swapchain at the audit revision. The later standalone presentation test is separate. | Section 5 |

Shader scale: 545 files under `shaders/r3`; the stationary log loads 564 shader entries (`game.log` `~~['…']` lines). The Phase 1B sweep covered 323 unmodified modules out of 332 FXC successes and the real permutations are captured only for the opaque pair ([SHADERS](SHADERS.md), [HANDOFF](HANDOFF.md)). Live permutations beyond the pilot draw have no manifest.

## 4 · Scope dependencies

| Dependency | What R4 does | Evidence | Vulkan consequence |
| --- | --- | --- | --- |
| Activation gate | Skip unless `r_3dss_pip`, zoomed, FOV > 1; also skip on first frame, precache, `ShouldSkipRender` | [r2_R_calculate.cpp:645-700](../../../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L645-L700) | Guard all PiP work with the same predicate; log each skip reason |
| Second scene | Swap FOV, matrices and `ViewBase`; set `m_bRenderingPipScope`; `CalculateInternal(); Render();`; `ClearState`; restore everything | [r2_R_calculate.cpp:820, :875-893, :898-935](../../../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L820) | State reset gives no Vulkan memory dependency; one explicit barrier set per view ([assessment §5](../../VULKAN_RENDERER_ASSESSMENT.md#5-what-a-native-implementation-would-require)) |
| Scissor and lens bounds | Tight scissor from previous frame's lens discs, formula fallback, hold-off on set change | [r2_R_calculate.cpp:398-430, :450-560](../../../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L450) | Needs one-frame history of lens discs (`PipLensPrevDiscs`); keep the CPU logic shared |
| Target | `rt_Generic_combine_scope` RGBA16F, written directly by combine, or by copy/resolve | [RenderTargetPhaseAA.cpp:529](../../../ogsr_engine/Layers/xrRender/RenderTargetPhaseAA.cpp#L529), [phase_combine.cpp:275, :303, :310](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp#L275) | Same-size copy and resized resolve are separate tests |
| Readiness | `m_bPipScopeReady` only after the target was written; clamp rect published only on completed tight passes | [r4.h:150](../../../ogsr_engine/Layers/xrRenderPC_R4/r4.h#L150), [r2_R_calculate.cpp:~905-925](../../../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L898) | Preserve ordering; a skipped frame must show the main scene without a stale lens |
| Lens shader | Four elements in `3dss.s`: stencil mark (ref 2), zwrite reading `$user$temp_zb`, reticle with GS sampling `generic_combine(_scope)`, `generic0`, tonemap, heat, position, blur_2 plus utility textures, lplanes | `Game/.../shaders/r3/3dss.s` | Needs geometry shaders enabled on the Vulkan device ([assessment §5](../../VULKAN_RENDERER_ASSESSMENT.md#5-what-a-native-implementation-would-require)); stencil and depth read in the same pass need an explicit layout plan |
| Depth copy | `CopyResource(rt_tempzb)` before HUD and lens | [r4_R_render.cpp:447-448](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L447) | Copy plus layout transition |
| Weapon and eyecup | HUD pass, scope-depth pass, eyecup registration (`PipEyecup.h`) | [r4_R_render.cpp:451, :460](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L451) | Skinned weapon draws are a fallback class; absent from Vulkan evidence |
| Sun and rain sharing | `r_3dss_pip_share_*` defaults to 0; PiP runs its own sun and rain | [r4_R_render.cpp:506-545](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L506) | Independent per-view cascades; share flags stay off in the first live scene |
| Optimizations | `r_3dss_pip_opt_*` (combine direct, mrt trim, skip dead, lens bounds, sun frustum, details cull) all on in the profile | profile; [r4_R_render.cpp:~345](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L345) | Each changes which attachments exist. Inventory with the profile's values, not defaults |
| Temporal | Main uses jitter, velocity and DLSS inputs; PiP has no velocity attachment in this profile | [COVERAGE](COVERAGE.md); [r4_R_render.cpp:~365-380](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L365) | Main/PiP history stays independent |

## 5 · Presentation and frame generation facts

- The swapchain is the base render target. Moving presentation to Vulkan means replacing `rt_base[0]`'s backing at `dx10SH_RT.cpp:77` by an offscreen shared texture and presenting its content elsewhere. That change touches every consumer that assumes the backbuffer is a swapchain buffer (`HW.m_ChainDesc`, `ResizeSwapChainBuffers`, DLSS-G `BeforeBackbufferWrite` callers at `r4.cpp:1139`, `Device.cpp:100`).
- `CDx11DlssGBridge` already implements the D3D11 → D3D12 interop pattern that a Vulkan bridge would copy: shared NT-handle textures (`dx11_dlssg_bridge.cpp:1102-1119`, `:1317`, `:1365`) and shared fences (`:750-756`), two queues, deferred waits at `BeforeBackbufferWrite` (`:678`). It requires a D3D12 device on the same adapter (`:836`), analogous to the LUID match the Vulkan work already enforces (VK-018).
- NGX Vulkan headers were named in the assessment but no Vulkan DLSS or DLSS-G call has been made. Frame generation feasibility remains unmeasured. Presenting through a non-DXGI swapchain removes the existing bridge path; this is a hardware-gated risk, not a claim.
- Resize, alt-tab and fullscreen are currently handled by `ResizeBuffers` and `SetFullscreenState`. The engine has no swapchain reaction in the `WM_ACTIVATE` handler, so a Vulkan swapchain needs its own out-of-date handling in the render thread.

## 6 · Reuse review of `origin/dx12-research`

| Item | Engine reuse for Vulkan | Note |
| --- | --- | --- |
| Engine-side D3D12 integration, `renderer_r5` selector, D3D12 presentation | **None exists.** `git grep "renderer_r5\|d3d12\|ID3D12" origin/dx12-research -- ogsr_engine` finds only `dlssg_ngx_wrapper.cpp`, which is the existing DLSS-G wrapper. 4B is open on DX12 too. | Do not wait for or depend on DX12 4B hooks |
| `r4_density.h`, `r4_draw_capture.*`, `r4_freeze_probe.h`, `r4_twin.*` updates | Engine diagnostics only. Compare before taking: this branch lacks `r4_density.h` and has `r4_shadow_*` headers that DX12 removed. | `git diff --stat vulkan-research origin/dx12-research -- ogsr_engine`: 21 files. Do not merge for a spike |
| `tools/renderer_research/visibility/*` (CPU oracle, D3D11 culler, `visibility12.cpp`, `indirect.hlsl`) | CPU oracle and ID images already shared with Vulkan 4.1 | HLSL culler is a compute candidate for DXC → SPIR-V; D3D12 `ExecuteIndirect` code does not port |
| `native12/` replay and fence tests | Design reference for fence and retirement | No code in the engine |
| `frozen/` format and issue ledger | Already adopted (Phase 2) | Offline only |

Existing in-engine hooks on this branch that a live Vulkan module can reuse without new engine surface:

| Hook | Provides | Evidence |
| --- | --- | --- |
| `CBackend::Render` capture point | After all state and constants applied, before issue: VB, IB, layout, stride, topology, base vertex, first index, count, instanced flag, VS/PS/GS | [dx10R_Backend_Runtime.h:330-354](../../../ogsr_engine/Layers/xrRenderDX10/dx10R_Backend_Runtime.h#L330-L354) |
| `r4snapshot::capture` / `replay` | Per-draw packet with COM objects retained, replayed synchronously | [r4_snapshot.h:12-37](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_snapshot.h#L12-L37) |
| `r4twin::bind` | Second draw issued just before the original with no state change between | [dx10R_Backend_Runtime.h:365-372](../../../ogsr_engine/Layers/xrRenderDX10/dx10R_Backend_Runtime.h#L365-L372), [r4_twin.h](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_twin.h) |
| `r4draw::leaf`, `endLeaf`, `begin(frame, pip)` | Object, material, pass and view identity per draw | [r__dsgraph_render.cpp:90-99](../../../ogsr_engine/Layers/xrRender/r__dsgraph_render.cpp#L90-L99), [r4_R_render.cpp:273](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L273) |
| `r4final::compare`, `r4attach::gbuffer` | Final-colour and G-buffer readback points | [r4.cpp:1141](../../../ogsr_engine/Layers/xrRenderPC_R4/r4.cpp#L1141), [r4_R_render.cpp:~403](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L399) |

## 7 · Integration map

Each level is separately shippable behind a switch, and each reports what remains imported.

| Level | Switch | Vulkan owns | Still D3D11 | Honest label |
| --- | --- | --- | --- | --- |
| L0 inert | `-r5vk` | Instance, device on the D3D11 adapter's LUID, queue, log | Everything | Startup and shutdown only |
| L1 interop | `-r5vk_share` | Imports of shared textures and fence; no draws | Everything | Imported pixels, lifecycle test |
| L2 native twin | `-r5vk_twin` | One native pass, compared against the D3D11 pass every selected frame | Game-visible result | Native pass, not a scene |
| L3 native view | `-r5vk_view` | One whole view (for example the PiP target) | Other view, UI, present | Mixed scene, reported as such |
| L4 complete | `renderer_r5_vk` | All table 3 passes or reported unsupported | Resource loaders only | The only level that closes 4B.3 |

Selection plumbing (all levels): add the flag read beside `AttachRender()` at `EngineAPI.cpp:46`; initialise after `HW.CreateDevice` (`dxRenderDeviceRender.cpp:147`); destroy before `HW.DestroyDevice` (`dx10HW.cpp` destroy path logged at `game.log:31681`); reset inside `dxRenderDeviceRender::Reset` between `reset_begin` and `reset_end` (`:70-90`); bind app focus to `seqAppActivate/Deactivate` rather than `WM_ACTIVATE` directly.

## 8 · Recommended narrow spike · live twin of the main-view opaque family

**Goal.** First native Vulkan pass executing live inside the engine. It is a twin on the stationary scene. The hybrid claim is explicit: D3D11 still produces every game-visible pixel.

**Why this pass.** It is the only pass with a full Vulkan reproduction (frame 680, every attachment, 64 terrain replays), the engine already exposes the draw packet, and its inputs are static geometry.

| Step | Work | Hook and evidence | Acceptance | Rough effort |
| --- | --- | --- | --- | --- |
| S0 | `-r5vk` inert: create instance and device on the LUID of `HW.m_pAdapter`, enable geometry shader and the Phase 1B feature set, log, destroy. | `EngineAPI.cpp:46`, `dxRenderDeviceRender.cpp:147`, `x_ray.cpp:182` | Ten launch/exit cycles, zero validation errors, no change in the D3D11 log; R4 default unchanged | 1–2 days |
| S1 | Shared R8G8B8A8 texture and fence between D3D11 and Vulkan, one clear written by each side per frame, verified by readback. Copy the bridge patterns. | `dx11_dlssg_bridge.cpp:750-756, :1102-1119` | 1,000 frames exact; no deadlock on reset (`Device.Reset`) | 2–3 days |
| S2 | Per-draw record of the first N eligible main-view static draws (frame selected as in `-r4_draw_offset 64`). Mirror the VB and IB range once per buffer pointer, mirror textures t0–t13 once per `ID3D11Resource*` through a shared copy, constants as bytes. Execute them on Vulkan with the pinned DXC SPIR-V pair for the draws whose shader hashes have a manifest; count the rest as skipped, never silent. Compare Vulkan G-buffer attachments with the D3D11 attachments the capture already reads at `r4attach::gbuffer`. | `dx10R_Backend_Runtime.h:330-354`; `r4_snapshot.h`; `r4_R_render.cpp:~403`; manifest rule in [HANDOFF](HANDOFF.md) | Draw count, skip count by reason, per-attachment pixel diff on the pilot ordinal and then all selected frames; negative control (suppress one draw) must fail | 5–8 days |
| S3 | Vulkan lifecycle test in a *separate* window and swapchain: acquire, present, resize, minimize, alt-tab, device-lost fallback, shutdown, repeated launch. Show the Vulkan-native G-buffer albedo from S2. | `Device_wndproc.cpp:10`, `Device.cpp:580`, `dxRenderDeviceRender.cpp:70` | 100 resize cycles and 20 focus cycles with no leak (LUID-matched VRAM sampler) and no validation errors | 2–3 days |
| S4 (stretch) | Replace D3D11's own output for one cascade of sun0 casters or one view's static opaque draws with the Vulkan result through the S1 shared image. | `render_phase_sun.cpp`; twin hook | Flagged `-r5vk_replace`; any mismatch reverts | Out of the first spike |

Total for S0–S3: about 10–16 working days for one engineer, a low-confidence estimate inside the 2–4 person-week prototype the assessment already allows.

### Detailed hook list for S2

1. `dx10R_Backend_Runtime.h:330` (after `StateManager.Apply()` and `constants.flush()`, before the issue): call `r5vk::onDraw(packetHandle, context, view)` for `!shadow && eligible`. Do nothing when `-r5vk_twin` is absent. View comes from `r4draw::freezePipView()` and `m_bRenderingPipScope`.
2. `r4snapshot::capture` already stores VS, PS, GS and buffers. Add a read-only accessor, not a second serializer. Extend only if constants and SRVs are not already retained; check `r4_snapshot.cpp` before adding.
3. Shader identity: join the bytecode digest to the local manifest from the `OGSR_VK_PROOF` sidecar rule in [HANDOFF](HANDOFF.md). Unmatched or ambiguous digests are skipped and counted.
4. Frame boundary: `r4draw::begin` (`r4_R_render.cpp:273`) opens the frame; `CRender::End` after `PresentSwapChain` (`r4.cpp:1155-1160`) flushes the Vulkan submission and reads the ledger beside `r4draw::endFrame`.
5. Reference: `r4attach::gbuffer(Device.dwFrame, m_bRenderingPipScope)` (`r4_R_render.cpp:~403`) provides the D3D11 attachments on the same frame. Compare after the Vulkan fence signals; log `R5VK twin diff` lines in the same style as `R4TWIN diff` (`r4_twin.h`).
6. Reset: drop all mirrored buffers on `reset_begin`; `r4snapshot::reset()` already invalidates handles at the same point.

### Risks and stop conditions

- **Texture mirroring** may dominate S2 (every material texture copied once, MBs per frame). Stop and report if more than 25% of selected draws cannot be mirrored in the budget.
- **Shader provenance**: only the opaque pair has an attributed manifest. The remaining material permutations in the stationary scene are not captured (their count is unmeasured); each missing one is a skipped draw and bounds the compared fraction. The honest result may be a partial G-buffer.
- **Dynamic geometry** (skinned, instanced, tessellated) is out. State the covered fraction of the 1,061 + 130 main calls in every result.
- **Frame cost**: a twin that stalls the D3D11 queue (as `r4twin` does by design) invalidates any timing. Spike results are correctness only.
- **DLSS and DLSS-G** are not touched. Run the spike with `-nodlssg`, as all existing controls do.

## 9 · Open items and unverified claims

| Item | State |
| --- | --- |
| `Core.Params` availability at renderer attach | Unverified |
| Two API swapchains on one `HWND` | Unverified; plan assumes no |
| `ID3D11Fence` shared handle imported as a Vulkan timeline semaphore | Unverified; bridge uses D3D12 fences, which is the documented import type |
| NGX Vulkan DLSS and DLSS-G on the target GPU | Not tested |
| Discrete AMD behaviour | No hardware |
| Linked-lens precision difference | Open in Phase 3 ([LINKED](LINKED.md)); blocks "complete scene" |
| Whether `r4_snapshot` retains constant buffers and SRVs | Not checked; read `r4_snapshot.cpp` before S2 |
| Window `WS_EX_TOPMOST` interaction with a second window during alt-tab | Unverified |

## Later scope decision

[VK-023](DECISIONS.md) adds the DX12 yard for native presentation. The Escape inventory above remains the production gap list. See [integration](INTEGRATION.md).
