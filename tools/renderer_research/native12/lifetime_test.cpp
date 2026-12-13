// lifetime_test.cpp — N1 milestone 4: safe resize/recreate and shutdown with pending work.
//
// Exercises the REAL r5::NativeFrames ring, r5::native::Probe (M2) and
// r5::native::Draw (M3 offscreen pipe, next to the Probe) against a
// hidden-window DXGI swapchain on a physical adapter with the D3D12 debug
// layer enabled, without 11On12 or any legacy dependency.
//
// Per era: normal frames (> ring size, each with Present), then a gated
// pending phase (test-only CPU-signalled queue WAIT gate, three submits
// touching a swap buffer plus native memory probe and offscreen draw, no
// present in the gated phase), pending assertions at drain entry, gated
// drain, idempotent repeat drain, then ResizeBuffers (both dims change)
// with no intervening Present: a Present here would queue swapchain work
// referencing a back buffer after the last fence wait, so ResizeBuffers
// would final-
// release that buffer with GPU work still in flight (#921). Final teardown
// repeats the gated phase with work pending at drain entry. Back buffers
// see plain PRESENT -> RENDER_TARGET -> PRESENT
// transitions only (no swapchain clear). Every serial, resource readback
// and draw pixel is verified; the info queue must show zero
// warnings/errors/corruption and zero discards; live device children are
// parsed from the info queue LIVE_* report after full release.
//
// Build (compile/link only, outputs in TEMP) from the checkout root:
//   cl /nologo /W4 /WX /DNOMINMAX /std:c++20 /EHsc ^
//     tools\renderer_research\native12\lifetime_test.cpp ^
//     /Fo%TEMP%\r5lifetest\ /Fe%TEMP%\r5lifetest\lifetime_test.exe ^
//     /link d3d12.lib dxgi.lib dxguid.lib d3dcompiler.lib user32.lib
// Owner runs the binary on a physical GPU (PS7); never WARP, never the game.

#include "../../../ogsr_engine/Layers/xrRenderDX10/r5_native_draw.h"
#include "../../../ogsr_engine/Layers/xrRenderDX10/r5_native_frames.h"
#include "../../../ogsr_engine/Layers/xrRenderDX10/r5_native_probe.h"

#include <windows.h>

#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

int g_checks = 0;
int g_fails = 0;

#define EXPECT(cond, label)                                           \
    do {                                                              \
        ++g_checks;                                                   \
        if (!(cond)) {                                                \
            ++g_fails;                                                \
            std::printf("FAIL %s line=%d\n", label, __LINE__);         \
        }                                                             \
    } while (0)

[[noreturn]] void Fatal(const char* op, HRESULT hr)
{
    std::printf("FATAL %s hr=0x%08lX\n", op, static_cast<unsigned long>(hr));
    throw std::runtime_error(op);
}

void CheckHR(HRESULT hr, const char* op)
{
    if (FAILED(hr))
        Fatal(op, hr);
}

struct EventHandle {
    HANDLE value = nullptr;
    ~EventHandle()
    {
        if (value != nullptr)
            CloseHandle(value);
    }
    EventHandle(const EventHandle&) = delete;
    EventHandle& operator=(const EventHandle&) = delete;
    EventHandle() = default;
};

// Test-only gate release: the queue WAIT gate below exists solely to force
// pending work for this test (never production). Every queue wait runs with
// a live guard, so exception unwind always signals the gate first and no
// wait can hang on gated GPU work.
struct GateReleaser {
    ID3D12Fence* fence = nullptr;
    UINT64 value = 1;
    bool released = false;
    void release()
    {
        if (!released && fence != nullptr)
        {
            fence->Signal(value);
            released = true;
        }
    }
    ~GateReleaser() { release(); }
};

std::string NarrowName(const wchar_t* wide)
{
    std::string out;
    for (const wchar_t* p = wide; *p != L'\0'; ++p)
        out.push_back(*p < 128 ? static_cast<char>(*p) : '?');
    return out;
}

