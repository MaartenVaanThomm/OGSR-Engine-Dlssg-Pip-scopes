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
