// r5_device.cpp — standalone D3D11on12 device bridge ("r5").
//
// Standalone: no PCH (compile with PrecompiledHeader=NotUsing), no engine
// includes, only the Windows SDK. C++20. Link d3d12.lib, d3d11.lib,
// dxgi.lib (pragma below). See r5_device.h for the ownership contract.
//
// Single-queue design: the D3D11on12 device, the native compose pass and
// the present all run on ONE direct queue, so ReleaseWrappedResources ->
// compose -> AcquireWrappedResources stay FIFO-ordered without extra
// fences. The only GPU wait in present() is the per-index allocator-reuse
// wait; everything else is fire-and-forget with a per-index fence value
// recorded after each present.

#include "r5_device.h"
#include "r5_scene.h"

#include <windows.h>
#include <vector>

#include <d3d11on12.h>
#include <d3d12sdklayers.h> // ID3D12Debug / ID3D12InfoQueue (debug path only)
#include <wrl/client.h>

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

namespace r5
{
namespace
{

using Microsoft::WRL::ComPtr;

// All bridge state. Render-thread only; no locks by design (the engine
// calls create/surface/present/drain/destroy from its render thread).
struct State
{
    ComPtr<ID3D12Device> device12;
    ComPtr<ID3D12CommandQueue> directQueue;
    ComPtr<ID3D11Device> device11;
    ComPtr<ID3D11DeviceContext> immediateContext;
    ComPtr<ID3D11On12Device> on12;
    ComPtr<ID3D12Fence> fence;
    HANDLE fenceEvent = nullptr;
    unsigned long long fenceNext = 1; // next value to signal; 0 = "no work"
    unsigned long long indexFence[kMaxBuffers] = {}; // per swapchain index
    ComPtr<ID3D12CommandAllocator> allocator[kMaxBuffers];
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Resource> input12;      // offscreen RGBA8 D3D12 texture
    ComPtr<ID3D11Texture2D> wrapped;     // same texture, wrapped for D3D11
    unsigned width = 0;
    unsigned height = 0;
    bool acquired = false; // wrapped resource currently acquired for D3D11
    bool debug = false;
};

State g;

// Blocks until fence >= value (S_OK when already complete). The ONLY
// blocking wait primitive; present() calls it solely for allocator reuse.
HRESULT WaitForValue(ID3D12Fence* fence, unsigned long long value, HANDLE event)
{
    const auto first = fence->GetCompletedValue();
    if (first == UINT64_MAX) return DXGI_ERROR_DEVICE_REMOVED;
    if (first >= value)
        return S_OK;
    const HRESULT hr = fence->SetEventOnCompletion(value, event);
    if (FAILED(hr))
        return hr;
    const DWORD status = WaitForSingleObject(event, 30000);
    const auto completed = fence->GetCompletedValue();
    if (completed == UINT64_MAX) return DXGI_ERROR_DEVICE_REMOVED;
    if (status != WAIT_OBJECT_0 || completed < value) return DXGI_ERROR_DEVICE_HUNG;
    return S_OK;
}

// Enables the D3D12 debug layer. Must run BEFORE D3D12CreateDevice.
// Fails closed: a requested-but-unavailable layer is an error, never a
// silent non-debug device.
HRESULT EnableDebugLayer()
{
    ComPtr<ID3D12Debug> debug;
    HRESULT hr = D3D12GetDebugInterface(IID_PPV_ARGS(&debug));
    if (FAILED(hr))
        return hr;
    debug->EnableDebugLayer();
    return S_OK;
}

// Arms break-on-corruption/error on the D3D12 info queue so driver
// complaints surface in the debugger. HRESULT-aware like everything else.
HRESULT ArmInfoQueue(ID3D12Device* device)
{
    ComPtr<ID3D12InfoQueue> queue;
    HRESULT hr = device->QueryInterface(IID_PPV_ARGS(&queue));
    if (FAILED(hr))
        return hr;
    if (!IsDebuggerPresent()) return S_OK;
    hr = queue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, TRUE);
    if (FAILED(hr))
        return hr;
    return queue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, TRUE);
}

