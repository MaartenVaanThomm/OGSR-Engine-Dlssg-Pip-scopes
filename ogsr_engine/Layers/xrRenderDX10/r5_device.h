#pragma once

// r5_device.h — standalone D3D11on12 device bridge ("r5").
//
// Wiring note: this translation unit is standalone. It uses no PCH
// (compile r5_device.cpp with PrecompiledHeader=NotUsing) and no engine
// includes — only the Windows SDK. C++20.
//
// The engine uses one direct queue and an ID3D11On12Device2. Until
// drain(), the engine owns its normal D3D11 RTV and SRV references.
// The main thread submits and presents. Reuse an allocator, descriptors
// and depth storage only after that swap-chain index's fence retires.
// Any failed device, submission or present operation aborts the run.

#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_4.h> // IDXGISwapChain3::GetCurrentBackBufferIndex
#include <vector>

#include "../../Include/level_dynamic_wallmark.h"
#include "../../Include/level_world_ui.h"

// N6 M4 UI pass (A): portable frame/result declared by B in
// Include/level_ui.h. Forward-declared here so this standalone header
// stays free of C++ standard library includes; r5_device.cpp includes
// the full header.
namespace level_ui
{
struct Frame;
struct Result;
} // namespace level_ui

namespace r5
{
// Attaches world-space UI to the queued main view of the same frame.
bool enqueueWorldUi(level_world_ui::Stream&& stream);
// Engine wallmarks of the view about to be enqueued.
bool enqueueDynamicWallmarks(level_dynamic_wallmark::Stream&& stream);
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

// Hybrid native path (N1): native owns the D3D12 device, DIRECT queue and
// fence first, then builds the independent 3-slot native frame ring (see
// r5_native_frames.h), then attaches the same 11On12 legacy services as
// create(). The R4 world, loading and UI keep using 11On12; queued N3 live
// views bypass its scene unwrap/compose and copy native main colour to the
// swapchain. Native submits share the single DIRECT queue and monotonic
// fence timeline with compatibility presentation. Same parameters and
// failure semantics as create(), plus full rollback (nothing committed,
// outputs stay null) when ring or legacy setup fails. Calling it twice
// without destroy() fails as already initialized.
HRESULT createNativeHybrid(IDXGIAdapter* adapter, unsigned flags, ID3D11Device** device11,
    ID3D11DeviceContext** immediateContext, D3D_FEATURE_LEVEL* chosenLevel);

// N8 M2 2G: native-only device, queue, fence, frame ring and presentation
// lists. No D3D11 device, context, surface or 11On12 attachment is created.
// The caller supplies no D3D11 outputs because none exist in this mode.
HRESULT createNativeOnly(IDXGIAdapter* adapter, unsigned flags);

// True only after createNativeOnly commits and before destroy().
bool nativeOnlyActive();

// Private M2 preparation probe: creates native core (device, direct queue,
// fence, info queue if debug, ring, probe, draw), stops strictly before
// attachLegacy (zero D3D11 creation), and rolls back all temporary core
// resources using the same rollback path as createNativeHybrid().
HRESULT createNativeCoreProbe(IDXGIAdapter* adapter, unsigned flags);

// Cumulative GPU-verified native proof frames (0 until createNativeHybrid).
// Verifies only after retirement at ring reuse and drain, so the count
// grows at drain/resize; it survives teardown for shutdown logging.
unsigned long long nativeRetired();

// Native-only: whether a world frame was presented since creation or a resize.
bool worldPresentedSinceReset() noexcept;
bool waitingForFirstPresent() noexcept;
// Every swap chain resize, a vid_restart at the same size included.
void noteDeviceReset() noexcept;

// Native-only screen capture (save thumbnail, screenshot key): the last
// presented image, tight rows of 4 bytes per pixel in `format` (RGBA8 or
// BGRA8). Synchronous. present() keeps the copy, since a flip-discard back
// buffer is undefined after Present. E_UNEXPECTED before the first present
// and after a resize until the next one.
HRESULT captureLastPresent(std::vector<unsigned char>& pixels, unsigned& width,
    unsigned& height, DXGI_FORMAT& format);

// Hybrid native memory exercise evidence (N1m2; all zero when native mode
// never ran). Cumulative across resizes and surviving teardown; after a
// successful drain verified == retired == tables holds with
// uploads == 3 * epochs.
struct NativeMemCounters
{
    unsigned long long uploads; // epoch resources uploaded (3 per epoch)
    unsigned long long verified; // full GPU readbacks verified at retirement
    unsigned long long tables; // frame-local SRV tables populated
    unsigned long long epochs; // epochs uploaded
};
NativeMemCounters nativeMemCounters();

// Cumulative GPU-verified pipe proof (N1m3; all zero when native mode
// never ran). Draws counts committed offscreen draws, verified counts
// retired pixel verifications, psos/hits are the retained PSO cache size
// and hit count (1/1 in a nominal run: one PSO, one init re-request hit).
// Survives teardown for shutdown logging.
struct NativePipeCounters
{
    unsigned long long draws; // committed offscreen draws
    unsigned long long verified; // retired pixels verified exact
    unsigned psos; // retained PSO cache size
    unsigned long long hits; // cache hits (no hot lookup)
};
NativePipeCounters nativePipeCounters();

namespace native
{
class Resources;
} // namespace native

// Borrowed handle to the live device-level native registry for the next
// milestone. Null unless hybrid native is active. Borrowed non-const:
// valid until destroy(); the backend owns it and N2 records through it.
native::Resources* nativeRegistry();

// Borrowed handle to the single DIRECT queue (null until create()).
// No AddRef; lifetime belongs to the bridge (destroy()).
ID3D12CommandQueue* queue();

// Create a stable RGBA8 D3D11 render target and shader resource. Each
// caller gets a reference. A size change requires drain() first.
HRESULT surface(unsigned width, unsigned height, ID3D11Texture2D** outTexture);

// In the yard, submit the scene directly to the flip-chain buffer.
// For legacy gameplay, flush and unwrap the 11On12 resource, transition
// from COMMON to PIXEL_SHADER_RESOURCE and back, and return the resource
// with its completion fence. A queued native live main instead copies its
// offscreen SDR target directly to the matching swapchain. Both paths present
// only after submission.
//
// N6 M4 UI pass (A): the appended pair renders one native UI frame over
// the world copy (or blank clear) on native no-import only. Both null
// (the default) keeps every earlier mode byte-identical; a nonnull pair
// requires native hybrid active with -level_live_no_import and a queued
// world main or the blank path, else present() fails closed. `uiResult`
// always receives issued/digest for a frame actually rendered, plus the
// top-down raw RGBA8 before/after pair only when frame.sample is set.
// The frame storage must outlive the present() call.
// Names the step and native record call behind a failed present().
const char* presentFailureStep();
const char* presentFailureLiveCall();

HRESULT present(IDXGISwapChain3* swapchain, unsigned syncInterval, unsigned presentFlags,
    const level_ui::Frame* ui = nullptr, level_ui::Result* uiResult = nullptr,
    const level_ui::Frame* pda = nullptr);

// Back-buffer resource format from the most recent successful live present.
DXGI_FORMAT lastLiveOutputFormat();

// Disables 11On12 scene import and legacy composition for native live mode.
// Called once after successful device creation; normal live mode leaves it off.
void setLevelLiveNoImport(bool disabled);

// Lead 480: during level load, after its sampler settings are known, creates the
// grade and reticle pipelines on an object of its own that is kept until
// destroy(). The renderer still creates its own. S_FALSE: nothing to do (not
// native-only, already prepared for this mip bias, or the shader lookup is off).
// A failure leaves the renderer as it is without this call.
HRESULT prepareLevelPipelines(DXGI_FORMAT outputFormat, unsigned& created);
// Lead 484: the pipeline of one R4 sight shader, kept with the ones above. S_FALSE when the reticle
// pass doesn't use this shader or already has this bytecode.
HRESULT prepareReticleShader(const char* name, const void* code, std::size_t bytes);
// Changes when prepareLevelPipelines made a new object, which has no sight pipelines; 0 without one.
unsigned preparedGeneration();

// Cumulative presentation-path evidence. Counts are reset on successful
// device creation and survive drain/resizes for shutdown diagnostics.
struct LevelPathCounters
{
    bool disabled;
    unsigned long long unwrap;
    unsigned long long compose;
    unsigned long long direct;
    unsigned long long blank;
};
LevelPathCounters levelPathCounters();

// Waits every queue idle (D3D11 flush + fence wait on the direct queue),
// releases the engine surface, zeroes the
// per-index fence values, then calls the external resetComposition().
// The device, queue, allocators, list and fence are PRESERVED for the next
// surface() (resize path). Returns S_FALSE when create() was never called
// (nothing to do); otherwise S_OK or the failing HRESULT.
HRESULT drain();
// Teardown-only D3D12 info-queue dump (call after the drain fence). Fills
// exact stored error/warning counts (never a false zero) and the actual
// message-loss count, with one `report` callback per stored message at
// severity WARNING or worse (no aggregation, no suppressions). Always
// returns E_FAIL on message loss. Error-severity messages fail when
// `failOnErrors` is set; warnings fail independently when `failOnWarnings`
// is set (required for native-only, optional for the hybrid compat path).
// Returns
// S_FALSE when the debug layer is off. Never fatal itself: the caller logs
// the HRESULT and finishes teardown.
HRESULT debugStatus(UINT& errors, UINT& warnings, UINT64& discarded,
    void (*report)(UINT, UINT, const char*), bool failOnErrors,
    bool failOnWarnings = false);

// Full shutdown: retires every per-index fence, drops the surface if one
// is still held (call drain() first when composition state must reset —
// destroy() deliberately does NOT call resetComposition(), drain() owns
// that), and releases device, queue, allocators, list and fence.
// Safe to call when create() was never called.
//
// Teardown check (native-only with the debug layer): `out` receives the
// errors and warnings raised after debugStatus, while releasing, and the
// device references left once everything this module owns is gone. Zero
// refs means no child object survived; otherwise the live objects are
// listed through `report` before the last release.
struct TeardownStatus
{
    bool checked = false;
    bool failed = false;
    unsigned refs = 0;
    unsigned errors = 0;
    unsigned warnings = 0;
    // Result of destroy()'s own idle wait, the removal reason when it failed,
    // and whether objects were kept because the GPU may still read them.
    HRESULT idle = S_OK;
    HRESULT removed = S_OK;
    bool abandoned = false;
    // Set by the caller: run once the queue is idle (or the device removed),
    // before the device is released. Not run when objects are abandoned.
    void (*onIdle)(void*) = nullptr;
    void* onIdleContext = nullptr;
};
// Native-only: the last drain failed without device removal. Release nothing
// the GPU may read, the swapchain included, until destroy() has decided.
bool gpuMayBeBusy() noexcept;
HRESULT deviceRemovedReason() noexcept;
#if defined(OGSR_PRIVATE_FAULT)
const char* faultFired() noexcept; // the injected fault's name once it fired
bool faultPublicExit() noexcept;
#endif
void destroy(TeardownStatus* out = nullptr,
    void (*report)(UINT, UINT, const char*) = nullptr);

// The yard receives a null input. Gameplay reads a PIXEL_SHADER_RESOURCE.
// Both paths preserve the output RENDER_TARGET state. The caller handles
// barriers, submission and retirement for the current swap-chain index.
HRESULT compose(ID3D12Device* device, ID3D12GraphicsCommandList* list,
    ID3D12Resource* input, ID3D12Resource* output, unsigned index);

// Drops compose-side references/state after drain() waited the GPU idle.
// Called by drain() only.
void resetComposition();

} // namespace r5
