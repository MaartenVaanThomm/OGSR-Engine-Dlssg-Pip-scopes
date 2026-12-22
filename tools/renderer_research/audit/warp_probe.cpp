// warp_probe.cpp - device-level proof of r5_audit.cpp on the WARP adapter (CPU only).
//
// Runs the audit library used by the engine against a real D3D12 device, a real
// D3D11On12 device (mode "hybrid") or a plain D3D11 device (mode "r4"), prints
// the R5AUDIT block to stdout, and serves as the target of audit_cdb.txt.
//
// Usage: warp_probe.exe <hybrid|r4> -r5_audit [-r5_audit_inject bg_submit|d3d11_call|both] [debug] [unscoped] [diag-late] [extradevice]
//   [coredevice] [tail-d3d11] [tail-d3d12] [tail-dll]
//   [live]
// live records no command list outside the diagnostic context (checker: world=static).
// coredevice calls the D3D11CoreCreateDevice export directly. tail-* make one
// hooked call after the late line: from an atexit handler, or from a DLL's
// process detach (tail_dll.cpp, the latest a foreign module can run).
//
// hybrid also presents a hidden-window swapchain so DXGI submits on its own
// ("unscoped": without PresentScope, which the checker must reject).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11on12.h>
#include <d3d11_4.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../../../ogsr_engine/Include/r5_audit.h"

using Microsoft::WRL::ComPtr;

static void line(const char* text) { std::printf("%s\n", text); }

// Kept alive for the tail cases.
static ID3D11DeviceContext* g_tailContext;
static ID3D12CommandQueue* g_tailQueue;
static ID3D12GraphicsCommandList* g_tailList;
// Undocumented signature, so no device is expected: entering the export is what
// the audit has to see, and a fault inside it is swallowed.
static void callCoreCreate()
{
    using Core = HRESULT(WINAPI*)(void*, void*, UINT, const void*, UINT, void*);
    const auto create = reinterpret_cast<Core>(
        GetProcAddress(GetModuleHandleW(L"d3d11.dll"), "D3D11CoreCreateDevice"));
    __try
    {
        create(nullptr, nullptr, 0, nullptr, 0, nullptr);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
    }
}
static void tailD3D11() { g_tailContext->ClearState(); }
static void tailD3D12()
{
    ID3D12CommandList* lists[] = {g_tailList};
    g_tailQueue->ExecuteCommandLists(1, lists);
}

#define CHECK(x) do { const HRESULT hr_ = (x); if (FAILED(hr_)) { std::printf("FAIL 0x%08x %s\n", unsigned(hr_), #x); return 1; } } while (0)

