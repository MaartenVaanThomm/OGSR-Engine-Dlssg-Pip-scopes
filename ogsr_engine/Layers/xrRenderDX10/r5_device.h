#pragma once

// r5_device.h — standalone D3D11on12 device bridge ("r5").
//
// Wiring note: this translation unit is standalone. It uses no PCH
// (compile r5_device.cpp with PrecompiledHeader=NotUsing) and no engine
// includes — only the Windows SDK. C++20.
//
// Ownership contract (two workers):
//   - THIS worker owns everything in this file plus r5_device.cpp:
//     D3D12 device + direct queue, the D3D11on12 device, the offscreen
//     engine back buffer, all resource barriers around the native pass,
//     the swapchain back-buffer index, the frame allocator / command list /
//     fence lifetime, and per-index fence retirement through resize and
//     shutdown (up to 8 swapchain buffers).
//   - THE OTHER worker owns the native pass itself and supplies:
//       HRESULT r5::compose(...)   — records the copy/compose work that
//                                    reads the engine back buffer and
//                                    writes the swapchain buffer.
//       void    r5::resetComposition() — drops compose-side state after
//                                    drain() so a later surface() starts
//                                    clean (resize path).
//     Those two functions are DECLARED here but DEFINED elsewhere. Do not
//     define them in r5_device.cpp.
//
// Frame flow (all on the render thread):
//   1. create() once: D3D12 device (FL 11_0, same adapter), one DIRECT
//      queue, D3D11on12 device (feature levels 11_1 then 11_0).
//   2. surface() once per size: RGBA8 UNORM D3D12 texture, wrapped for
//      D3D11 with BIND_RENDER_TARGET | BIND_SHADER_RESOURCE so the engine
//      can build its RTV+SRV from the returned texture. The SAME texture
//      object stays valid until drain()/destroy() (stable back buffer).
//      surface() leaves it ACQUIRED so the engine can render immediately.
//   3. Per frame the engine renders into the wrapped texture, then calls
//      present(): this releases the wrapped resource + flushes D3D11,
//      transitions the swapchain buffer PRESENT -> RENDER_TARGET, calls
//      compose() with the input already in PIXEL_SHADER_RESOURCE,
//      transitions the output back RENDER_TARGET -> PRESENT, executes the
//      list, re-acquires the wrapped texture for the next frame, presents,
//      and retires a per-index fence value.
//   4. drain() (resize): waits the queue idle, drops the wrapped surface,
//      calls resetComposition(), preserves the device/queue for the next
//      surface(). destroy() (shutdown): retires every per-index fence and
//      releases everything.
//
// Failure policy: fail closed. Every HRESULT is checked; a failure is
// returned to the caller and never silently downgraded (no WARP fallback,
// no skipped compose, no present of uncomposed output).

#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_4.h> // IDXGISwapChain3::GetCurrentBackBufferIndex

namespace r5
{
// Maximum swapchain buffer index tracking. present() fails closed if the
// swapchain reports an index at or above this.
inline constexpr unsigned kMaxBuffers = 8;

// Format of the offscreen engine back buffer.
inline constexpr DXGI_FORMAT kSurfaceFormat = DXGI_FORMAT_R8G8B8A8_UNORM;

// Creates the D3D12 device (feature level 11_0 on `adapter`, which may be
// null for the default adapter), one DIRECT command queue, and the
// D3D11on12 device exposed through `device11` / `immediateContext`.
// `flags` are D3D11_CREATE_DEVICE_FLAG bits; when the DEBUG bit is set the
// D3D12 debug layer is requested and a break is armed on D3D12
// corruption/error messages. `chosenLevel` receives the D3D11 feature
// level picked from { 11_1, 11_0 }. Fails closed: any failure (including
// an unavailable debug layer when requested) releases partial state and
// returns the failing HRESULT. Calling create() twice without destroy()
// fails with HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED).
HRESULT create(IDXGIAdapter* adapter, unsigned flags, ID3D11Device** device11,
    ID3D11DeviceContext** immediateContext, D3D_FEATURE_LEVEL* chosenLevel);

// Borrowed handle to the single DIRECT queue (null until create()).
// No AddRef; lifetime belongs to the bridge (destroy()).
ID3D12CommandQueue* queue();

// Creates (or, after drain(), re-creates) the stable engine back buffer:
// a `width`x`height` RGBA8 UNORM D3D12 texture wrapped as an
// ID3D11Texture2D with BIND_RENDER_TARGET | BIND_SHADER_RESOURCE, left
// ACQUIRED so the engine can render into it right away. Reuses the matching surface. Fails
// on size changes without a prior drain(), on zero extent,
// or on any failing HRESULT. The returned texture carries one reference
// for the caller; the bridge keeps its own reference until drain() or
// destroy(). The caller must release its reference; the bridge never
// touches the caller's pointer after returning it.
HRESULT surface(unsigned width, unsigned height, ID3D11Texture2D** outTexture);

// Runs the native pass for the current swapchain buffer and presents it:
//  - retires the per-index fence ONLY if that index's allocator is still
//    busy (no GPU wait otherwise),
//  - ReleaseWrappedResources + D3D11 flush (engine work handed to D3D12),
//  - output barrier PRESENT -> RENDER_TARGET (input is already
//    PIXEL_SHADER_RESOURCE via the wrapped out-state and needs none),
//  - external compose(device, list, input, output, index),
//  - output barrier RENDER_TARGET -> PRESENT, execute, re-acquire the
//    wrapped texture, Present(sync, flags), signal the per-index fence.
// A compose() failure returns its HRESULT WITHOUT presenting (fail
// closed); the wrapped texture is re-acquired so the engine context stays
// usable. An index >= kMaxBuffers fails without presenting.
HRESULT present(IDXGISwapChain3* swapchain, unsigned syncInterval, unsigned presentFlags);

// Waits every queue idle (D3D11 flush + fence wait on the direct queue),
// releases the wrapped surface and its D3D12 texture, zeroes the
// per-index fence values, then calls the external resetComposition().
// The device, queue, allocators, list and fence are PRESERVED for the next
// surface() (resize path). Returns S_FALSE when create() was never called
// (nothing to do); otherwise S_OK or the failing HRESULT.
HRESULT drain();
HRESULT debugStatus(UINT& errors, UINT& warnings, void (*report)(UINT, UINT, const char*));

// Full shutdown: retires every per-index fence, drops the surface if one
// is still held (call drain() first when composition state must reset —
// destroy() deliberately does NOT call resetComposition(), drain() owns
// that), and releases device, queue, allocators, list and fence.
// Safe to call when create() was never called.
void destroy();

// ---- Supplied by the compose worker (declared here, defined elsewhere).
// `input`  enters in PIXEL_SHADER_RESOURCE (the wrapped out-state) and
//          must exit in PIXEL_SHADER_RESOURCE; barriers are ours, the
//          recording between them is yours. `output` enters in
//          RENDER_TARGET and must exit in RENDER_TARGET. `index` is the
//          swapchain buffer index (always < kMaxBuffers).
HRESULT compose(ID3D12Device* device, ID3D12GraphicsCommandList* list,
    ID3D12Resource* input, ID3D12Resource* output, unsigned index);

// Drops compose-side references/state after drain() waited the GPU idle.
// Called by drain() only.
void resetComposition();

} // namespace r5
