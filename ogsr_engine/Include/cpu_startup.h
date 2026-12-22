#pragma once
// N8 M2 2B: CPU startup services that must not need a D3D11 device.
// Claude Sonnet 5.6 (Claude Code).

namespace cpu_startup
{
// Installs the luabind allocator. Call once, before any luabind::open (shader
// script VM, game script VM) and before persistent game creation.
void installLuabindAllocator();
bool luabindAllocatorInstalled();

// Creates the object factory and the game script VM (xrGame) without the
// persistent game object. Used only by the no-shader-VM startup variant.
void startGameScriptVM();

// -r5_no_legacy: quad IB, dynamic streams and backend contexts in CPU memory.
void createCpuGeometry();
// -r5_no_legacy: really call CRender::create; its guard emits the stop.
void attemptRenderTargets();
} // namespace cpu_startup