int main(int argc, char** argv)
{
    const bool hybrid = argc > 1 && std::strcmp(argv[1], "hybrid") == 0;
    r5_audit::installD3D12();
    bool debug = false; // "debug": D3D12 + D3D11 debug layers, as with -dxdbg
    for (int i = 2; i < argc; ++i)
        debug = debug || std::strcmp(argv[i], "debug") == 0;
    const UINT flags11 = debug ? D3D11_CREATE_DEVICE_DEBUG : 0;
    if (debug)
    {
        ComPtr<ID3D12Debug> layer;
        CHECK(D3D12GetDebugInterface(IID_PPV_ARGS(&layer)));
        layer->EnableDebugLayer();
    }

    ComPtr<IDXGIFactory4> factory;
    CHECK(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    ComPtr<IDXGIAdapter> warp;
    CHECK(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));

    ComPtr<ID3D11Device> device11;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D12Device> device12;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    if (hybrid)
    {
        CHECK(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device12)));
        D3D12_COMMAND_QUEUE_DESC desc{};
        CHECK(device12->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue)));
        r5_audit::installQueue(queue.Get());
        IUnknown* queues[] = {queue.Get()};
        r5_audit::count(r5_audit::Id::On12);
        CHECK(D3D11On12CreateDevice(device12.Get(), flags11, nullptr, 0, queues, 1, 0, &device11, &context, nullptr));
        CHECK(device12->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    }
    else
    {
        r5_audit::count(r5_audit::Id::Device11);
        CHECK(D3D11CreateDevice(warp.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags11, nullptr, 0, D3D11_SDK_VERSION,
            &device11, nullptr, &context));
    }
    r5_audit::installD3D11(device11.Get(), context.Get());
    ComPtr<ID3D11DeviceContext> deferred;
    r5_audit::count(r5_audit::Id::Deferred);
    CHECK(device11->CreateDeferredContext(0, &deferred));
    r5_audit::registerContext(deferred.Get(), 1);

    D3D11_TEXTURE2D_DESC td{};
    td.Width = td.Height = 64;
    td.MipLevels = td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> a, b;
    CHECK(device11->CreateTexture2D(&td, nullptr, &a));
    CHECK(device11->CreateTexture2D(&td, nullptr, &b));
    ComPtr<ID3D11RenderTargetView> rtv;
    CHECK(device11->CreateRenderTargetView(a.Get(), nullptr, &rtv));

    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    if (hybrid)
    {
        CHECK(device12->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)));
        CHECK(device12->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
            IID_PPV_ARGS(&list)));
        CHECK(list->Close());
    }

    bool unscoped = false, live = false;
    for (int i = 2; i < argc; ++i)
    {
        unscoped = unscoped || std::strcmp(argv[i], "unscoped") == 0;
        live = live || std::strcmp(argv[i], "live") == 0;
    }
    ComPtr<IDXGISwapChain1> swapchain;
    HWND window = nullptr;
    ComPtr<IDXGISwapChain> swapchain11; // r4: DXGI's own D3D11 work at Present
    if (!hybrid)
    {
        window = CreateWindowExW(0, L"STATIC", L"warp_probe", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr,
            GetModuleHandleW(nullptr), nullptr); // never shown
        DXGI_SWAP_CHAIN_DESC sd{};
        sd.BufferDesc.Width = sd.BufferDesc.Height = 64;
        sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount = 1;
        sd.OutputWindow = window;
        sd.Windowed = TRUE;
        CHECK(factory->CreateSwapChain(device11.Get(), &sd, &swapchain11));
    }
    if (hybrid)
    {
        window = CreateWindowExW(0, L"STATIC", L"warp_probe", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr,
            GetModuleHandleW(nullptr), nullptr); // never shown
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width = sd.Height = 64;
        sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount = 2;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        CHECK(factory->CreateSwapChainForHwnd(queue.Get(), window, &sd, nullptr, nullptr, &swapchain));
    }
    // A diagnostic-capture context, registered as the engine's UI reference does.
    ComPtr<ID3D11DeviceContext> diagnostic;
    CHECK(device11->CreateDeferredContext(0, &diagnostic));
    {
        const r5_audit::DiagnosticContextScope capture(diagnostic.Get());
        diagnostic->ClearState();
        // The capture records a list and executes it, as the UI reference does.
        ComPtr<ID3D11CommandList> captured;
        CHECK(diagnostic->FinishCommandList(FALSE, &captured));
        context->ExecuteCommandList(captured.Get(), TRUE);
    }
    for (int i = 2; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "coredevice") == 0)
            callCoreCreate();
        if (std::strcmp(argv[i], "diag-late") == 0)
            diagnostic->ClearState(); // after the capture ended
        if (std::strcmp(argv[i], "extradevice") == 0)
        {
            // A device no engine site accounts for; only CDB can see it.
            ComPtr<ID3D11Device> extra;
            CHECK(D3D11CreateDevice(warp.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0,
                D3D11_SDK_VERSION, &extra, nullptr, nullptr));
        }
    }

    const float colour[4] = {1, 0, 0, 1};
    for (unsigned frame = 0; frame < 4; ++frame)
    {
        r5_audit::frameEnd(frame < 2 ? r5_audit::Phase::Menu : r5_audit::Phase::Game);
        const r5_audit::ViewScope view(r5_audit::View::Main);
        context->ClearRenderTargetView(rtv.Get(), colour);
        context->CopyResource(b.Get(), a.Get());
        deferred->ClearState();
        if (!live) // the R4 world records lists on pool contexts; the native one does not
        {
            deferred->CopyResource(b.Get(), a.Get());
            ComPtr<ID3D11CommandList> recorded;
            CHECK(deferred->FinishCommandList(FALSE, &recorded));
            context->ExecuteCommandList(recorded.Get(), FALSE);
        }
        context->Flush();
        if (hybrid)
        {
            ID3D12CommandList* lists[] = {list.Get()};
            r5_audit::count(r5_audit::Id::Execute12);
            const r5_audit::SubmitScope submit("present");
            queue->ExecuteCommandLists(1, lists);
            CHECK(queue->Signal(fence.Get(), frame + 1));
        }
        if (!hybrid)
        {
            if (unscoped)
                CHECK(swapchain11->Present(0, 0));
            else
            {
                const r5_audit::PresentScope presenting;
                CHECK(swapchain11->Present(0, 0));
            }
        }
        if (hybrid)
        {
            if (unscoped)
                CHECK(swapchain->Present(0, 0));
            else
            {
                const r5_audit::PresentScope presenting;
                CHECK(swapchain->Present(0, 0));
            }
        }
        if (hybrid)
            r5_audit::count(r5_audit::Id::Present);
    }
    if (hybrid)
        while (fence->GetCompletedValue() < 4)
            Sleep(1);
    r5_audit::frameEnd(r5_audit::Phase::Shutdown);
    context->ClearState();
    context->Flush();
    r5_audit::emitCompleted(line, hybrid ? "hybrid" : "r4");
    r5_audit::emitLate(line);
    for (int i = 2; i < argc; ++i)
    {
        const bool atExit11 = std::strcmp(argv[i], "tail-d3d11") == 0;
        const bool atExit12 = hybrid && std::strcmp(argv[i], "tail-d3d12") == 0;
        const bool atDetach = std::strcmp(argv[i], "tail-dll") == 0;
        if (!atExit11 && !atExit12 && !atDetach)
            continue;
        context.CopyTo(&g_tailContext);
        if (atExit11)
            std::atexit(tailD3D11);
        if (atExit12)
        {
            queue.CopyTo(&g_tailQueue);
            list.CopyTo(&g_tailList);
            std::atexit(tailD3D12);
        }
        if (atDetach)
        {
            const HMODULE dll = LoadLibraryW(L"tail_dll.dll");
            const auto arm = dll ? reinterpret_cast<void (*)(void (*)())>(GetProcAddress(dll, "arm")) : nullptr;
            if (!arm)
            {
                std::printf("FAIL tail_dll.dll\n");
                return 1;
            }
            arm(tailD3D11);
        }
    }
    if (hybrid) // the presents must retire before the swapchain goes
    {
        CHECK(queue->Signal(fence.Get(), 100));
        while (fence->GetCompletedValue() < 100)
            Sleep(1);
    }
    swapchain.Reset();
    swapchain11.Reset();
    if (window)
        DestroyWindow(window);
    std::fflush(stdout);
    return 0;
}