D3D12_RESOURCE_BARRIER Barrier(ID3D12Resource* resource,
    D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = resource;
    barrier.Transition.StateBefore = before;
    barrier.Transition.StateAfter = after;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    return barrier;
}

struct Ctx {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    HANDLE event = nullptr;
    unsigned long long fenceNext = 1; // 0 is the "no work" sentinel: never signalled
    ComPtr<ID3D12Fence> gate; // test-only CPU-signalled gate fence
    UINT64 gateValue = 0;
    ComPtr<IDXGISwapChain3> swap;
    r5::NativeFrames ring;
    r5::native::Probe probe;
    r5::native::Draw draw; // M3 offscreen pipe, next to the Probe
    unsigned width = 0, height = 0;
    unsigned long long submitted = 0; // frames executed + signalled
    unsigned presented = 0, occluded = 0;
};

// One frame: ring acquire (no wait expected: slots are free at every call
// site by construction), probe exercise plus the real M3 draw on the open
// list, plain back-buffer PRESENT -> RENDER_TARGET -> PRESENT transitions
// (no swapchain clear), close, execute, shared-timeline signal, publish +
// commit. Never presents here; the caller presents only when ungated.
// Slot/fence outs are optional; the gated phase passes them to assert
// pending state at drain entry.
void SubmitFrame(Ctx& c, ID3D12Resource* back, bool gated,
    unsigned* slotOut, unsigned long long* fenceOut)
{
    ID3D12GraphicsCommandList* list = nullptr;
    unsigned slot = 0;
    unsigned long long serial = 0;
    CheckHR(c.ring.begin(c.fence.Get(), c.event, &list, &slot, &serial), "ring-begin");
    if (serial == 0 || serial == UINT64_MAX)
        Fatal("serial-sentinel", E_FAIL);
    const UINT64 completed = c.fence->GetCompletedValue();
    if (completed == UINT64_MAX)
        Fatal("completed-sentinel", DXGI_ERROR_DEVICE_REMOVED);
    CheckHR(c.probe.beginFrame(list, slot, completed), "probe-begin");
    CheckHR(c.draw.beginFrame(list, slot, serial, c.probe.arenaFor(slot), c.probe.frameTable()),
        "draw-begin");
    const D3D12_RESOURCE_BARRIER toRT =
        Barrier(back, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    list->ResourceBarrier(1, &toRT);
    const D3D12_RESOURCE_BARRIER toPresent =
        Barrier(back, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
    list->ResourceBarrier(1, &toPresent);
    CheckHR(list->Close(), "list-close");
    if (gated)
        CheckHR(c.queue->Wait(c.gate.Get(), c.gateValue), "queue-gate-wait");
    ID3D12CommandList* lists[1] = { list };
    c.queue->ExecuteCommandLists(1, lists);
    c.probe.executed();
    const unsigned long long signalled = c.fenceNext++;
    if (signalled == 0 || signalled == UINT64_MAX)
        Fatal("signal-sentinel", E_FAIL);
    CheckHR(c.queue->Signal(c.fence.Get(), signalled), "queue-signal");
    c.ring.publish(slot, serial, signalled);
    CheckHR(c.probe.commit(signalled), "probe-commit");
    CheckHR(c.draw.commit(signalled), "draw-commit");
    if (slotOut != nullptr)
        *slotOut = slot;
    if (fenceOut != nullptr)
        *fenceOut = signalled;
    ++c.submitted;
}

void PresentOnce(Ctx& c)
{
    const HRESULT pr = c.swap->Present(0, 0);
    if (pr == DXGI_STATUS_OCCLUDED)
    {
        ++c.occluded; // hidden window: accepted and reported
        std::printf("PRESENT occluded size=%ux%u\n", c.width, c.height);
    }
    else
        CheckHR(pr, "present");
    ++c.presented;
}

// Normal frame: current back buffer through SubmitFrame, then Present.
// Ungated: slot reuse may use the bounded ring wait (production path).
void NormalFrame(Ctx& c)
{
    const UINT index = c.swap->GetCurrentBackBufferIndex();
    if (index >= 2)
        Fatal("backbuffer-index", DXGI_ERROR_INVALID_CALL);
    ComPtr<ID3D12Resource> back;
    CheckHR(c.swap->GetBuffer(index, IID_PPV_ARGS(&back)), "get-buffer");
    SubmitFrame(c, back.Get(), false, nullptr, nullptr);
    PresentOnce(c);
}

// Queue idle + verify every serial and resource readback. Idempotent: a
// repeat with nothing pending succeeds and verifies nothing new.
void IdleDrain(Ctx& c, const char* phase)
{
    const unsigned long long drainVal = c.fenceNext++;
    if (drainVal == 0 || drainVal == UINT64_MAX)
        Fatal("drain-sentinel", E_FAIL);
    CheckHR(c.queue->Signal(c.fence.Get(), drainVal), "idle-signal");
    CheckHR(r5::WaitForValue(c.fence.Get(), drainVal, c.event), "idle-wait");
    CheckHR(c.device->GetDeviceRemovedReason(), "idle-device-ok");
    const auto ringBefore = c.ring.verified();
    const auto probeBefore = c.probe.verified();
    const auto drawBefore = c.draw.verified();
    CheckHR(c.ring.drainVerify(), "idle-ring-drain");
    CheckHR(c.probe.drain(c.fence->GetCompletedValue()), "idle-probe-drain");
    CheckHR(c.draw.drain(c.fence->GetCompletedValue()), "idle-draw-drain");
    std::printf("DRAIN phase=%s ring-verified=%llu probe-verified=%llu draw-verified=%llu\n", phase,
        c.ring.verified() - ringBefore, c.probe.verified() - probeBefore,
        c.draw.verified() - drawBefore);
}

// Gated pending phase: drain to free slots first (so no slot-reuse wait can
// occur while gated and no Present is issued while gated), arm the
// test-only gate, submit three frames behind it touching the swap buffer
// and the native probe, assert all three retirement fences still incomplete
// at drain entry, then drain (signal after pending, release gate, bounded
// wait), verify, and repeat the idle drain for idempotence.
void GatedPhase(Ctx& c, const char* era)
{
    IdleDrain(c, "pre-gate");
    for (unsigned i = 0; i < r5::kNativeFrameSlots; ++i)
        EXPECT(c.ring.fenceFor(i) == 0, "slot-free-pre-gate");

    ++c.gateValue;
    GateReleaser guard{ c.gate.Get(), c.gateValue, false };
    const auto epochsBefore = c.probe.epochs();

    const UINT index = c.swap->GetCurrentBackBufferIndex();
    if (index >= 2)
        Fatal("gate-backbuffer-index", DXGI_ERROR_INVALID_CALL);
    ComPtr<ID3D12Resource> back;
    CheckHR(c.swap->GetBuffer(index, IID_PPV_ARGS(&back)), "gate-get-buffer");

    unsigned slots[3]{};
    unsigned long long fences[3]{};
    for (int i = 0; i < 3; ++i)
        SubmitFrame(c, back.Get(), true, &slots[i], &fences[i]);

    // Pending at drain entry: every submitted retirement fence incomplete,
    // UINT64_MAX completion rejected.
    unsigned pending = 0;
    for (int i = 0; i < 3; ++i)
    {
        const unsigned long long retired = c.fence->GetCompletedValue();
        EXPECT(retired != UINT64_MAX, "pending-no-sentinel");
        EXPECT(fences[i] != 0 && fences[i] != UINT64_MAX, "pending-fence-sane");
        EXPECT(c.ring.fenceFor(slots[i]) == fences[i], "pending-slot-fence");
        if (retired < fences[i])
            ++pending;
    }
    EXPECT(pending == 3, "pending-all-three");
    std::printf("PENDING era=%s submitted-behind-gate=3 incomplete=%u\n", era, pending);

    // Drain: signal sits after the pending work in queue order, then the
    // CPU releases the gate, then one bounded wait for queue idle.
    const unsigned long long drainVal = c.fenceNext++;
    if (drainVal == 0 || drainVal == UINT64_MAX)
        Fatal("gated-drain-sentinel", E_FAIL);
    CheckHR(c.queue->Signal(c.fence.Get(), drainVal), "gated-drain-signal");
    guard.release();
    CheckHR(r5::WaitForValue(c.fence.Get(), drainVal, c.event), "gated-drain-wait");
    CheckHR(c.device->GetDeviceRemovedReason(), "gated-device-ok");
    const auto ringBefore = c.ring.verified();
    const auto probeBefore = c.probe.verified();
    const auto drawBefore = c.draw.verified();
    CheckHR(c.ring.drainVerify(), "gated-ring-drain");
    CheckHR(c.probe.drain(c.fence->GetCompletedValue()), "gated-probe-drain");
    CheckHR(c.draw.drain(c.fence->GetCompletedValue()), "gated-draw-drain");
    EXPECT(c.ring.verified() == ringBefore + 3, "gated-ring-serials");
    EXPECT(c.probe.verified() == probeBefore + 3, "gated-probe-readbacks");
    EXPECT(c.draw.verified() == drawBefore + 3, "gated-draw-pixels");
    std::printf("DRAIN era=%s gated-ok=1 ring-verified=%llu probe-verified=%llu draw-verified=%llu\n",
        era, c.ring.verified() - ringBefore, c.probe.verified() - probeBefore,
        c.draw.verified() - drawBefore);

    IdleDrain(c, "repeat-idempotent");
    EXPECT(c.ring.verified() == ringBefore + 3, "repeat-ring-stable");
    EXPECT(c.probe.verified() == probeBefore + 3, "repeat-probe-stable");
    EXPECT(c.draw.verified() == drawBefore + 3, "repeat-draw-stable");
    // The pre-gate drain ended the epoch, so the gated submits must have
    // started exactly one fresh epoch (Probe::drain ends epochs).
    EXPECT(c.probe.epochs() == epochsBefore + 1, "gated-fresh-epoch");

    back.Reset(); // no swap-buffer reference may survive into resize
}

void Resize(Ctx& c, unsigned width, unsigned height)
{
    CheckHR(c.swap->ResizeBuffers(2, width, height, DXGI_FORMAT_UNKNOWN, 0), "resize-buffers");
    for (unsigned i = 0; i < 2; ++i)
    {
        ComPtr<ID3D12Resource> back;
        CheckHR(c.swap->GetBuffer(i, IID_PPV_ARGS(&back)), "resize-get-buffer");
        const D3D12_RESOURCE_DESC desc = back->GetDesc();
        EXPECT(desc.Width == width && desc.Height == height, "resize-dims");
    }
    c.width = width;
    c.height = height;
    std::printf("RESIZE size=%ux%u dims-ok=1\n", width, height);
}

struct InfoTotals {
    unsigned errors = 0;
    unsigned warnings = 0;
    unsigned infos = 0;
};

// No suppressions: default retrieval filter untouched, nothing cleared.
// Fails closed on any stored warning/error/corruption or any discard.
InfoTotals CheckInfoQueue(ID3D12InfoQueue* info)
{
    InfoTotals totals{};
    const UINT64 n = info->GetNumStoredMessagesAllowedByRetrievalFilter();
    for (UINT64 i = 0; i < n; ++i)
    {
        SIZE_T bytes = 0;
        if (FAILED(info->GetMessage(i, nullptr, &bytes)))
            Fatal("info-size", E_FAIL);
        std::vector<unsigned char> storage(bytes);
        auto* msg = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
        if (FAILED(info->GetMessage(i, msg, &bytes)))
            Fatal("info-get", E_FAIL);
        if (msg->Severity == D3D12_MESSAGE_SEVERITY_CORRUPTION ||
            msg->Severity == D3D12_MESSAGE_SEVERITY_ERROR)
        {
            ++totals.errors;
            std::printf("D3D12 error id=%u: %s\n", msg->ID, msg->pDescription);
        }
        else if (msg->Severity == D3D12_MESSAGE_SEVERITY_WARNING)
        {
            ++totals.warnings;
            std::printf("D3D12 warning id=%u: %s\n", msg->ID, msg->pDescription);
        }
        else
            ++totals.infos;
    }
    const UINT64 discarded = info->GetNumMessagesDiscardedByMessageCountLimit();
    std::printf("INFO errors=%u warnings=%u infos=%u discarded=%llu\n",
        totals.errors, totals.warnings, totals.infos, discarded);
    EXPECT(totals.errors == 0, "info-no-errors");
    EXPECT(totals.warnings == 0, "info-no-warnings");
    EXPECT(discarded == 0, "info-no-discards");
    return totals;
}

// Parses the live-object report the debug layer appends to the info queue
// (baseline count taken before the report, so only added messages count).
// Only the device itself may remain live (our ComPtr and the info queue
// hold it); any other LIVE_* device child is a leak and fails closed.
// Requiring the summary keeps the check nonvacuous: a silent report, or
// any unexpected post-teardown message, fails instead of passing.
void InspectLiveReport(ID3D12InfoQueue* info, UINT64 before)
{
    const UINT64 after = info->GetNumStoredMessagesAllowedByRetrievalFilter();
    EXPECT(after > before, "live-report-present");
    bool sawSummary = false;
    for (UINT64 i = before; i < after; ++i)
    {
        SIZE_T bytes = 0;
        if (FAILED(info->GetMessage(i, nullptr, &bytes)))
            Fatal("live-size", E_FAIL);
        std::vector<unsigned char> storage(bytes);
        auto* msg = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
        if (FAILED(info->GetMessage(i, msg, &bytes)))
            Fatal("live-get", E_FAIL);
        if (msg->ID == D3D12_MESSAGE_ID_LIVE_OBJECT_SUMMARY)
        {
            sawSummary = true;
            std::printf("LIVE summary: %s\n", msg->pDescription);
        }
        else if (msg->ID == D3D12_MESSAGE_ID_LIVE_DEVICE)
        {
            std::printf("LIVE device: %s\n", msg->pDescription);
        }
        else
        {
            ++g_checks;
            ++g_fails;
            std::printf("FAIL live-leak id=%u: %s\n", msg->ID, msg->pDescription);
        }
    }
    EXPECT(sawSummary, "live-summary-present");
}

HWND MakeHiddenWindow(HINSTANCE instance)
{
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = instance;
    wc.lpszClassName = L"R5LifetimeHidden";
    if (RegisterClassW(&wc) == 0)
        Fatal("register-class", HRESULT_FROM_WIN32(GetLastError()));
    // Process-owned, never shown, WS_EX_NOACTIVATE: hidden, never activated.
    HWND hwnd = CreateWindowExW(WS_EX_NOACTIVATE, wc.lpszClassName, L"",
        WS_POPUP, 0, 0, 64, 64, nullptr, nullptr, instance, nullptr);
    if (hwnd == nullptr)
        Fatal("create-window", HRESULT_FROM_WIN32(GetLastError()));
    return hwnd;
}

void Run()
{
    ComPtr<ID3D12Debug> debug;
    CheckHR(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)), "debug-layer");
    debug->EnableDebugLayer();

    ComPtr<IDXGIFactory4> factory;
    CheckHR(CreateDXGIFactory2(DXGI_CREATE_FACTORY_DEBUG, IID_PPV_ARGS(&factory)), "factory");

    ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0;; ++i)
    {
        ComPtr<IDXGIAdapter1> candidate;
        if (factory->EnumAdapters1(i, &candidate) == DXGI_ERROR_NOT_FOUND)
            break;
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(candidate->GetDesc1(&desc)))
            continue;
        if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0)
            continue; // physical GPU only: never WARP
        if (FAILED(D3D12CreateDevice(candidate.Get(), D3D_FEATURE_LEVEL_11_0,
                __uuidof(ID3D12Device), nullptr)))
            continue;
        adapter = candidate;
        break;
    }
    if (adapter.Get() == nullptr)
        Fatal("no-hardware-adapter", E_FAIL);
    DXGI_ADAPTER_DESC1 adesc{};
    CheckHR(adapter->GetDesc1(&adesc), "adapter-desc");
    std::printf("ADAPTER name=%s hardware=1\n", NarrowName(adesc.Description).c_str());

    Ctx c;
    CheckHR(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&c.device)), "device");
    ComPtr<ID3D12InfoQueue> info;
    CheckHR(c.device.As(&info), "info-queue");
    // Bounded history only (matches hybrid production); no filters, no
    // suppressions, nothing cleared: every message stays retrievable.
    CheckHR(info->SetMessageCountLimit(262144), "info-limit");

    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    CheckHR(c.device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&c.queue)), "queue");
    CheckHR(c.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&c.fence)), "fence");
    CheckHR(c.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&c.gate)), "gate-fence");
    c.event = CreateEventExW(nullptr, nullptr, 0, EVENT_ALL_ACCESS);
    if (c.event == nullptr)
        Fatal("event", HRESULT_FROM_WIN32(GetLastError()));

    CheckHR(c.ring.init(c.device.Get()), "ring-init");
    CheckHR(c.probe.init(c.device.Get()), "probe-init");
    EXPECT(c.probe.initialized() && c.probe.healthy(), "probe-healthy");

    CheckHR(c.draw.init(c.device.Get()), "draw-init");
    EXPECT(c.draw.initialized() && c.draw.healthy(), "draw-healthy");
    EXPECT(c.draw.psos() == 1 && c.draw.hits() == 1, "draw-pso-cache");
    std::printf("DRAW psos=%u cache-hits=%llu\n", c.draw.psos(), c.draw.hits());

    const HWND hwnd = MakeHiddenWindow(GetModuleHandleW(nullptr));
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = 320;
    sd.Height = 200;
    sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    ComPtr<IDXGISwapChain1> swap1;
    CheckHR(factory->CreateSwapChainForHwnd(c.queue.Get(), hwnd, &sd, nullptr, nullptr, &swap1),
        "swapchain");
    CheckHR(swap1.As(&c.swap), "swapchain3");
    swap1.Reset(); // the QI source must not outlive the checkout: no hidden refs
    c.width = 320;
    c.height = 200;

    constexpr unsigned kSizes[3][2] = { { 320, 200 }, { 640, 360 }, { 480, 270 } };
    for (int era = 0; era < 3; ++era)
    {
        std::printf("ERA %d size=%ux%u\n", era, c.width, c.height);
        const auto epochsBefore = c.probe.epochs();
        for (int i = 0; i < 5; ++i) // > ring size: exercises retire-at-reuse
            NormalFrame(c);
        EXPECT(c.probe.epochs() > epochsBefore, "fresh-epoch");
        GatedPhase(c, era == 0 ? "resize-0" : era == 1 ? "resize-1" : "pre-shutdown");
        // No Present between the gated drain and Resize: it would queue
        // swapchain work after the last fence wait, leaving a back buffer
        // in flight when ResizeBuffers final-releases it (#921).
        std::printf("COUNTS era=%d submitted=%llu ring-verified=%llu probe-verified=%llu "
                    "draw-verified=%llu draws=%llu uploads=%llu tables=%llu epochs=%llu "
                    "presented=%u occluded=%u\n",
            era, c.submitted, c.ring.verified(), c.probe.verified(), c.draw.verified(),
            c.draw.draws(), c.probe.uploads(), c.probe.tables(), c.probe.epochs(),
            c.presented, c.occluded);
        if (era < 2)
            Resize(c, kSizes[era + 1][0], kSizes[era + 1][1]);
    }

    // Final teardown with work pending at drain entry.
    GatedPhase(c, "shutdown");
    const unsigned long long lastSignal = c.fenceNext - 1;
    // Measured books, not assumptions: the real completed fence must cover
    // the last signal, and every submitted frame must be GPU-verified in
    // both the ring and the probe, with uploads == 3 per epoch.
    const UINT64 finalCompleted = c.fence->GetCompletedValue();
    EXPECT(finalCompleted != UINT64_MAX, "final-no-sentinel");
    EXPECT(finalCompleted >= lastSignal, "final-queue-idle");
    EXPECT(c.ring.verified() == c.submitted, "all-serials-retired");
    EXPECT(c.probe.verified() == c.submitted, "all-readbacks-retired");
    EXPECT(c.probe.tables() == c.submitted, "all-tables-committed");
    EXPECT(c.probe.uploads() == 3 * c.probe.epochs(), "uploads-match-epochs");
    EXPECT(c.draw.verified() == c.ring.verified(), "draw-verified-matches-ring");
    EXPECT(c.draw.draws() == c.submitted, "all-draws-committed");

    // Destroy everything before the live-children check.
    c.probe.reset();
    c.ring.release();
    c.draw.reset();
    c.gate.Reset();
    c.swap.Reset();
    c.queue.Reset();
    c.fence.Reset();
    EXPECT(c.probe.uploads() > 0, "evidence-survives-reset");
    if (c.event != nullptr)
    {
        CloseHandle(c.event);
        c.event = nullptr;
    }
    EXPECT(c.gate.Get() == nullptr, "gate-released");
    EXPECT(c.swap.Get() == nullptr, "swap-released");
    EXPECT(c.queue.Get() == nullptr, "queue-released");
    EXPECT(c.fence.Get() == nullptr, "fence-released");

    CheckInfoQueue(info.Get());

    ComPtr<ID3D12DebugDevice> debugDevice;
    CheckHR(c.device.As(&debugDevice), "debug-device");
    const UINT64 liveBefore = info->GetNumStoredMessagesAllowedByRetrievalFilter();
    // SUMMARY is required for the LIVE_OBJECT_SUMMARY message the parse
    // below asserts; DETAIL alone never emits it.
    CheckHR(debugDevice->ReportLiveDeviceObjects(
        D3D12_RLDO_SUMMARY | D3D12_RLDO_DETAIL | D3D12_RLDO_IGNORE_INTERNAL), "live-report");
    InspectLiveReport(info.Get(), liveBefore);
    debugDevice.Reset();
    info.Reset();
    factory.Reset();
    EXPECT(debugDevice.Get() == nullptr, "debugdevice-released");
    EXPECT(info.Get() == nullptr, "info-released");
    // Last device reference: Reset() returns the remaining refcount, so
    // zero proves the device itself was destroyed, not merely detached.
    EXPECT(c.device.Reset() == 0, "device-reset-zero");
    EXPECT(c.device.Get() == nullptr, "device-released");
    DestroyWindow(hwnd);

    std::printf("SHUTDOWN submitted=%llu ring-verified=%llu probe-verified=%llu tables=%llu "
                "draw-verified=%llu draws=%llu uploads=%llu epochs=%llu last-signal=%llu "
                "final-completed=%llu presented=%u occluded=%u\n",
        c.submitted, c.ring.verified(), c.probe.verified(), c.probe.tables(),
        c.draw.verified(), c.draw.draws(), c.probe.uploads(), c.probe.epochs(),
        lastSignal, finalCompleted, c.presented, c.occluded);
    std::printf("RESULT checks=%d fails=%d\n", g_checks, g_fails);
    if (g_fails != 0)
        throw std::runtime_error("lifetime assertions failed");
}

} // namespace

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0); // progress survives a crash
    try
    {
        Run();
        return 0;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "FAIL: %s checks=%d fails=%d\n", e.what(), g_checks, g_fails);
        return 1;
    }
}