// Fills a PRESENT<->RENDER_TARGET transition barrier for `resource`.
D3D12_RESOURCE_BARRIER Transition(ID3D12Resource* resource,
    D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
    D3D12_RESOURCE_BARRIER barrier = {};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.Transition.pResource = resource;
    barrier.Transition.StateBefore = before;
    barrier.Transition.StateAfter = after;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    return barrier;
}

} // namespace

HRESULT create(IDXGIAdapter* adapter, unsigned flags, ID3D11Device** device11,
    ID3D11DeviceContext** immediateContext, D3D_FEATURE_LEVEL* chosenLevel)
{
    if (!device11 || !immediateContext || !chosenLevel)
        return E_POINTER;
    *device11 = nullptr;
    *immediateContext = nullptr;
    *chosenLevel = D3D_FEATURE_LEVEL_11_0;
    if (g.device12)
        return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);

    const bool wantDebug = (flags & D3D11_CREATE_DEVICE_DEBUG) != 0;
    if (wantDebug)
    {
        if (const HRESULT hr = EnableDebugLayer(); FAILED(hr))
            return hr;
    }

    ComPtr<ID3D12Device> device12;
    HRESULT hr = D3D12CreateDevice(
        adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device12));
    if (FAILED(hr))
        return hr;

    if (wantDebug)
    {
        if (hr = ArmInfoQueue(device12.Get()); FAILED(hr))
            return hr;
    }

    D3D12_COMMAND_QUEUE_DESC queueDesc = {};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ComPtr<ID3D12CommandQueue> directQueue;
    hr = device12->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&directQueue));
    if (FAILED(hr))
        return hr;

    // Feature levels 11_1 first, then 11_0 — the 11on12 device picks the
    // highest the adapter supports.
    constexpr D3D_FEATURE_LEVEL kLevels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
    };
    IUnknown* const queues[] = { directQueue.Get() };
    ComPtr<ID3D11Device> outDevice;
    ComPtr<ID3D11DeviceContext> outContext;
    D3D_FEATURE_LEVEL chosen = D3D_FEATURE_LEVEL_11_0;
    hr = D3D11On12CreateDevice(device12.Get(),
        static_cast<D3D11_CREATE_DEVICE_FLAG>(flags), kLevels,
        sizeof(kLevels) / sizeof(kLevels[0]), queues, 1, 0, &outDevice,
        &outContext, &chosen);
    if (FAILED(hr))
        return hr;

    ComPtr<ID3D11On12Device> on12;
    hr = outDevice.As(&on12);
    if (FAILED(hr))
        return hr;

    ComPtr<ID3D12Fence> fence;
    hr = device12->CreateFence(
        0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence));
    if (FAILED(hr))
        return hr;

    const HANDLE event =
        CreateEventEx(nullptr, nullptr, 0, EVENT_ALL_ACCESS);
    if (!event)
        return HRESULT_FROM_WIN32(GetLastError());

    ComPtr<ID3D12CommandAllocator> allocator[kMaxBuffers];
    for (unsigned i = 0; i < kMaxBuffers; ++i)
    {
        hr = device12->CreateCommandAllocator(
            D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator[i]));
        if (FAILED(hr))
        {
            CloseHandle(event);
            return hr;
        }
    }

    ComPtr<ID3D12GraphicsCommandList> list;
    hr = device12->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
        allocator[0].Get(), nullptr, IID_PPV_ARGS(&list));
    if (FAILED(hr))
    {
        CloseHandle(event);
        return hr;
    }
    // New lists are open; start closed so every present() begins with a
    // Reset regardless of history.
    hr = list->Close();
    if (FAILED(hr))
    {
        CloseHandle(event);
        return hr;
    }

    // Commit (all fallible work above succeeded).
    g.device12 = device12;
    g.directQueue = directQueue;
    g.device11 = outDevice;
    g.immediateContext = outContext;
    g.on12 = on12;
    g.fence = fence;
    g.fenceEvent = event;
    g.fenceNext = 1;
    for (unsigned i = 0; i < kMaxBuffers; ++i)
    {
        g.allocator[i] = allocator[i];
        g.indexFence[i] = 0;
    }
    g.list = list;
    g.debug = wantDebug;

    *device11 = outDevice.Detach();
    *immediateContext = outContext.Detach();
    *chosenLevel = chosen;
    return S_OK;
}

