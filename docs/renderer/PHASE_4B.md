# Phase 4B · Runnable engine paths

## Device and frame contract

The selected renderer is fixed before device creation. The [startup
code](../../ogsr_engine/xr_3da/EngineAPI.cpp) sets g_current_renderer.
R4 retains its D3D11 device. On R5, [CHW](../../ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp)
passes the selected DXGI adapter to [the D3D12 device owner](../../ogsr_engine/Layers/xrRenderDX10/r5_device.cpp)
and creates the flip chain on the direct queue. No FG pacer or NGX
interpolation is involved in this path. Creation failure must not
silently downgrade to the D3D11 presenter. Check the active marker and
the first successful D3D12 Present in addition to the requested switch.

Each swap-chain index has its own allocator and fence value. Wait for
that value before resetting the allocator or changing slot descriptors.
The native command list transitions the current swap image from PRESENT
to RENDER_TARGET and back. The diagnostic copy uses COPY_SOURCE only
while transferring to readback. The CPU reads data after retirement.
Never regard the device-removal sentinel as completion. On resize,
release the wrapped resource, flush pending D3D11 work, drain the direct
queue, release cached composition resources and rebuild the size-dependent
views. Shutdown follows the same drain before releasing the swap chain.

For the yard, [the engine loop](../../ogsr_engine/xr_3da/device.cpp)
pumps real messages while the yard takes over idle rendering. The
[shared mesh and HLSL](../../ogsr_engine/Layers/xrRenderDX10/r5_yard.h)
drive [D3D11](../../ogsr_engine/Layers/xrRenderDX10/r5_yard11.cpp) and
[direct D3D12](../../ogsr_engine/Layers/xrRenderDX10/r5_yard12.cpp).
There is no simulation, level loading, actor, PiP, DLAA or gameplay UI
in this path. R5 initializes compatibility services during startup and
retains a wrapped surface, but the native yard draw never samples it.

With no yard switch, R5 instead releases the D3D11On12 scene surface,
flushes, composes it via an integer-coordinate [fullscreen load](../../ogsr_engine/Layers/xrRenderDX10/r5_compose.cpp),
then reacquires the surface for the next game frame. Queue order provides
the dependency. This path inherits the compatibility layer's shader and
feature restrictions and cannot stand in for native whole-game timing.

## Startup verification

Both arms of E:/Build/r5-yard-final ran revision 1cf20ac09 with
executable SHA-256 21ea0274d28b79413904769460277c3a55b205ecebe6865510ec69005461f807.
The logs identify 10de/2204 at 2560×1440. Each arm completed 360 frames
and both reset calls. R5 logged first D3D12 Present and retired 360 at
shutdown. The first sky revision differed by one RGBA8 step in 383,
173 and 639 channel samples at frames 40, 120 and 220. The image also
exposed a circular seam where a radial test missed the top of the sky
shell. This run establishes startup and presentation only.

The earlier compatibility pilot at E:/Build/r5-compat-first/0r retired
1,088 frames on 8efd9d5d9 but reported DLSS unavailable. Discard its
timings. Require executed TAA counters on all later game arms.
