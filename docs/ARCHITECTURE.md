# Architecture of this fork (OGSR + PiP scopes + DLSS-G)

Developer guide, written from the code. Base: upstream OGSR main at commit `034e05a` (S.T.A.L.K.E.R. SoC, C++/DX11). The fork adds three features:

1. **DLSS Frame Generation (DLSS-G)** in the DX11 renderer via a D3D11.4 -> D3D12 bridge with a frame pacer.
2. **True picture-in-picture (PiP) 3D scopes**: a second scene render through the scope lens.
3. **ImmersionMotion**: damped-spring motion for the first-person camera and the HUD weapon.

User-facing commands and config keys are documented in [.github/PIP_DLSSG.md](../.github/PIP_DLSSG.md); modding steps in [MODDING.md](MODDING.md); build/test in [BUILDING_AND_TESTING.md](BUILDING_AND_TESTING.md).

All paths below are relative to the repo root; citations are `path:line`.

---

## 1. DLSS-G bridge (D3D11 -> D3D12)

### 1.1 Where it hooks into the device

`CHW` owns a `CDx11DlssGBridge m_dlssgBridge` member ([ogsr_engine/Layers/xrRender/HW.h:74](../ogsr_engine/Layers/xrRender/HW.h#L74)). In `CHW::CreateSwapChain2` the bridge is tried first ([ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:134](../ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp#L134)):

```
InitDevice(adapter, d3d11 device, immediate ctx)  ->  CreateSwapChain(factory2, hwnd, desc, ...)
   | success: D3D12 swap chain on the PRESENT queue, m_bActive = true
   | failure: m_dlssgBridge.Destroy(); native IDXGIFactory2::CreateSwapChainForHwnd(pDevice, ...) on D3D11
```

So the fallback to a plain D3D11 swap chain is automatic whenever the bridge cannot start (no D3D12, LUID mismatch, no DLSS-G support, `-nodlssg`). When the bridge is active, all backbuffer access goes through wrappers:

| Wrapper (dx10HW.cpp) | Bridge active | Native |
| :--- | :--- | :--- |
| `AcquireBackBufferSurface` (:671) | `AcquireBackBufferD3D11` — shared display-sized D3D11 texture | `m_pSwapChain->GetBuffer(0)` |
| `PresentSwapChain` (:680) | `bridge.Present(...)` | `m_pSwapChain->Present(...)` |
| `ResizeSwapChainBuffers` (:694) | `bridge.ResizeBuffers(...)` | `m_pSwapChain->ResizeBuffers(...)` |

Call sites: backbuffer RT creation uses `HW.AcquireBackBufferSurface` ([ogsr_engine/Layers/xrRenderDX10/dx10SH_RT.cpp:77](../ogsr_engine/Layers/xrRenderDX10/dx10SH_RT.cpp#L77)), present in `CRender::End` uses `HW.PresentSwapChain` ([ogsr_engine/Layers/xrRenderPC_R4/r4.cpp:1091](../ogsr_engine/Layers/xrRenderPC_R4/r4.cpp#L1091), [:1095](../ogsr_engine/Layers/xrRenderPC_R4/r4.cpp#L1095)), resize via `ResizeSwapChainBuffers` (dx10HW.cpp:349, :665). On the bridge path the D3D11 device gets `SetMaximumFrameLatency(1)` (dx10HW.cpp:216); the swap chain itself gets latency 2 + a frame-latency waitable object ([ogsr_engine/Layers/xrRenderDX10/dx11_dlssg_bridge.cpp:981](../ogsr_engine/Layers/xrRenderDX10/dx11_dlssg_bridge.cpp#L981)).

Launch switches (checked in `InitDevice`/`CreateSwapChain`):

- `-nodlssg` — bridge disabled entirely, native D3D11 swap chain ([dx11_dlssg_bridge.cpp:770](../ogsr_engine/Layers/xrRenderDX10/dx11_dlssg_bridge.cpp#L770)).
- `-forcedlssgbridge` — keep the D3D12 swap chain even when NGX reports frame generation unsupported ([dx11_dlssg_bridge.cpp:994](../ogsr_engine/Layers/xrRenderDX10/dx11_dlssg_bridge.cpp#L994)); frames are then presented passthrough (see 1.5).
- `-dx12dbg` — enable the D3D12 debug layer ([dx11_dlssg_bridge.cpp:824](../ogsr_engine/Layers/xrRenderDX10/dx11_dlssg_bridge.cpp#L824)).

### 1.2 D3D11.4 / D3D12 interop, queues and fences

`InitDevice` ([dx11_dlssg_bridge.cpp:766](../ogsr_engine/Layers/xrRenderDX10/dx11_dlssg_bridge.cpp#L766)):

- Requires `ID3D11Device5` and `ID3D11DeviceContext4` (fence `Signal`/`Wait`) on the existing D3D11 device (:800-813).
- Creates a D3D12 device (feature level 12_0) on the **same adapter**, verified by comparing the D3D12 adapter LUID with the DXGI adapter LUID (:831-841).
- Creates two D3D12 command queues on that device:
  - **PRESENT queue** — `D3D12_COMMAND_LIST_TYPE_DIRECT`, priority HIGH (falls back to NORMAL) — owns the swap chain, ReShade pass, copies and `Present` (:847-863).
  - **WORK queue** — DIRECT, priority NORMAL — GPU-waits for D3D11 and runs NGX feature creation/evaluation (:865-875).
- Creates **three shared fences**, each shared between D3D12 and D3D11 via a kernel handle (`CreateSharedFence`, :749):
  - `m_pFence11To12` — signalled by D3D11 (`ID3D11DeviceContext4::Signal`), waited on by both D3D12 queues. Carries "D3D11 finished writing the shared resources".
  - `m_pWorkFence` — signalled by the WORK queue after each DLSS-G evaluation.
  - `m_pPresentFence` — signalled by the PRESENT queue after copies/presents out of an FG slot and after the ReShade pass.
  - All fence values grow monotonically per queue ([dx11_dlssg_bridge.h:266-277](../ogsr_engine/Layers/xrRenderDX10/dx11_dlssg_bridge.h#L266)).
- Starts the **pacer thread** (`PacerThreadMain`, :914; thread body :376).

`CreateSwapChain` (:921) builds the flip-model swap chain with `CreateSwapChainForHwnd` **on the D3D12 PRESENT queue** (buffer count raised to >= 4 for FLIP_DISCARD, tearing flag kept only if supported), acquires all swap chain buffers as D3D12 resources, and creates a display-sized **shared backbuffer** (`m_pSharedBackbuffer11/12`) that D3D11 renders into and D3D12 copies/presents. Scene inputs (depth, motion vectors) are shared textures `m_pSharedDepth11/12`, `m_pSharedMVecs11/12` created on demand at render resolution (`EnsureSharedSceneBuffers`, :1233).

The engine's render loop therefore never touches the swap chain buffers directly while the bridge is active: D3D11 renders into the shared backbuffer; `Present` copies it into a swap chain buffer on the PRESENT queue.

### 1.3 Per-frame flow

```
message loop top (device.cpp:400 -> OnBeforeInputWait, bridge.cpp:617)
   just-in-time frame start (pacing), input sampled right after
render: 3D scene into engine RTs; at phase_pp (u_setrt of base RT, r4_rendertarget.cpp:121
   and CRender::Clear, r4.cpp:1015) BeforeBackbufferWrite() inserts the deferred
   D3D11 wait for the *previous* frame's DLSS-G evaluation (bridge.cpp:677)
phase_combine end (r4_rendertarget_phase_combine.cpp:421-515):
   camera data assembled; CaptureSceneInputs(depth, velocity, cam) -> shared textures (bridge.cpp:1409)
   optional mid-frame ReShade pass: RenderReShadeEffectsAndCaptureHudless (bridge.cpp:1645)
CRender::End -> PresentSwapChain -> bridge.Present (bridge.cpp:1932):
   signal D3D11 fence, enqueue DLSS-G evaluation on WORK queue (EvaluateSingleFrame),
   copy the real frame into slot.pReal, push a batch {slot, evalDoneFence, timing} to the pacer
pacer thread (PacerThreadMain, bridge.cpp:371):
   wait for evaluation done, then present slot.pInterp (generated) and slot.pReal (real)
   half a period apart on the PRESENT queue
```

Key design points (v3, see the header comment at [dx11_dlssg_bridge.h:1-18](../ogsr_engine/Layers/xrRenderDX10/dx11_dlssg_bridge.h#L1)):

- D3D11 does **not** wait for the DLSS-G evaluation of frame N right after presenting it. The GPU wait is deferred to `BeforeBackbufferWrite()` (:682), fired when frame N+1 first binds the base RT (phase_pp). The whole 3D scene of frame N+1 overlaps the evaluation of frame N. `m_pendingD3D11WaitFence` carries the WORK fence value.
- Two FG output slots (`NUM_FG_SLOTS = 2`, dx11_dlssg_bridge.h:56): while the pacer presents frame N from slot A, frame N+1 is rendered/evaluated into slot B.
- 2x mode only: `multiCount = 1` (one generated frame per rendered frame), `SetFrameGenMode` clamps anything above 1 to 1 ([dx11_dlssg_bridge.h:96](../ogsr_engine/Layers/xrRenderDX10/dx11_dlssg_bridge.h#L96)); the console command also clamps to `GetMaxFrameGenMode()` ([ogsr_engine/Layers/xrRender/xrRender_console.cpp:521-542](../ogsr_engine/Layers/xrRender/xrRender_console.cpp#L521)). `r_dlssg` accepts `off/2x/3x/4x` tokens but 3x/4x are clamped to 2x (xrRender_console.cpp:73-77, header comment dx11_dlssg_bridge.h:5).

### 1.4 Frame pacer and target fps

- `UpdateMonitorRefreshRate` (:240) reads the current display frequency via `EnumDisplaySettingsW`; with `r_dlssg_fps = 0` (auto) the output target is **~97% of the refresh rate** (e.g. 120 Hz -> 116 fps), clamped to [30, 360] (:266-269). Logged as `* [DLSS-G Bridge] r_dlssg_fps=0 (auto): using ...` and `Display Refresh=... output target ... (base ...)`. The pure math lives in [ogsr_engine/Include/pip_dlssg_math.h](../ogsr_engine/Include/pip_dlssg_math.h) — `AutoOutputFps` (:23), `ResolveOutputFps` (:29) — called from :266 and `TargetFramePeriodQpc` (:276); it is unit-tested by the `DlssgPacing` suite ([tests/test_dlssg_pacing.cpp](../tests/test_dlssg_pacing.cpp), run with `tests\run_tests.cmd`).
- `TargetFramePeriodQpc` (:273) returns **2 / fps** in QPC ticks — the period of a *rendered* frame, because in 2x mode the base frame rate is half the output rate — via `RenderedFramePeriodQpc` ([pip_dlssg_math.h:37](../ogsr_engine/Include/pip_dlssg_math.h#L37)).
- `OnBeforeInputWait` (:617, called from the message loop top at [ogsr_engine/xr_3da/device.cpp:400](../ogsr_engine/xr_3da/device.cpp#L400), before Windows/DirectInput messages are pumped, so mouse input is sampled late) optionally sleeps the main thread "just in time" when `r_dlssg_limit = 1`: the next frame is started so that it finishes right before its display slot, minus the smoothed work time and `r_dlssg_latency_margin` ms (:640-663). `r_dlssg_limit = 0` (default) skips this wait — the pacer alone paces output (comment at [xrRender_console.cpp:71](../ogsr_engine/Layers/xrRender/xrRender_console.cpp#L71)).
- The pacer thread (:371) owns the display timeline: it waits (CPU, `WaitCpuForFence`) for the WORK-queue evaluation of each batch, updates smoothed `framePeriodQpc`/`workQpc`, then presents the generated frame (`slot.pInterp`) as soon as possible but not earlier than half a period after the previous real frame, and the real frame (`slot.pReal`) half a period later (:465-525). Anchoring is on the target, so the cadence does not drift.
- `PrecisionWaitUntilQpc` (:279) waits on a high-resolution waitable timer plus a spin margin (~0.6 ms), with an expedite event.
- Timing log: `r_dlssg_log 1` writes `$logs$\dlssg_pacing.csv` (pacer thread only; header `batch,slot,interp,frame_start_ms,eval_done_ms,work_ms,period_ms,interp_target_ms,interp_call_ms,interp_ret_ms,real_target_ms,real_call_ms,real_ret_ms,reshade_wait_ms,queue_len`) — `LogOpenIfNeeded` at [dx11_dlssg_bridge.cpp:333](../ogsr_engine/Layers/xrRenderDX10/dx11_dlssg_bridge.cpp#L333), CSV row at :539.

Console commands (registered at [ogsr_engine/Layers/xrRender/xrRender_console.cpp:1001-1005](../ogsr_engine/Layers/xrRender/xrRender_console.cpp#L1001)):

| Command | Default | Range | Meaning |
| :--- | :--- | :--- | :--- |
| `r_dlssg` | `2x` | `off`, `2x`, `3x`, `4x` (clamped to `off`/`2x` at runtime) | frame gen mode |
| `r_dlssg_fps` | 0 | 0-360 | output fps target; 0 = auto (~97% of refresh); base rate = half of it |
| `r_dlssg_latency_margin` | 2.0 | 0-10 | pacer safety margin, ms |
| `r_dlssg_limit` | 0 | 0-1 | 1 = just-in-time frame-start wait on the main thread |
| `r_dlssg_log` | 0 | 0-1 | 1 = write `dlssg_pacing.csv` |

### 1.5 NGX feature lifecycle, retry backoff, fallback

`CNgxDlssGWrapper` ([ogsr_engine/Layers/xrRenderDX10/dlssg_ngx_wrapper.h](../ogsr_engine/Layers/xrRenderDX10/dlssg_ngx_wrapper.h)) wraps the NGX D3D12 API:

- `Initialize` (dlssg_ngx_wrapper.cpp:46): `NVSDK_NGX_D3D12_Init` with app id `kOgsrNgxAppId` (:29), then capability parameters — `FrameGeneration_Available`, `NeedsUpdatedDriver`, `MultiFrameCountMax` (capped at 3).
- `EnsureFeature` (:105): creates the DLSS-G feature on the WORK command list at display size + render size + format (HDR flag for R10G10B10A2/R16G16B16A16).
- `EvaluateSingleFrame` (:177): one evaluation per rendered frame into `slot.pInterp`, with camera data, depth, motion vectors, optional HUD-less color, frame id and `resetHistory`.
- `ReleaseFeature` (:274), `Shutdown` (:289).

In `Present` (:1937):

- If `canRunFg` is false (mode off, no scene inputs, NGX unsupported, missing shared depth/mvecs) the frame is presented **passthrough** (copy shared backbuffer to the current swap chain buffer and Present) after draining pending FG presents (:1991-2006).
- The feature is (re)created when it doesn't exist, was requested, or display/render dims or format changed (:2030-2040); before recreation the pacer is drained and the GPU idled.
- On feature-creation failure an **exponential backoff** applies: 1, 2, 4, ... capped at 30 s between attempts, logged as `! [DLSS-G Bridge] DLSS-G feature creation failed (N in a row), next attempt in S s.` (:2069-2074). While backing off, frames go passthrough (:2024-2030).
- History reset (`resetHistory`) is forced on mode changes, camera cuts (teleport > 5 m or direction change, computed in r4_rendertarget_phase_combine.cpp:429-447) and after fallbacks; on a reset frame the evaluation only primes NGX and its output is not shown (`hasInterp = evalOk && !resetHistory`, :2195).
- At most one evaluation is in flight (:2088-2089); if the pacer still owns the target slot after 250 ms, the pacer is drained (`! [DLSS-G Bridge] FG slot %u still owned by the pacer after 250 ms, draining.`, :2113).

If NGX reports frame generation unsupported and `-forcedlssgbridge` is absent, `CreateSwapChain` fails and dx10HW falls back to the **native D3D11 swap chain** for the whole session ([dx11_dlssg_bridge.cpp:994-1001](../ogsr_engine/Layers/xrRenderDX10/dx11_dlssg_bridge.cpp#L994), [dx10HW.cpp:134-141](../ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp#L134)).

### 1.6 ReShade integration

`xr_3da/ReShadeCompat.cpp` registers a ReShade addon and now distinguishes runtimes by API ([ReShadeCompat.cpp:33](../ogsr_engine/xr_3da/ReShadeCompat.cpp#L33), :60): a **D3D12** runtime (the one on the bridge's PRESENT queue) is handed to the bridge via the global C++ hooks `DlssGBridge_OnInitEffectRuntime` / `DlssGBridge_OnDestroyEffectRuntime` / `DlssGBridge_SetEffectsState` / `DlssGBridge_RenderReShadeEffects` (bridge.cpp:201-228). `render_reshade_effects()` routes to `DlssGBridge_RenderReShadeEffects` when the bridge is active (ReShadeCompat.cpp:79-83), and `disable_reshade` routes to `DlssGBridge_SetEffectsState` (:129-131).

Bridge side:

- `OnInitReShadeRuntime` (:1489) caches the runtime and pre-creates RTVs; it deliberately does not take `presentMutex` when called from the pacer thread or from inside `Present` (non-recursive mutex, :1500-1510).
- `RenderReShadeEffectsAndCaptureHudless` (:1650) runs the mid-frame effects pass on the current swap chain buffer of the PRESENT queue: copy shared backbuffer -> swap chain buffer, `render_effects()`, then copy the result to both the swap chain buffer and `m_pDlssgHudless12` (HUD-less copy fed to DLSS-G), signal the PRESENT fence. Effects therefore run **once per presented frame**.
- Ordering rule (:1668-1687): the mid-frame pass of frame N waits up to **150 ms** for the pacer to have submitted the last Present of frame N-1 (`lastRealSubmittedBatchId >= lastEnqueuedBatchId`); on timeout it logs `! [DLSS-G Bridge] ReShade ordering wait timed out after 150 ms (batch ...)` rate-limited to 1/s. The wait time is accumulated into `m_midFrameWaitQpc` and reported in the CSV as `reshade_wait_ms`.
- `SetEffectsState` (:1546) forwards `set_effects_state` under `presentMutex`.
- ReShade is optional: with no ReShade present, `m_bHudlessCapturedThisFrame` stays false and the HUD-less input to DLSS-G is null (:2176).

### 1.7 Shutdown

`CHW::DestroyDevice` calls `m_dlssgBridge.PreSwapChainRelease()` before releasing the swap chain, then `Destroy()` (dx10HW.cpp:300-306). `Destroy` (:2320) **stops and joins the pacer thread first** (the pacer's `PresentTextureLocked` uses the swap chain, lists, slots and fences), then `PreSwapChainRelease` (:2285): `DrainPendingPresents(true)` + `WaitForGpuIdle()` (:2247, signals both queues and waits on both fences), release the NGX feature, shared scene buffers, swap chain buffers/proxy, command lists/allocators, fences, timers. `DrainPendingPresents` (:562) waits until the pacer queue is empty and not busy; after 1 s it warns (`DrainPendingPresents: pacer still busy after 1 s`) and after 5 s it is a **FATAL** error, because callers then free resources the pacer still uses (:582-608). It never waits from the pacer thread itself (:568-571). Fence operation failures are logged once as `! [DLSS-G Bridge] Fence operation failed (ignored): ...` (`CheckFenceHr`, :59-66).

---

## 2. PiP scopes (second scene render through the lens)

### 2.1 Game-side state: when PiP is active and what FOV the scope view gets

Per frame, `CActor::UpdateCL` ([ogsr_engine/xrGame/Actor.cpp:820-846](../ogsr_engine/xrGame/Actor.cpp#L820)):

- `Is3dssZoomed = !IsRotatingToZoom() && IsScopeAttached() && Is3dssEnabled()` (:837). `CWeapon::Is3dssEnabled()` ([ogsr_engine/xrGame/Weapon.cpp:2093-2097](../ogsr_engine/xrGame/Weapon.cpp#L2093)) is true when the script-set shader param `s3ds_param_2.w != 0`, not in grenade-launcher mode, and `g_3d_scopes` is on (`AF_3D_SCOPES`, [ogsr_engine/xrGame/console_commands.cpp:1684](../ogsr_engine/xrGame/console_commands.cpp#L1684)). `s3dss.script` writes `s3ds_param_2 = (hue, zoom, min_zoom, zoom)` from the weapon/scope config keys `3d_*` ([Game/Resources_SoC_1.0006/gamedata/scripts/s3dss.script:81](../Game/Resources_SoC_1.0006/gamedata/scripts/s3dss.script#L81)) and zeroes it when no 3D scope is active (:51).
- With `r_3dss_pip 1`, `g_3dss_pip_fov = PipScope_ScopeFov(weapon, &g_3dss_pip_optical)` (:840) and `PipScope_UpdateZoom` keeps PiP alive from `r_3dss_pip_lens_ramp` of the raise-to-eye motion onwards and while lowering the weapon ([Weapon.cpp:2566-2596](../ogsr_engine/xrGame/Weapon.cpp#L2566)).
- `CActor::currentFOV` returns plain `g_fov` while PiP-zoomed (the main view keeps the normal FOV; only the lens view is magnified) ([Actor.cpp:765-777](../ogsr_engine/xrGame/Actor.cpp#L765)).
- Mouse sensitivity while zoomed blends toward `g_3dss_pip_fov` by `r_3dss_pip_zoom_sens * g_3dss_pip_aim_k` ([ogsr_engine/xrGame/ActorInput.cpp:320-325](../ogsr_engine/xrGame/ActorInput.cpp#L320)).
- HUD: `CWeapon::GetHudFov` ([Weapon.cpp:2123-2177](../ogsr_engine/xrGame/Weapon.cpp#L2123)) computes the HUD FOV while aiming (fixed `r_3dss_pip_hud_fov` if > 1, else derived from `r_3dss_pip_scope_size`) and `g_3dss_pip_z_shift = z_offset * zoomRotationFactor`, applied to the HUD transform in [ogsr_engine/xrGame/player_hud.cpp:1044-1050](../ogsr_engine/xrGame/player_hud.cpp#L1044) and reset each camera update ([ActorCameras.cpp:284-286](../ogsr_engine/xrGame/ActorCameras.cpp#L284)). Pitch inertion is damped while raising a PiP scope ([HudItem.cpp:834-842](../ogsr_engine/xrGame/HudItem.cpp#L834)).

**Scope view FOV** — `PipScope_ScopeFov` ([Weapon.cpp:2546-2564](../ogsr_engine/xrGame/Weapon.cpp#L2546)):

- **Script-driven dynamic zoom** (`scope_dynamic_zoom = true`, parsed in [WeaponMagazined.cpp:1220-1236](../ogsr_engine/xrGame/WeaponMagazined.cpp#L1220); OGSR GA style, where the script keeps the *current* zoom in `s3ds_param_2.w` and the engine zoom factor stays 1.0): `fov = atan(tan(g_fov/2) / zoom) * 2`, i.e. base FOV divided by the zoom — a **true optical zoom**; `g_3dss_pip_optical = true`, which makes the engine export `s3ds_pip_params.y = 2` so the lens shader skips its digital zoom and parallax ([r4.cpp:61-72](../ogsr_engine/Layers/xrRenderPC_R4/r4.cpp#L61); shader branch [3dss_reticle.ps:793-798](../Game/Resources_SoC_1.0006/gamedata/shaders/r3/3dss_reticle.ps#L793)).
- **Other scopes**: engine zoom factor — `atan(tan(g_fov/2)/zoomFactor)*2` with the `ogse_wpn_zoom_system` feature, else `zoomFactor * 0.75` — clamped to [2, g_fov].

### 2.2 The second render pass

`CRender::Calculate` ([ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp:545-557](../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L545)) calls `RenderPipScopePass()` (:410) **before** the main `CalculateInternal()`. The pass runs only when `ps_r_3dss_pip && Is3dssZoomed && g_3dss_pip_fov > 1.f` and not on the first frame after reset / precache / skipped frames (:419-424).

`RenderPipScopePass` (:410-543):

1. Saves FOV, projection, view-proj caches and `ViewBase`.
2. Computes the PiP FOV from `g_3dss_pip_fov` and `r_3dss_pip_res_scale`: the scope view is rendered at `pip_fov = 2*atan(tan(scope_fov/2)/rs)` (capped at 110 deg), i.e. the resolution scale is implemented as FOV scaling, and the matching UV zoom happens in the lens pixel shader via `s3ds_pip_params.z` (:446-456, 3dss_reticle.ps:804-805). The effective value is exported as `g_3dss_pip_res_scale_eff`.
3. Computes a tight **scissor rect** and **culling frustum** around the lens on screen (size derived from `r_3dss_pip_hud_fov`/`r_3dss_pip_scope_size` times `g_3dss_pip_lens_scale_eff`, clamped; full-screen rect while the weapon is still moving to the eye, `g_3dss_pip_aim_k < 0.999`) (:458-480). The rect lives in `m_PipScissorRect`; `ApplyPipScissor`/`ApplyPipScissorScaled` (:378-408) set the GPU scissor when `r_3dss_pip_scissor` is on.
4. Sets `m_bRenderingPipScope = true`, sets `Device.fFOV = pip_fov`, rebuilds projection with the environment far plane, builds the culling frustum, resets contexts and per-frame target marks (`ResetPipFrameMarks`, r4_rendertarget.h:223), then runs a full `CalculateInternal()` + `Render()` — the entire scene is rendered a second time through the lens.
5. Restores everything and sets `m_bPipScopeReady = true`.

What differs inside the PiP pass (`m_bRenderingPipScope` / `IsRenderingPipScope()`):

- HOM (vis occlusion) is bypassed — everything visible ([HOM.cpp:290](../ogsr_engine/Layers/xrRender/HOM.cpp#L290), :327).
- The static pass skips `HOM.DispatchRender` (:28 in r2_R_calculate.cpp); static calculation for the main view is skipped while PiP-zoomed ([r4.cpp:977-980](../ogsr_engine/Layers/xrRenderPC_R4/r4.cpp#L977)).
- Lights are tagged with `Device.dwFrame | 0x80000000` during the PiP pass so they are re-exported instead of skipped ([Light_DB.cpp:127-130](../ogsr_engine/Layers/xrRender/Light_DB.cpp#L127), r2_R_calculate.cpp:317).
- Sun: cascades are computed against the **main view's** inverse transform when sharing (`GetPipSunInvFull`, [render_phase_sun.cpp:52](../ogsr_engine/Layers/xrRenderPC_R4/render_phase_sun.cpp#L52)); scissored accumulation (:353-381); `accumulate_only` re-uses the PiP sun shadowmaps in the main pass when `r_3dss_pip_share_sun` (:388-420, used at [r4_R_render.cpp:471](../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L471)).
- Rain: same sharing via `r_rain.apply_only` when `r_3dss_pip_share_rain` ([r4_R_render.cpp:450-464](../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L450)); in the PiP pass rain splash animation uses `dt = 0` and rain calculation runs once per frame total ([dxRainRender.cpp:127](../ogsr_engine/Layers/xrRender/dxRainRender.cpp#L127), :203).
- Details/grass render in the PiP pass only if `r_3dss_pip_details` ([r4_R_render.cpp:404](../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L404)); shadow-map visibility solver and light-vis updates run only in the main pass ([r4_R_render.cpp:381](../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L381), [r2_R_lights.cpp:31](../ogsr_engine/Layers/xrRenderPC_R4/r2_R_lights.cpp#L31), :233, :265).
- TAA/DLSS jitter and temporal history reset are skipped in the PiP pass ([r4_R_render.cpp:303-315](../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L303)); SSR in the PiP pass writes zero temporal weight so it never pollutes the main SSR targets ([r4_rendertarget_phase_combine.cpp:104-125](../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp#L104)).
- Sky motion-vector history is kept per pass so the main view doesn't get zero sky mvecs ([dxEnvironmentRender.cpp:198-201](../ogsr_engine/Layers/xrRender/dxEnvironmentRender.cpp#L198)).
- Wallmark lifetime is advanced only by the main pass ([WallmarksEngine.cpp:429-452](../ogsr_engine/Layers/xrRender/WallmarksEngine.cpp#L429)).
- HUD UI query and actor/world light-vis are not rendered in the PiP pass ([r4_R_render.cpp:171](../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L171), :257; phase_combine.cpp:170).

### 2.3 Combine: getting the PiP image into the lens

In `CRenderTarget::phase_combine` ([r4_rendertarget_phase_combine.cpp](../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp)):

- **PiP pass** (:223-267): bullet tracers are rendered into the PiP frame (`RenderPipBullets`, defined in [Level.cpp:432-443](../ogsr_engine/xrGame/Level.cpp#L432)), optional SMAA if `r_3dss_pip_smaa` and full display size (:240), then the combined PiP frame is copied/resolved into `rt_Generic_combine_scope` (`$user$generic_combine_scope`, [r2_types.h:27](../ogsr_engine/Layers/xrRenderPC_R4/r2_types.h#L27), :245-257).
- **Main pass** (:265-311): when `IsPipScopeReady()`, `upscaled_3dss` is forced true (the 3DSS upscale path is replaced by the real PiP texture) and bullets are rendered into `rt_Postprocess_0` before the scope HUD (:297-311); `g_3dss_pip_bullets_rendered` prevents double rendering in `CLevel::OnRender` ([Level.cpp:455-459](../ogsr_engine/xrGame/Level.cpp#L455)).
- The lens element (element_4 of the `3dss` shader) samples `$user$generic_combine_scope` as `s_prev_frame` ([3dss.s:70-71](../Game/Resources_SoC_1.0006/gamedata/shaders/r3/3dss.s#L70)); element_2 uses `$user$generic_combine` (:55-56) for the non-PiP path.

### 2.4 Shader side

Files under [Game/Resources_SoC_1.0006/gamedata/shaders/r3/](../Game/Resources_SoC_1.0006/gamedata/shaders/r3/):

- `3dss.s` — shader script. `element_0` is the lens mesh pass with `: scopelense(true)` (:5) — this flag (`iScopeLense`, [Shader.h:122](../ogsr_engine/Layers/xrRender/Shader.h#L122)) is what the engine uses to recognize the lens (`pec_is_scope_lense`, SkeletonX.cpp:908). `element_1` writes depth through the stencil mask. The reticle elements route **by lens texture name** (:23-28): contains `susat` -> `3dss_reticle_susat` (GS+PS); contains `3dss_pso` -> `3dss_reticle_pso` (PS); anything else -> `3dss_reticle`. `models_lense_scope.s` just re-exports `3dss` (a HUD model can name the shader `models_lense_scope`).
- `3dss_reticle.ps` / `3dss_reticle_pso.ps` / `3dss_reticle_susat.ps` — the lens pixel shaders (based on Shader 3D Scopes by LVutner/party_50). They read `s_prev_frame` (the PiP/main combine RT), `s_main_scene` (`$user$generic0`) for the 3D-lit scope ring, and `s3ds_pip_params` (:55): `x` = 3D body on, `y` = 0 off / 1 PiP / **2 = true optical zoom** (skips digital zoom and fake parallax, :793-798), `z` = res scale, `w` = lens scale (:479, :538, :804). With `y <= 0.5` they fall back to the classic 2D-upscale behavior. Glass bend, dispersion, mirror rim, SUSAT/PSO funnel parameters come from `pip_optics_config.h` (also `PIP_PUPIL_WALL_LIGHT`; can override `PIP_SCOPE_TRANSMISSION`). The S3DSS glass reflection (`REFLECTIONS_FACTOR`, always 0 in this fork) and its cube map were removed.
- `pip_eyecup.h` — shared vertex-shader code for the 3D eyecup: radial scale of the eyecup mesh around the lens center/axis/radius, with ramps, plus tangent/normal fixup; used by `deffer_model_hud_bump.vs` and `deffer_model_hud_flat.vs` (both deform eye-space position and motion vectors with current and previous frame constants).

### 2.5 3D eyecup and exit pupil

- When the lens visual is inserted into the HUD dsgraph while zoomed, `PipEyecup_OnLensInserted` is called ([r__dsgraph_build.cpp:248](../ogsr_engine/Layers/xrRender/r__dsgraph_build.cpp#L248) -> [SkeletonX.cpp:1584](../ogsr_engine/Layers/xrRender/SkeletonX.cpp#L1584)).
- [SkeletonX.cpp](../ogsr_engine/Layers/xrRender/SkeletonX.cpp) fits the lens geometry on the CPU from the shared vertex copy: `PipLensFit` (:659) does an affine UV->position fit (`c, du, dv, dominant bone, rms`) for vertices with `u <= 1.5` (the 2D overlay has u > 1.5); `pec_calibrate` (:916) derives lens center, axis, radius (0.25*(|du|+|dv|)), eyecup rim/ring/tube radii and the scope-body submesh.
- Only lenses whose texture name contains `susat` or `3dss_pso` get the growing eyecup and pupil shadow — `pec_is_eyecup_scope` (:896-906), the same rule as the shader routing in 3dss.s.
- Per frame `pec_update_view` (:1248) computes the `pip_eyecup_*` constants (lens center/axis/radius/scale K in HUD view space, previous-frame copies for motion vectors, body scale) and the **exit pupil shadow** `pip_eyecup_p` (:1284-1392) as a "tube" (`Tube*` in [pip_dlssg_math.h](../ogsr_engine/Include/pip_dlssg_math.h), unit-tested in `tests/test_pupil_tube.cpp`): the image fills a field circle that slides inside the glass; outside it the shader shows the dark inside of the scope; the reticle is painted on the glass and does not move. Only the eye-to-glass geometry drives it, so the weapon motion (ImmersionMotion, section 3, with the aiming hinge) is what produces the effect: the shift is the sideways eye offset from the lens axis (glass radii) taken against its value at full aim, times `r_3dss_pip_pupil_shift`, towards the eye's side; the field radius shrinks with the eye distance against its value at full aim (`r_3dss_pip_pupil_relief`, tunnel); with `r_3dss_pip_pupil_tunnel 1` (default) it closes to a fully dark glass, at `r_3dss_pip_pupil_close_near` when the eye comes nearer (the kick) and at the gentler `r_3dss_pip_pupil_close_far` when it goes farther (the aim-in mount), and the soft edge closes with it (`TubeFieldRadiusClosing`, `TubeFieldWithEdge`; 0 keeps the curve before, which never reaches 0). The default `r_3dss_pip_pupil_tunnel 2` replaces the field circle with an exit-pupil model: the eye offset in exit-pupil radii and an axial term are passed as `pip_eyecup_e`/`_f` (`PEC_E`, `PEC_F`); per glass point the shader moves the field circle half the eye offset away from the eye (a soft gradient on that side, a tunnel for a wrong distance), cuts the parallax crescent of the far tube end on the other side, and darkens all only once the eye leaves the exit pupil (`pip_pupil_visibility`, the same as `pipdlssg::PupilVisibility`); a defocus blur, eased in on the flat centre only, clears as the eye comes to its place. Both rest values come from geometry each frame (:1313): `CHudItem::UpdateHudAdditional` (`ogsr_engine/xrGame/HudItem.cpp:1280`) builds the HUD transform once more with the aim offsets of the last aim at their target, and exports the eye carried by visible·ideal⁻¹ (`s3ds_pip_rest`, camera-relative world, w = 1 once the weapon has been aimed); measured against the visible glass it is where the eye sits with the weapon exactly in its aim pose, with every motion of the frame (the aim-in still on its way, ImmersionMotion sway, approach error and kick, wall collision) taken out. Nothing is learnt, so every aim, the first after starting the game included, behaves the same. No spring on the geometry. The shader gets `(shift.xy, field radius, edge)`, slides the PiP image (`scope_tc`) by the shift and darkens outside the field circle; `r_3dss_pip_pupil 0` writes zeros and the static funnel returns. `r_3dss_pip_pupil_info` prints the state, `r_3dss_pip_pupil_log 1` writes one line per frame after an aim-in and after shots (:1363). Weapon motions that drive it from the game side: the aligned PiP aim-in `g_pip_aim_align` (`ogsr_engine/xrGame/HudItem.cpp:918`), the aim-in approach error `g_immersion_aim_settle` and mount `g_immersion_aim_mount`, and the visual shot kick `g_pip_kick` (section 3, rule 9; the kick is applied after `sway_world` is cached so the shot ray and the scope-axis arc do not see it).
- The constants are bound to shaders in [Blender_Recorder_StandartBinding.cpp:421-422](../ogsr_engine/Layers/xrRender/Blender_Recorder_StandartBinding.cpp#L421) and registered at :885-892 (`pip_eyecup_c/a/s/t/c_old/a_old/b`, per-draw `pip_eyecup_d` set in `CSkeletonX::_Render`, `pip_eyecup_p`).
- The lens/body scale ramps with the raise-to-eye motion: `PipScope_UpdateFrame` ([Weapon.cpp:2511-2537](../ogsr_engine/xrGame/Weapon.cpp#L2511)) sets `g_3dss_pip_aim_k` (0..1 from `r_3dss_pip_lens_ramp`), `g_3dss_pip_lens_scale_eff = 1 + (lens_scale-1)*k`, `g_3dss_pip_body_eff`; the renderer reads these in `RenderPipScopePass` and the `s3ds_pip_params` export (r4.cpp:61-72).

### 2.6 Per-weapon config (`pip_scopes.ltx`)

`$game_config$\pip_scopes.ltx` ([Weapon.cpp:2361](../ogsr_engine/xrGame/Weapon.cpp#L2361); template at [Game/Resources_SoC_1.0006/gamedata/config/pip_scopes.ltx](../Game/Resources_SoC_1.0006/gamedata/config/pip_scopes.ltx)): section = weapon section; keys `lens_scale` (1..2.5), `body` (0..1, eyecup_body for SUSAT/PSO), `z_offset` (-0.15..0.20 m). Used only when `r_3dss_pip_cfg 1` (default; xrRender_console.cpp:112), looked up by `pip_cfg_find` (:2394) in `PipScope_ZOffset` (:2598), `PipScope_UpdateFrame` (:2511). Console: `r_3dss_pip_cfg_info` / `r_3dss_pip_cfg_save` / `r_3dss_pip_cfg_reload` ([xrRender_console.cpp:1032-1034](../ogsr_engine/Layers/xrRender/xrRender_console.cpp#L1032), implemented in `PipScopeCfg_Command` [Weapon.cpp:2606-2655](../ogsr_engine/xrGame/Weapon.cpp#L2606)).

The string helpers and ranges now live in [ogsr_engine/Include/pip_dlssg_math.h](../ogsr_engine/Include/pip_dlssg_math.h) (`ToLowerAscii` :72, `TrimLtx` :82, `kLensScaleMin/Max` etc. :67-69), used by `pip_lower`/`pip_trim` ([Weapon.cpp:2357-2359](../ogsr_engine/xrGame/Weapon.cpp#L2357)) and the `clampr` calls in `pip_cfg_load` (:2384-2388); covered by the `PipCfgStrings`, `PipCfgValidator` and `PipCfgShipped` suites ([tests/test_pip_cfg.cpp](../tests/test_pip_cfg.cpp), run with `tests\run_tests.cmd`).

---

## 3. ImmersionMotion (camera and HUD weapon motion)

Damped-spring motion for the first-person camera and the HUD weapon, in `xrGame` only (no renderer or shader changes). Console commands and the PiP sway values are in [.github/PIP_DLSSG.md](../.github/PIP_DLSSG.md) (section ImmersionMotion). The feature author's parameter document is the specification: the values below are spec, not free tuning (see [PR_TESTING.md](PR_TESTING.md), rule 1).

### 3.1 Hooks

| Function | Called from | What it does |
| :--- | :--- | :--- |
| `CImmersionMotion::UpdateAndApplyCamera` (`ogsr_engine/xrGame/ImmersionMotion.cpp:209`) | `ogsr_engine/xrGame/ActorCameras.cpp:437` | Steps the camera springs and adds their offset to the camera `point`/`dangle` |
| `CImmersionMotion::UpdateWeapon` (`ImmersionMotion.cpp:520`) | `ogsr_engine/xrGame/HudItem.cpp:1273` | Steps the per-slot weapon springs and sways the HUD transform |
| `CImmersionMotion::GetSwayWorld` (`ImmersionMotion.cpp:1032`) | `ogsr_engine/xrGame/player_hud.cpp:1056` | Returns the sway applied to a HUD slot, used to recover the unswayed shot ray |
| `SImmersionSpring::Step` (`ImmersionMotion.cpp:118`) | the springs | Calls `pipdlssg::AnalyticDampedSpringStep` (`ogsr_engine/Include/pip_dlssg_math.h:72`), unit-tested in `tests/test_immersion_spring.cpp` |

### 3.2 Rules the code must keep

1. **The camera hook runs on the scheduler, not once per rendered frame.** It can be called several times within the same millisecond (`same_tick`, `ImmersionMotion.cpp:235`). A repeated call skips the spring step (`:269`) but must still apply the current spring state to `point`/`dangle` (the block after it). An early return that skips the apply makes the motion depend on how often the scheduler calls the hook: in PR #8, fix round 7 did this and produced about 3x the hip-fire camera roll.
2. **Derivatives use the real elapsed time; only the spring step uses the clamped time** (`rdt`, `cdt`, `:220-221`). Replays use a fixed step (`ImmersionReplay::FixedDt`).
3. **Shots use the unswayed ray.** Only the visible weapon (model, muzzle flash, attachments) sways. `player_hud.cpp:297-340` rebuilds `vShotPoint`/`vShotFD` from the swayed transform and `GetSwayWorld`; the actor fires along it (`ogsr_engine/xrGame/Actor_Weapon.cpp:88-89`) and the laser follows it (`ogsr_engine/xrGame/Weapon.cpp:1023-1034`). Without a sway record (`bShotClean` false) the visible pair is used. Exception: with `g_immersion_shot_axis 1` the shots follow the visible weapon on purpose (see [PIP_DLSSG.md](../.github/PIP_DLSSG.md#scope-axis-g_immersion_shot_axis-1)): hip fire takes the visible pair, aiming turns the screen centre by the clean-to-visible arc (`ogsr_engine/xrGame/Actor_Weapon.cpp:86-102`), and the PiP image follows the same direction (`ogsr_engine/xrGame/Actor.cpp:793`). The default 0 keeps this rule unchanged.
4. **Weapon sway inside a PiP scope while aiming is intended.** It is reduced, not removed, the same as with iron sights, and since Dec 2026 twice the PR #8 iron-sight amounts: multipliers at `ImmersionMotion.cpp:575-578`, limits at `:799-806`; they follow the aim factor with a lag (`z_mult`, `:566`) while the pivots follow it directly. A review in PR #8 treated it as a bug and removed it; the specification defines it. The PiP exit pupil reads its effect from the eye-to-glass geometry this motion produces.
5. **The camera stays still while aiming.** `g_immersion_ads_keep` defaults to 0 and is forced to 0 with a 3D PiP scope (`:336`, `:471`).
6. **Spring constants from the specification:** rotation omega 16.5, zeta 0.62; roll omega 10.8, zeta 0.58; position omega 15, zeta 0.68 (`:742-747`), before the mass and the hip/aim stiffness and damping settings.
7. **The springs re-seed without an impulse** on a level change, quick load, actor change, teleport or a hook gap over 0.25 s (`:229-245`).
8. **While aiming the weapon hangs on a hinge** (`ImmersionMotion.cpp:651-663`, `:858-899`). Camera turns rotate it about a point on the line from the wrist of the hand on the trigger to the muzzle, `g_immersion_aim_pivot` of the way (default 0.2, about the magazine: the barrel leads and the eyepiece swings behind; 0 = the wrist) (`r_hand`, or `bip01_r_hand`; `player_hud::item_frame_in_trans`, `ogsr_engine/xrGame/player_hud.cpp:1518`, gives the hand and the item in the frame the sway acts in), the turn-coupled X/Y slide fades out with the aim factor, and the roll axis runs through the weapon's fire point (the bore). The front leads the turn from the hip and aiming (`g_immersion_ads_lead` 1; 0 = lag, the PR #8 hip behaviour); hip fire keeps its fixed pivots and the PR #8 amount, applied progressively (`g_immersion_hip_turn_soft` of it on slow turns, all of it from 6 rad/s). The hip and aiming springs are set apart (`:735-747`, `pipdlssg::BlendHipAds`): the hip uses `g_immersion_wpn_stiffness`/`_damping`, full aim only `g_immersion_ads_stiffness`/`_damping`, blended by the lagged aim factor, so the hip can be made heavier without changing the aim. Without the hand bone or a fire point the earlier pivots on the sight line stay. `g_immersion_hinge_info` prints the points at the next full aim (`:851`).
9. **Aim-in approach error, mount and shot kick are their own springs.** When aiming starts (`IsZoomed` edge) the weapon gets an offset from `pipdlssg::AimApproachError` (motion of the last ~0.5 s: `m_move_mem`, `m_turn_mem_*`; stance; a per-aim hash) that settles on a spring (`:655-702`), and a mount from `pipdlssg::AimMountProfile` (`:677-707`; the same inputs plus the aim factor at the click): a forward push away from the eye, and a side offset after a turn, full at the click and brought back to the eye in one smooth move (`pipdlssg::AimMountDecay`; shown with the aim factor, so it rises with the move from the hip, and the stock beds at the end). Both are added outside the clamps, scaled by the aim factor, and are part of `sway_world`, so shots follow them. The shot kick (`OnShotKick`, `:937`; `pipdlssg::ShotKickPeaks`) runs on underdamped springs (`kKickOmega`, `kKickZeta`, `:71`) applied after `sway_world` (`:900`): muzzle rise and side jump about `g_immersion_kick_shoulder`, roll about the bore. Both variations come from counters, so replays repeat them.

### 3.3 Testing

- Unit tests: spring maths and replay-script parsing (`tests/test_immersion_spring.cpp`, `tests/test_immersion_replay.cpp`).
- In game: replay scenarios in `tools/immersion_test/scenarios/` (hip-fire and ADS flicks at 30/60/144 FPS, fine aiming, walking while aiming, zoom transitions, firing, movement), compared between two builds with `tools/immersion_test/analyze.py`. See the [README](../tools/immersion_test/README.md) and [CONTRACT.md](../tools/immersion_test/CONTRACT.md).
- Any change to motion behaviour needs an A/B against the reference build first: [PR_TESTING.md](PR_TESTING.md).

---

## 4. File map (changes vs upstream `034e05a`)

Engine — DLSS-G bridge:

| File | Role |
| :--- | :--- |
| `ogsr_engine/Layers/xrRenderDX10/dx11_dlssg_bridge.h/.cpp` | The bridge: D3D11.4<->D3D12 interop, two queues, three shared fences, pacer thread, NGX lifecycle + backoff, ReShade pass, CSV log, shutdown |
| `ogsr_engine/Layers/xrRenderDX10/dlssg_ngx_wrapper.h/.cpp` | Thin wrapper over NVSDK NGX D3D12 (`Init`/`EnsureFeature`/`EvaluateSingleFrame`/`ReleaseFeature`/`Shutdown`) + `DlssGCameraData` |
| `ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp` | Tries the bridge in `CreateSwapChain2`, native fallback, `AcquireBackBufferSurface`/`PresentSwapChain`/`ResizeSwapChainBuffers` wrappers, `SetMaximumFrameLatency(1)` on bridge path, teardown order |
| `ogsr_engine/Layers/xrRenderDX10/dx10SH_RT.cpp` | Base RT uses `HW.AcquireBackBufferSurface` |
| `ogsr_engine/Layers/xrRender/HW.h` | `CHW::m_dlssgBridge` member + wrapper declarations |
| `ogsr_engine/xr_3da/device.cpp` | `DlssGBridge_WaitBeforeInput()` at the top of the message loop, before input sampling |
| `ogsr_engine/xr_3da/ReShadeCompat.cpp` | ReShade addon: routes D3D12 runtime, effects and effects-state to the bridge hooks |
| `ogsr_engine/xr_3da/x_ray.cpp` | `init_reshade()` in `Startup`; resets the `s3ds_pip_params` export |
| `ogsr_engine/xr_3da/Xr_input.cpp` | mouse buffer 64 -> 4096 (late input sampling with the pacer) |
| `ogsr_engine/Layers/xrRenderPC_R4/r4.cpp` | `s3ds_pip_params` constant export; skip static pass while PiP-zoomed; `BeforeBackbufferWrite` in `Clear`; `PresentSwapChain` in `End` |
| `ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget.cpp` | `BeforeBackbufferWrite` on first base-RT bind (phase_pp) |
| `ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp` | PiP branches in `phase_combine`; DLSS-G camera capture + `CaptureSceneInputs`; PiP RT -> `rt_Generic_combine_scope` |
| `ogsr_engine/Layers/xrRenderPC_R4/xrRender_R4.vcxproj(.filters)` | adds the bridge/wrapper sources to the R4 project |

Engine — PiP scopes:

| File | Role |
| :--- | :--- |
| `ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp` | `RenderPipScopePass`, `Calculate`/`CalculateInternal` split, scissor helpers, PiP-aware light export/static pass |
| `ogsr_engine/Layers/xrRenderPC_R4/r4.h` | PiP state members (`m_bRenderingPipScope`, scissor rect, ready flags) + accessors |
| `ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp` | pass guards (details, jitter, light-vis, sun/rain sharing, scissor) in `Render` |
| `ogsr_engine/Layers/xrRenderPC_R4/r2_R_lights.cpp` | skip shadow-map visibility in the PiP pass, scissor around shadow maps |
| `ogsr_engine/Layers/xrRenderPC_R4/render_phase_sun.cpp/.h` | `accumulate_only`, `last_active`, PiP sun frustum from the saved main-view transform, scissored cascades |
| `ogsr_engine/Layers/xrRenderPC_R4/r4_R_rain.cpp` | rain in the PiP pass uses the saved main-view FOV when sharing, `apply_only` for reuse, scissor |
| `ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_accum_direct.cpp`, `r4_rendertarget_phase_bloom.cpp` | skip volumetric sunshafts / bloom in the PiP pass |
| `ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget.h` | `ResetPipFrameMarks`, `rt_Generic_combine_scope` |
| `ogsr_engine/Layers/xrRender/HOM.cpp` | HOM bypassed during the PiP pass |
| `ogsr_engine/Layers/xrRender/Light_DB.cpp` | light re-export tag for the PiP pass |
| `ogsr_engine/Layers/xrRender/WallmarksEngine.cpp` | wallmark aging only in the main pass |
| `ogsr_engine/Layers/xrRender/dxEnvironmentRender.cpp` | per-pass sky motion-vector history |
| `ogsr_engine/Layers/xrRender/dxRainRender.cpp` | rain calc once per frame, splash dt=0 in PiP pass |
| `ogsr_engine/Layers/xrRender/r__dsgraph_build.cpp` | lens insert hook `PipEyecup_OnLensInserted`; scope HUD routing |
| `ogsr_engine/Layers/xrRender/SkeletonX.cpp/.h`, `PipEyecup.h` | eyecup calibration (CPU vertex copy, UV fit), per-frame constants, exit-pupil simulation, per-draw body flag |
| `ogsr_engine/Layers/xrRender/SkeletonCustom.cpp` | per-pass frame tag for animated wallmarks so the PiP pass doesn't hide them in the main view |
| `ogsr_engine/Layers/xrRender/Blender_Recorder_StandartBinding.cpp` | binds `pip_eyecup_*` constants |
| `ogsr_engine/Layers/xrRender/xrRender_console.cpp/.h` | all `r_dlssg*` / `r_3dss_pip*` / `r_3dss_pip_pupil*` commands, `DLSSG_MODE_*`, `CCC_DlssGMode` clamping |
| `ogsr_engine/xrGame/Actor.cpp` | `Is3dssZoomed`, `g_3dss_pip_fov`, PiP `currentFOV`, per-frame updates |
| `ogsr_engine/xrGame/Weapon.cpp/.h` | `Is3dssEnabled`, `GetHudFov` PiP branch, `PipScope_ScopeFov`/`UpdateZoom`/`UpdateFrame`/`ZOffset`, `pip_scopes.ltx` load/save, cfg commands |
| `ogsr_engine/xrGame/ActorInput.cpp` | mouse sensitivity blend while PiP-zoomed |
| `ogsr_engine/xrGame/ActorCameras.cpp`, `HudItem.cpp`, `player_hud.cpp`, `Level.cpp` | z-shift reset/apply, pitch inertion damping, `RenderPipBullets` |

Engine — ImmersionMotion:

| File | Role |
| :--- | :--- |
| `ogsr_engine/xrGame/ImmersionMotion.h/.cpp` | Camera and weapon springs, hooks, per-slot sway record |
| `ogsr_engine/xrGame/ImmersionReplay.h/.cpp` | Replay scripts, fixed step, per-frame CSV for the in-game autotests |
| `ogsr_engine/xrGame/firedeps.h` | `vShotPoint`/`vShotFD`/`bShotClean`: the unswayed shot pair |
| `ogsr_engine/xrGame/ActorCameras.cpp`, `HudItem.cpp`, `player_hud.cpp`, `Actor_Weapon.cpp`, `Weapon.cpp/.h` | Hook call sites, clean shot ray, laser direction |
| `ogsr_engine/xrGame/console_commands.cpp` | `g_immersion_*` and `immersion_replay*` commands |

Resources:

| File | Role |
| :--- | :--- |
| `Game/Resources_SoC_1.0006/gamedata/shaders/r3/3dss.s` | lens/reticle shader script, texture-name routing (`susat`/`3dss_pso`/generic), `s_prev_frame` RT binding |
| `.../r3/3dss_base.gs/.ps`, `3dss_zwrite.ps`, `3dss_lplanes.ps`, `3dss_reticle.gs/.ps`, `3dss_reticle_pso.ps`, `3dss_reticle_susat.gs/.ps` | lens and reticle shaders (based on Shader 3D Scopes) |
| `.../r3/pip_eyecup.h`, `pip_optics_config.h` | eyecup vertex deformation shared code; optics tuning constants |
| `.../r3/deffer_model_hud_bump.vs`, `deffer_model_hud_flat.vs` | HUD vertex shaders applying the eyecup deformation |
| `.../r3/models_lense_scope.s` | alias so HUD models can use shader name `models_lense_scope` (= `3dss`) |
| `Game/Resources_SoC_1.0006/gamedata/scripts/s3dss.script` | reads `3dss_enabled` + `3d_*` from weapon/scope sections, exports `s3ds_param_1..4`/`mark_number`; call `s3dss.update()` every frame |
| `Game/Resources_SoC_1.0006/gamedata/config/pip_scopes.ltx` | optional per-weapon `lens_scale`/`body`/`z_offset` |

Shared pure logic, tests, test tooling:

| File | Role |
| :--- | :--- |
| `ogsr_engine/Include/pip_dlssg_math.h` | std-only helpers shared by the engine and the tests: `AutoOutputFps` (:23), `ResolveOutputFps` (:29), `RenderedFramePeriodQpc` (:37), `FovFromOpticalZoom` (:52), `ClampScopeFov` (:57), `ToLowerAscii` (:72), `TrimLtx` (:82), range constants (:18-20, :67-69); included by `dx11_dlssg_bridge.cpp` (:5) and `Weapon.cpp` (:7) |
| `tests/` | MSVC-only unit tests, no engine build: `run_tests.cmd` (builds `tests\*.cpp` to `tests\_build\tests.exe`, `/W4 /WX`), `mini_test.h` (`TEST`/`CHECK`/`CHECK_EQ`/`CHECK_NEAR`), `test_dlssg_pacing.cpp`, `test_pip_fov.cpp`, `test_pip_cfg.cpp` + `pip_cfg_check.h`, `main.cpp`, `test_env.h`; CI `tests` job in `.github/workflows/push.yml` |
| `tools/prepare_scope_test.ps1` | deploys the built exe + shaders to the OGSR GA test install, forces the scope settings, writes `_appdata_\pip_test.ltx`, optional `-Launch [-Save <name>]` |
| `tools/setup_swr_test.ps1` | builds the SWR 1.5 scope-test install (vanilla SoC + fork + SWR 1.5 + `scopes_swr.zip` from the `scopes` release) |
| `tools/check_scope_test_log.ps1` | scans the newest game log for the known problem lines of [BUILDING_AND_TESTING.md](BUILDING_AND_TESTING.md) section 4; exit code = number of failed checks |
| `docs/SCOPE_TEST_PLAN.md` | human in-game test scenarios (rendered image, input feel, bridge under real use) |
| `tools/immersion_test/` | ImmersionMotion in-game replay autotests: `run_replay.ps1`, `analyze.py`, `scenarios/*.imr` |
| `docs/PR_TESTING.md` | what a pull request that changes in-game behaviour must test and report |

Docs: `.github/README.md` (fork box), `.github/PIP_DLSSG.md` (user-facing reference), [BUILDING_AND_TESTING.md](BUILDING_AND_TESTING.md) (build, test installs, unit tests), [SCOPE_TEST_PLAN.md](SCOPE_TEST_PLAN.md) (human scenarios), [MODDING.md](MODDING.md) (adding PiP to a weapon).

## Próba Romeo na gałęzi feature/romeo-ads-optics

[Specyfikacja i testy](migracja/07_PROBA_PIP.md) dotyczą istniejącej ścieżki PiP. `RomeoTransition` przechowuje stan osobno dla każdego slotu. Jedna aktualizacja ruchu na klatkę renderowaną, nawrót z bieżącej pozy, brak stałego przesunięcia po zakończeniu krzywej. Nowa krzywa zastępuje wcześniejszy składnik mount. Zachować powrót do dotychczasowej ścieżki przy wyłączeniu zmian.

`HudItem.cpp` przekazuje współczynnik wejścia do `SkeletonX.cpp` przez `s3ds_pip_romeo_entry`. Dla trybu źrenicy 2 korekta dotyczy tylko przejścia i wymaga obu przełączników ruchu i pola. W ustalonym ADS ma pozostać pełna reakcja na zmianę położenia. `Actor.cpp` przekazuje do shaderów `s3ds_pip_romeo` z włączeniem łuku, pola, stanem ADS i postępem. Znak i scena gasną razem, pod dotychczasowymi warstwami połysku i brudu. Łuk pobiera barwę z przedniego widoku PiP. Zerowe przełączniki zachowują poprzednie zachowanie. Sprawdzać w grze łącznie z wpływem na czas klatki.

### Druga próba po filmie z #344

[Porównanie i specyfikacja #349](migracja/08_POROWNANIE_NAGRANIA.md) aktualizują zasady z pierwszej próby. `CHudItem::PipModelBlend` prowadzi skalę widocznego modelu oddzielnie od logicznego zoomu. `RomeoHudWeights` wyznacza osobne wagi dojścia osi i skali, od pozy przejętej przy nawrocie. W trakcie wejścia do korekty poprzecznej dochodzi ograniczenie wpływu zmiany głębokości. Po zakończeniu krzywej geometria może ponownie zgasić całe pole. Przy włączonym polu małe odchylenia w ustalonym ADS powodują słabsze rozmycie. Wszystkie trzy materiały korzystają z węższego pasa zagięcia przy włączonym g_pip_romeo_glass.

### Osobny ruch w PiP po filmie z #349

[Architektura i próby #354](migracja/09_ROMEO_ODDZIELNY_ADS.md) zastępują powyższy opis krzywych RomeoHudWeights. Stan `romeoads::Controller` należy do przedmiotu HUD. `CHudItem` prowadzi go raz na klatkę podczas wejścia, ADS i wyjścia, z uwzględnieniem pauzy i czasu powtórki. `PipModelBlend` przekazuje rozmiar do pola widzenia modelu i aktualizacji PiP. Przy aktywnym sterowniku `CImmersionMotion` stosuje odrębne ruchy modelu i kamery. Po zakończonym wyjściu sterownik się zeruje i wraca ruch przy biodrze. Stary wariant pozostaje dostępny po wyłączeniu zmian i poza zakresem PiP.

`s3ds_pip_romeo` przekazuje przełączniki i stan widoku. `s3ds_pip_romeo_view` z HUD przekazuje dodatkową głębokość, pionową część impulsu, otwarcie i aktywność. Podczas działania nowego pola `SkeletonX` pomija dotychczasowe zasłanianie. Materiały 3DSS korzystają ze wspólnej projekcji w `pip_romeo.h`. Próbki smugi pochodzą z przedniego widoku PiP. Warstwa tylnego odbicia pozostaje poza zakresem. Sprawdzać razem trzy materiały, przejścia przy odwróceniu kierunku, powrót do biodra i działanie przełączników osobno.

### PiP po nagraniu #354

[Próby i kryteria porównania #355](migracja/10_PIP_PO_NAGRANIU_354.md). Podczas przejścia stan HUD prowadzi rozmiar i widoczność osobno. Po aktualizacji HUD odświeżamy rozmiar obudowy. W `PipScope_UpdateZoom` bufor pozostaje aktywny podczas zmiany rozmiaru. Przy aktywnym sterowniku PiP `CWeaponMagazined::OnShot` przekazuje jedno zdarzenie bezpośrednio do `PipVisualPulse`. Poprzedni OnShotKick pozostaje dla pozostałych trybów. `Controller::UpdateWaves` ogranicza nałożone reakcje i rozdziela ruch od zasłonięcia.

Od #355 `s3ds_pip_romeo_view.y` zawiera znormalizowane zasłonięcie po zdarzeniu. Poprzednie znaczenie tej składowej jest nieaktualne. Program i komplet shaderów trzeba aktualizować razem. Nowy tunel uwzględnia ciągłe otwarcie w obu kierunkach. `romeo_front` rozdziela kanały barwne tylko na obwodzie sceny. Przy zmianach sprawdzić `romeo_pip.imr` oraz `romeo_pip_pulse.imr`, w tym reakcję bez ruchu modelu przy `g_pip_kick 0`.

### 16 grudnia 2026 · prowadzenie rąk w PiP od #357

Dla aktywnego trybu Romeo PiP ścieżka #357 zastępuje prowadzenie z #355. `CImmersionMotion::UpdateWeapon` składa przejście i zdarzenia z `romeo_ads.h` z reakcją na obrót i ruch boczny z `romeo_guidance.h`. Po wyliczeniu kości i nałożeniu warstw animacji, przed aktualizacją przyczepionego modelu, `player_hud::apply_pip_hands` odczytuje podpory i wywołuje `CImmersionMotion::SolvePipHands` z mechaniką z `romeo_hands.h`. Wykonywać tylko w końcowym przebiegu. Zachować wspólną sztywną transformację dłoni i przedmiotu. Unikać ponownego pobudzania podpór bezpośrednio obrotem widoku. Wspólny szkielet, oddzielne dłonie i brak drugiej podpory wymagają osobnych prób.

[Dowody i testy #357](migracja/11_RUCH_RAK_ADS.md) obejmują pochodzenie ustawień, ograniczenia modelu, dziennik `[romeo_hands]` i scenariusz `romeo_pip_hands.imr`.

### 16 grudnia 2026 · #359 zawias w trybie Romeo PiP

Wcześniejszy opis zawiasu `g_immersion_aim_pivot` dotyczy starszej ścieżki. Aktywne HasPipModelBlend kończy UpdateWeapon przed tym fragmentem. Od #359 w SolvePipHands poprzedni kierunek widoku jest rzutowany na osie aktualnego HUD. Shoulder::Step integruje obrót bazy raz na klatkę. Rig nadal dostaje tylko lokalny ruch podpór i zdarzenia. ArmPose składa ruch dłoni i obrót wokół barku w tej kolejności. Tę samą transformację trzeba uwzględnić przy aktualizacji obu rąk, macierzy przedmiotu i znacznika ruchu. Bez animacji nadgarstków sam obrót widoku nadal ma zmieniać orientację przedmiotu względem oka. Po zatrzymaniu jego wkład wygasa.

[Opis z testami i ograniczeniami](migracja/12_SEPARACJA_HUD.md) obejmuje punkt zastępczy, kontrolę osi po przyczepieniu i scenariusz `romeo_pip_joint.imr`. Zachowano działanie przy biodrze i obsługę PiP. Nie podłączano modelu HUD do szkieletu trzecioosobowego.

### 16 grudnia 2026 · #360 orientacja rąk w świecie gry

W PiP Romeo usunięto Shoulder i ArmPose z #359. W UpdateWeapon po odtworzeniu lokalnej pozy HUD należy osadzić ją w armView przed złożeniem m_transform. WorldArms zachowuje osie i prędkość kątową w świecie gry. ReadActorArms odczytuje punkty podparcia z obliczonego szkieletu aktora. Zachować kontrolę poprawności obu stron, obsługę braku kości i krok najwyżej raz na klatkę. Przy wyzerowaniu udziału nowej warstwy wynik ma odpowiadać bieżącej bazie oka. Zmianę bazy należy wliczyć do znacznika ruchu. SolvePipHands odczytuje nadgarstki w armView, żeby nie powtórzyć ruchu całego układu. Zachować obsługę przejęcia rąk przez skrypt, osobną ścieżkę przy biodrze i brak zapisu do szkieletu aktora.

[Opis działania i próby #360](migracja/13_RAMIONA_AKTORA.md) obejmują test ciała przy nieruchomym widoku i scenariusz `romeo_pip_body.imr`. Do diagnozy służy teraz `[romeo_root]` wraz z `[romeo_final]`.

### 17 grudnia 2026 · Dwie dłonie w PiP Romeo

Ta wersja zastępuje opisany wyżej układ WorldArms i armView z #360. W UpdateWeapon należy pobrać kąty FirstEye raz na klatkę i zachować przechył pozy HUD do kompensacji lokalnego przesunięcia. ReadActorArms czyta barki bez modyfikacji szkieletu. Pierwszą próbkę obu stron po ustaleniu ADS przyjmujemy za stan neutralny. Każda strona osobno wraca do spoczynku. Brak kości aktora nie blokuje ruchu wywołanego zmianą kierunku widoku.

SolvePipHands odczytuje punkty po animacji, przed przyczepieniem przedmiotu. Wspólny ruch podpór przesuwa model, ich różnica zmienia orientację. Zachować rozstaw nadgarstków oraz tę samą zmianę macierzy w znaczniku ruchu. Przy natywnym chodzie pominąć dodatkowy cykl kroku. Spoczynek pozostaje aktywny. Zachować pomijanie tej ścieżki przy przejęciu rąk przez skrypt i przy biodrze.

[Podparcie dłoni i próba porównawcza](migracja/14_PODPARCIE_DLONI.md) opisują przełącznik `g_pip_romeo_support`, warunki zapisu `[romeo_lens]` oraz rozróżnienie między zachowaniem Monolith a dodatkiem OGSR.

### 17 grudnia 2026 · Pęd chwytu po zatrzymaniu #368

W gałęzi PiP Romeo `Rig::Step` prowadzi dodatkowo `Carry` dla translacji środka chwytu i przechyłu. Wejście stanowią prędkości FirstEye w tej samej klatce co dotychczasowe wyprzedzenie. Zachować równoległe obliczenia oraz zasadę jednego kroku na klatkę. Przy braku ruchu widoku stan ma swobodnie wygasać. Nie zerować go przy każdym zatrzymaniu. Wyłączenie `g_pip_romeo_momentum` zeruje wyłącznie ten wkład. Progi i limit rejestracji `[romeo_stop]` służą wyłącznie pomiarowi. Numer klatki przekazywany przez `g_romeo_stop_frame` wybiera także próbkę `[romeo_lens]` w rendererze. [Opis obliczeń i sposobu weryfikacji](migracja/16_PED_PO_ZATRZYMANIU.md).

### 17 grudnia 2026 · Prowadzenie PiP na podstawie scope-axis

W trybach 1 i 2 `PanMotion` pobiera istniejące filtrowane prędkości widoku. Zachować niezależne stany dla obrotu, przechyłu i głębokości. Z wyliczać z wcześniejszego kąta. Nie dublować tego ruchu przez boczne przesunięcie `Guidance`, podparcie mierzone względem oka podczas postoju ani `Carry` z #368. Przy aktywnej warstwie ustawienia kroku nadal działają. `ComposePipPan` składa dwa obroty wokół osobnych punktów, a `SolvePipHands` dodaje niewielką szybką odpowiedź w trybie 1. Obie zmiany muszą trafić do znacznika ruchu.

[Próba porównawcza i sposób czytania logu](migracja/17_PROWADZENIE_PIP.md) zastępują próbki wyzwalane progiem zatrzymania z #368. Wpisy łączyć przez numer klatki. Odczyt myszy jest diagnostyczny i nie zmienia obsługi sterowania.

### 20 grudnia 2026 · Prowadzenie #366, wyjście i ostrość w PiP

Domyślnie `g_pip_romeo_366 1` wybiera pełne prowadzenie z #366. Nie sumować z nim Carry z #368 ani PanMotion z #373. Starsze tryby pozostają dostępne przy wartości 0. ActorInput przekazuje teraz również różnicę między kątami kamery przed i po obsłużeniu myszy. Zmiana trafia do Brake i obwiedni efektów. Zachować rozdzielenie myszy od odrzutu oraz jeden krok na klatkę. Przy braku wejścia nadal obliczać powrót. Nie wprowadzać filtra w torze kamery.

W `romeo_ads.h` wyjście ma jedną wagę dla wszystkich składowych pozy oraz osobny zegar zamknięcia tunelu. Impuls strzału z OnShot zasila niezależną obwiednię, także przy wyzerowanej animacji odrzutu. HudItem przekazuje wynik PipResponse pod kluczem `s3ds_pip_romeo_fx`. Stała `pip_romeo_fx` ma jawne powiązanie w Blender_Recorder_StandartBinding.cpp. Składowa X zmienia wyłącznie przesłonę. Y i Z to siła rozmycia od ruchu i strzału. W określa aktywność. Nie używać wzmocnionego odchylenia przy obliczaniu UV sceny lub znaku.

[Ustawienia i kontrola #366](migracja/18_ADS_I_OSTROSC.md) opisują testy ruchu i maski, warunki wyłączenia i ograniczenia.

### 20 grudnia 2026 · Reakcja na mysz w ADS PiP

Od #390 `g_pip_scope_axis 1` ma pierwszeństwo przed wyborem prowadzenia z #389. Sprężyny PanMotion dostają prędkość z filtra kamery, a amplitudę uwzględniają przed krokiem sprężyny. Wartość Z zależy od poprzedniego kąta. Nie dodawać drugiej odpowiedzi na obrót w Guidance, Carry, Brake ani w nadgarstkach. Brake pozostaje źródłem sygnału ostrości. Zachować osobną animację chodu, położenie spoczynkowe, reakcję na zdarzenia i wyjście z ADS. [Zakres zgodności i test](migracja/19_OBROT_SCOPE_AXIS.md).

### 20 grudnia 2026 · Ruch sceny pod siatką PSO i SUSAT

Od #391 W w `pip_romeo_fx` określa aktywność i udział geometrii. 0 oznacza brak sterowania HUD, 1 pole ekranowe, a 2 pełną geometrię. Pośrednie wartości zapewniają ciągłość. Źródła to `ogsr_engine/xrGame/ImmersionMotion.cpp:1321` i `ogsr_engine/Include/pip_dlssg_math.h:448`. W trybie osi z aktywną pozycją odniesienia `ogsr_engine/Layers/xrRender/SkeletonX.cpp:1318` dopuszcza obliczenie PEC_P, PEC_E i PEC_F mimo aktywnego pola Romeo. Wyłączenie obliczeń w tym miejscu odtwarza błąd #390. W pełnym ADS położenie znaku jest związane ze szkłem. Przesunięcie PiP, osie cienia i stopień otwarcia muszą pochodzić z tej samej klatki. [Porównanie i procedura sprawdzenia](migracja/20_RUCH_OBRAZU_W_ADS.md).

### 20 grudnia 2026 · Wspólny gest wejścia i pozycja odniesienia okularu

Od #392 przy aktywnym polu Romeo w trybie osi `ogsr_engine/xrGame/HudItem.cpp:1309` przekazuje ponownie obliczoną pozycję odniesienia do `ogsr_engine/xrGame/ImmersionMotion.cpp:818`. Podczas przejścia `ogsr_engine/Include/romeo_ads.h:181` nakłada gest na obie pozycje przed dodaniem obrotu myszy. Przeniesienie pomiaru za obrót usunęłoby sygnał cienia. [Przyczyna i kontrola mrugnięcia](migracja/21_MRUGANIE_PRZY_WEJSCIU.md).

### 20 grudnia 2026 · Wspólny punkt obrotu w ADS PiP

Od #393 przy `g_pip_scope_axis 1` i `g_pip_trigger_pivot 1` domyślnie działa obrót w poziomie i pionie wokół kości spustu. `ogsr_engine/xrGame/ImmersionMotion.cpp:603` przenosi punkt do układu HUD. `ogsr_engine/Include/romeo_pan.h:52` wyłącza przechył i dosunięcie od myszy bez zmiany dwóch pozostałych sprężyn. Wariant #392 pozostaje dostępny po ustawieniu `g_pip_trigger_pivot 0`. [Geometria, kości i kontrola w grze](migracja/22_PUNKT_OBROTU_ADS.md).

### 20 grudnia 2026 · Powrót i ostrość w ADS

Od #394 `ogsr_engine/Include/romeo_pan.h:39` ustala prędkość i tłumienie po zatrzymaniu każdej osi myszy. `ogsr_engine/Include/romeo_ads.h:77` wykrywa ruch przed sumowaniem zdarzeń. `ogsr_engine/xrGame/ImmersionMotion.cpp:848` aktualizuje nieostrość w ruchu niezależnie od sprężyny hamowania. Strzał odnawia własny sygnał. `pip_romeo.h:80` łączy obie siły przed próbkowaniem sceny. [Regulacja i porównanie z #393](migracja/23_OSTROSC_I_ODBICIE_ADS.md).

### 20 grudnia 2026 · Próg ruchu i wyłącznik sprężyn

Od #395 `ogsr_engine/Include/romeo_ads.h:91` mierzy zmianę kierunku myszy dla rozmycia. `ogsr_engine/xrGame/ImmersionMotion.cpp:788` steruje sprężynami osobno. Przy ich wyłączeniu nadal aktualizować stan optyki i zerować poprzednie wychylenie. [Próba z logiem #394 i ustawienia](migracja/24_SPREZYNY_I_PROG_RUCHU.md).

### 20 grudnia 2026 · Współpraca przechyłu z obrotem na spuście

Od #396 `ogsr_engine/xrGame/ImmersionMotion.cpp:674` pobiera punkty spustu i lufy niezależnie. `ogsr_engine/Include/romeo_pan.h:77` składa przechył z obrotem na spuście. W tym wariancie nie ma osobnego ruchu w głąb. Przechył zachowuje własne tłumienie i ma oddzielną regulację częstotliwości. [Ustawienia i weryfikacja](migracja/25_PRZECHYL_W_ADS.md).

### 21 grudnia 2026 · Obrót i krok w okularze 3D

`ogsr_engine/xrGame/ImmersionMotion.cpp:933` wyodrębnia wpływ obrotu na punkt oka i kierunek w pozie odniesienia. `ogsr_engine/xrGame/player_hud.cpp:1307` zachowuje pozę sprzed warstw chodu. W `ImmersionMotion.cpp:1548` obliczana jest macierz cofająca wyłącznie krok po uwzględnieniu dłoni. `ogsr_engine/Layers/xrRender/SkeletonX.cpp:1404` odczytuje te dane w klatce rejestracji szkła. `ogsr_engine/Include/pip_dlssg_math.h:476,508` rozdziela przesunięcie sceny i położenie źrenicy. [Zakres, ograniczenia i testy](migracja/26_KROK_I_CZULOSC_LUNETY.md).