ID3D12CommandQueue* queue()
{
    return g.directQueue.Get();
}

HRESULT surface(unsigned width, unsigned height, ID3D11Texture2D** outTexture)
{
    if (!outTexture)
        return E_POINTER;
    *outTexture = nullptr;
    if (!g.device12)
        return E_UNEXPECTED; // create() first
    if (width == 0 || height == 0)
        return E_INVALIDARG;
    if (g.wrapped && g.input12)
    {
        const auto desc = g.input12->GetDesc();
        if (desc.Width != width || desc.Height != height) return E_INVALIDARG;
        return g.wrapped.CopyTo(outTexture);
    }

    D3D12_HEAP_PROPERTIES heap = {};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;

    D3D12_RESOURCE_DESC desc = {};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = width;
    desc.Height = height;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = kSurfaceFormat;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

    D3D12_CLEAR_VALUE clear = {};
    clear.Format = kSurfaceFormat;
    clear.Color[3] = 1.0f;

    // The D3D12 side idles in PIXEL_SHADER_RESOURCE: that is both the
    // wrapped out-state (after the engine's Release) and the state
    // compose() expects on entry and restores on exit, so the input needs
    // no barrier in present().
    ComPtr<ID3D12Resource> input12;
    HRESULT hr = g.device12->CreateCommittedResource(&heap,
        D3D12_HEAP_FLAG_NONE, &desc,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clear,
        IID_PPV_ARGS(&input12));
    if (FAILED(hr))
        return hr;

    D3D11_RESOURCE_FLAGS resourceFlags = {};
    resourceFlags.BindFlags =
        D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    const D3D12_RESOURCE_STATES inState =
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    const D3D12_RESOURCE_STATES outState =
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> wrapped;
    hr = g.on12->CreateWrappedResource(input12.Get(), &resourceFlags, inState, outState,
        IID_PPV_ARGS(&wrapped));
    if (FAILED(hr))
        return hr;

    // Acquire for the engine: from here on the engine owns the texture
    // until present() releases it for the native pass.
    ID3D11Resource* const acquire[] = { wrapped.Get() };
    g.on12->AcquireWrappedResources(acquire, 1);

    g.input12 = input12;
    g.wrapped = wrapped;
    g.width = width;
    g.height = height;
    g.acquired = true;

    *outTexture = wrapped.Detach();
    return S_OK;
}

HRESULT pixels12(ID3D12Device*, ID3D12GraphicsCommandList*, ID3D12Resource*);
HRESULT savePixels12(const wchar_t*);

HRESULT present(IDXGISwapChain3* swapchain, unsigned syncInterval,
    unsigned presentFlags)
{
    if (!swapchain)
        return E_POINTER;
    if (!g.device12 || !g.wrapped || !g.acquired)
        return E_UNEXPECTED; // create() + surface() first, no live frame

    const unsigned index = swapchain->GetCurrentBackBufferIndex();
    if (index >= kMaxBuffers)
        return DXGI_ERROR_INVALID_CALL; // more buffers than we track

    ComPtr<ID3D12Resource> output;
    HRESULT hr =
        swapchain->GetBuffer(index, IID_PPV_ARGS(&output));
    if (FAILED(hr))
        return hr;

    // The single GPU wait on this path: only when THIS index's allocator
    // is still busy with a previous frame. Otherwise fire-and-forget.
    if (g.indexFence[index] != 0)
    {
        hr = WaitForValue(g.fence.Get(), g.indexFence[index], g.fenceEvent);
        if (FAILED(hr))
            return hr;
    }
    hr = g.allocator[index]->Reset();
    if (FAILED(hr))
        return hr;
    hr = g.list->Reset(g.allocator[index].Get(), nullptr);
    if (FAILED(hr))
        return hr;

    // Hand the engine's work to D3D12: release the wrapped texture (lands
    // in PIXEL_SHADER_RESOURCE per the wrapped out-state) and flush.
    ID3D11Resource* const tracked[] = { g.wrapped.Get() };
    g.on12->ReleaseWrappedResources(tracked, 1);
    g.acquired = false;
    g.immediateContext->Flush();

    const D3D12_RESOURCE_BARRIER toRenderTarget = Transition(
        output.Get(), D3D12_RESOURCE_STATE_PRESENT,
        D3D12_RESOURCE_STATE_RENDER_TARGET);
    g.list->ResourceBarrier(1, &toRenderTarget);

    // Native pass (other worker): input enters/exits PIXEL_SHADER_RESOURCE,
    // output enters/exits RENDER_TARGET.
    hr = compose(g.device12.Get(), g.list.Get(), g.input12.Get(),
        output.Get(), index);
    if (SUCCEEDED(hr) && samplePath[0])
        hr = pixels12(g.device12.Get(), g.list.Get(), output.Get());
    if (FAILED(hr))
    {
        // Fail closed: no execute, no Present. Close the half-recorded
        // list (next present() Resets it) and re-acquire the wrapped
        // texture so the engine context stays usable.
        g.list->Close();
        g.on12->AcquireWrappedResources(tracked, 1);
        g.acquired = true;
        return hr;
    }

    const D3D12_RESOURCE_BARRIER toPresent = Transition(output.Get(),
        D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
    g.list->ResourceBarrier(1, &toPresent);
    hr = g.list->Close();
    if (FAILED(hr))
    {
        g.on12->AcquireWrappedResources(tracked, 1);
        g.acquired = true;
        return hr;
    }

    ID3D12CommandList* const lists[] = { g.list.Get() };
    g.directQueue->ExecuteCommandLists(1, lists);

    // Re-acquire for the next engine frame. Same queue => FIFO after the
    // compose work above; no extra fence needed.
    g.on12->AcquireWrappedResources(tracked, 1);
    g.acquired = true;

    hr = g.directQueue->Signal(g.fence.Get(), g.fenceNext);
    if (FAILED(hr))
        return hr;
    g.indexFence[index] = g.fenceNext++;
    if (samplePath[0])
    {
        hr = WaitForValue(g.fence.Get(), g.indexFence[index], g.fenceEvent);
        if (FAILED(hr)) return hr;
        hr = savePixels12(samplePath);
        if (FAILED(hr)) return hr;
    }

    // Present AFTER the compose execute is queued; the runtime orders the
    // present behind the RENDER_TARGET->PRESENT transition on this queue.
    return swapchain->Present(syncInterval, presentFlags);
}

HRESULT drain()
{
    if (!g.device12)
        return S_FALSE; // never created: nothing to do

    // Release the wrapped texture if the engine still holds it, so the
    // D3D12 texture can be dropped from a clean state.
    if (g.acquired && g.wrapped)
    {
        ID3D11Resource* const tracked[] = { g.wrapped.Get() };
        g.on12->ReleaseWrappedResources(tracked, 1);
        g.acquired = false;
    }

    g.immediateContext->Flush();

    // Whole direct queue idle: every signalled value (all per-index
    // fences ride this one queue) is covered by one signal + wait.
    HRESULT hr = g.directQueue->Signal(g.fence.Get(), g.fenceNext);
    if (FAILED(hr))
        return hr;
    hr = WaitForValue(g.fence.Get(), g.fenceNext, g.fenceEvent);
    if (FAILED(hr))
        return hr;
    ++g.fenceNext;

    // Reset the frame list/allocators while the GPU is known idle so the
    // next surface() starts from pristine state.
    for (unsigned i = 0; i < kMaxBuffers; ++i)
    {
        hr = g.allocator[i]->Reset();
        if (FAILED(hr))
            return hr;
        g.indexFence[i] = 0;
    }
    hr = g.list->Reset(g.allocator[0].Get(), nullptr);
    if (FAILED(hr))
        return hr;
    hr = g.list->Close();
    if (FAILED(hr))
        return hr;

    // Drop the surface; device/queue/fence/allocators/list are preserved
    // for the next surface() (resize path).
    g.wrapped.Reset();
    g.input12.Reset();
    g.width = 0;
    g.height = 0;

    // Compose-side state must forget the dropped input texture.
    resetComposition();
    return S_OK;
}

// Query only after the drain fence to keep diagnostic work out of timing.
HRESULT debugStatus(UINT& errors, UINT& warnings, void (*report)(UINT, UINT, const char*))
try
{
    errors = warnings = 0;
    if (!g.debug) return S_FALSE;
    ComPtr<ID3D12InfoQueue> info;
    HRESULT hr = g.device12.As(&info);
    if (FAILED(hr)) return hr;
    if (info->GetNumMessagesDiscardedByMessageCountLimit()) return E_FAIL;
    const auto n = info->GetNumStoredMessagesAllowedByRetrievalFilter();
    for (UINT64 i = 0; i < n; ++i)
    {
        SIZE_T bytes = 0;
        hr = info->GetMessage(i, nullptr, &bytes);
        if (FAILED(hr)) return hr;
        std::vector<unsigned char> data(bytes);
        auto* msg = reinterpret_cast<D3D12_MESSAGE*>(data.data());
        hr = info->GetMessage(i, msg, &bytes);
        if (FAILED(hr)) return hr;
        if (report && msg->Severity <= D3D12_MESSAGE_SEVERITY_WARNING)
            report(msg->Severity, msg->ID, msg->pDescription);
        errors += msg->Severity <= D3D12_MESSAGE_SEVERITY_ERROR;
        warnings += msg->Severity == D3D12_MESSAGE_SEVERITY_WARNING;
    }
    return S_OK;
}
catch (...) { return E_OUTOFMEMORY; }

void destroy()
{
    if (!g.device12)
        return;

    // Retire every per-index fence (shutdown path). Best effort: destroy()
    // is void, so failures here cannot propagate; the releases below run
    // regardless.
    g.immediateContext->Flush();
    const unsigned long long value = g.fenceNext++;
    if (SUCCEEDED(g.directQueue->Signal(g.fence.Get(), value)))
        WaitForValue(g.fence.Get(), value, g.fenceEvent);
    for (unsigned i = 0; i < kMaxBuffers; ++i)
        g.indexFence[i] = 0;

    // NOTE: no resetComposition() here — drain() owns the compose-side
    // reset. Call drain() before destroy() when composition state must be
    // reset; destroy() alone only retires fences and releases objects.
    g.wrapped.Reset();
    g.input12.Reset();
    g.width = 0;
    g.height = 0;
    g.acquired = false;
    g.list.Reset();
    for (unsigned i = 0; i < kMaxBuffers; ++i)
        g.allocator[i].Reset();
    if (g.fenceEvent)
    {
        CloseHandle(g.fenceEvent);
        g.fenceEvent = nullptr;
    }
    g.fence.Reset();
    g.on12.Reset();
    g.immediateContext.Reset();
    g.device11.Reset();
    g.directQueue.Reset();
    g.device12.Reset();
    g.fenceNext = 1;
    g.debug = false;
}

} // namespace r5
