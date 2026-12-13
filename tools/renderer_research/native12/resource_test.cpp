// resource_test.cpp — standalone D3D12 diagnostic for r5 native arena + registry.
//
// Exercises the real headers ogsr_engine/Layers/xrRenderDX10/r5_native_arena.h
// and r5_native_resources.h against a real device: exact-fit/exhaustion with
// alignment and failure atomicity, 256-padded constants, descriptor count and
// rewind, sticky fence guards (begin sentinel, duplicate seal), invalid
// transitions and COPY_DEST mixing, stale/double-release, clearIdle and
// re-init at changed capacities (slot 3 populated, shrunk away, regrown and
// repopulated: the old generation stays rejected with a live replacement),
// deferred collect (no early reuse, post-fence reuse), plus gated pending
// work at retirement/drain with bounded waits and CPU release. Unsubmitted
// recording lists are closed and reset (discarded) before any
// collect/clearIdle/reset releases resources they reference. Pending-data
// integrity is verified only via the post-drain GPU readback, never by
// CPU-reading the mapped upload heap (empty read range). Prints
// machine-readable counts. Exit 0 on pass,
// nonzero on any unexpected HRESULT, failed assertion, timeout, device
// removal, debug warning/error or lost info-queue message.
//
// Build (compile/link only, outputs in TEMP) from the checkout root:
//   cl /nologo /W4 /WX /DNOMINMAX /std:c++20 /EHsc \
//     tools\\renderer_research\\native12\\resource_test.cpp \
//     /Fo%TEMP%\\r5restest\\ /Fe%TEMP%\\r5restest\\resource_test.exe \
//     /link d3d12.lib dxgi.lib dxguid.lib
// Run under the T3 GPU mutex (hardware by default, --warp optional).

#include "../../../ogsr_engine/Layers/xrRenderDX10/r5_native_arena.h"
#include "../../../ogsr_engine/Layers/xrRenderDX10/r5_native_resources.h"

#include <windows.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;
using r5::native::FrameArena;
using r5::native::Handle;
using r5::native::Resources;
using r5::native::Table;
using r5::native::UploadSlice;

namespace {

int g_checks = 0;
int g_fails = 0;
int g_uploads = 0;
int g_verified = 0;
int g_tables = 0;
int g_epochs = 0;

#define EXPECT(cond, label)                                                 \
    do {                                                                    \
        ++g_checks;                                                         \
        if (!(cond)) {                                                      \
            ++g_fails;                                                      \
            std::printf("FAIL %s line=%d\n", label, __LINE__);               \
        }                                                                   \
    } while (0)

#define EXPECT_HR(call, want, label)                                        \
    do {                                                                    \
        ++g_checks;                                                         \
        const HRESULT hrGot = (call);                                       \
        const HRESULT hrWant = (want);                                      \
        if (hrGot != hrWant) {                                              \
            ++g_fails;                                                      \
            std::printf("FAIL %s line=%d hr=0x%08lX want=0x%08lX\n", label, \
                __LINE__, static_cast<unsigned long>(hrGot),                \
                static_cast<unsigned long>(hrWant));                        \
        }                                                                   \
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

std::string NarrowName(const wchar_t* wide)
{
    std::string out;
    for (const wchar_t* p = wide; *p != L'\0'; ++p)
        out.push_back(*p < 128 ? static_cast<char>(*p) : '?');
    return out;
}

// Bounded fence wait: never blocks forever. Returns S_OK once completed.
// A UINT64_MAX completion on either read means the device was removed
// (as in r5_native_frames.h), so reject it before any >= comparison:
// UINT64_MAX would otherwise satisfy every target value.
HRESULT WaitForValue(ID3D12Fence* fence, UINT64 value, HANDLE event, DWORD timeoutMs)
{
    const UINT64 first = fence->GetCompletedValue();
    if (first == UINT64_MAX)
        return DXGI_ERROR_DEVICE_REMOVED;
    if (first >= value)
        return S_OK;
    HRESULT hr = fence->SetEventOnCompletion(value, event);
    if (FAILED(hr))
        return hr;
    const DWORD wait = WaitForSingleObject(event, timeoutMs);
    const UINT64 completed = fence->GetCompletedValue();
    if (completed == UINT64_MAX)
        return DXGI_ERROR_DEVICE_REMOVED;
    if (wait != WAIT_OBJECT_0)
        return HRESULT_FROM_WIN32(WAIT_TIMEOUT);
    return completed >= value ? S_OK : E_FAIL;
}

struct InfoStats {
    UINT warnings = 0;
    UINT errors = 0;
    bool lost = false;
};

InfoStats DrainInfo(ID3D12InfoQueue* queue, bool clear)
{
    InfoStats stats{};
    const UINT64 count = queue->GetNumStoredMessagesAllowedByRetrievalFilter();
    for (UINT64 i = 0; i < count; ++i) {
        SIZE_T bytes = 0;
        if (FAILED(queue->GetMessage(i, nullptr, &bytes)))
        {
            stats.lost = true;
            break;
        }
        std::vector<std::uint8_t> storage(bytes);
        auto* msg = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
        if (FAILED(queue->GetMessage(i, msg, &bytes)))
        {
            stats.lost = true;
            break;
        }
        if (msg->Severity == D3D12_MESSAGE_SEVERITY_CORRUPTION ||
            msg->Severity == D3D12_MESSAGE_SEVERITY_ERROR)
        {
            ++stats.errors;
            std::fprintf(stderr, "D3D12 error: %s\n", msg->pDescription);
        }
        else if (msg->Severity == D3D12_MESSAGE_SEVERITY_WARNING)
        {
            ++stats.warnings;
            std::fprintf(stderr, "D3D12 warning: %s\n", msg->pDescription);
        }
    }
    if (queue->GetNumMessagesDiscardedByMessageCountLimit() != 0)
        stats.lost = true;
    if (clear)
        queue->ClearStoredMessages();
    return stats;
}

// Releases the gate fence from the CPU when the scope exits, so a failure
// mid-assertions can never leave gated GPU work (or a later wait) hanging.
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

// Closes an unsubmitted recording list and immediately resets it, discarding
// every resource reference it recorded. Must run before any
// collect()/clearIdle()/reset() that releases a referenced resource:
// releasing first makes the debug layer report deleted resources at Close.
void CloseAndResetList(ID3D12GraphicsCommandList* list, ID3D12CommandAllocator* alloc)
{
    CheckHR(list->Close(), "list-close-discard");
    CheckHR(list->Reset(alloc, nullptr), "list-reset-discard");
}

void FillPattern(std::vector<std::uint8_t>& bytes)
{
    for (size_t i = 0; i < bytes.size(); ++i)
        bytes[i] = static_cast<std::uint8_t>(i & 0xFF);
}

void FillPixels(UINT width, UINT height, UINT pitch, std::vector<std::uint8_t>& bytes)
{
    for (UINT y = 0; y < height; ++y)
        for (UINT x = 0; x < width; ++x)
        {
            std::uint8_t* px = bytes.data() + static_cast<size_t>(y) * pitch + static_cast<size_t>(x) * 4;
            px[0] = static_cast<std::uint8_t>(x & 0xFF);
            px[1] = static_cast<std::uint8_t>(y & 0xFF);
            px[2] = static_cast<std::uint8_t>((x ^ y) & 0xFF);
            px[3] = 255;
        }
}

// Arena unit checks: exact fit, alignment, failure atomicity, constants,
// descriptor count/rewind and sticky fence guards. No GPU execution.
void TestArena(ID3D12Device* device)
{
    FrameArena arena;
    CheckHR(arena.init(device, 1024, 4), "arena.init");
    CheckHR(arena.begin(0), "arena.begin");

    // Alignment: nonzero power of two only; failures must not move cursor.
    UploadSlice bad{};
    EXPECT_HR(arena.upload(16, 3, bad), E_INVALIDARG, "align-non-pow2");
    EXPECT_HR(arena.upload(0, 16, bad), E_INVALIDARG, "upload-zero");
    UploadSlice a{};
    CheckHR(arena.upload(100, 16, a), "upload-100");
    EXPECT(a.offset == 0 && a.size == 100, "upload-offset");
    // 100 bytes at 16 alignment leaves 924; overshoot must fail atomically.
    EXPECT_HR(arena.upload(925, 1, bad), E_OUTOFMEMORY, "exact-oom");
    UploadSlice fit{};
    CheckHR(arena.upload(924, 1, fit), "exact-fit-tail");
    EXPECT(fit.offset == 100 && fit.size == 924, "exact-fit-offset");
    EXPECT_HR(arena.upload(1, 1, bad), E_OUTOFMEMORY, "exhausted");

    // Rewind and prove constants padding + 64 KiB cap on a fresh frame.
    CheckHR(arena.seal(1), "arena.seal-1");
    ++g_epochs;
    EXPECT_HR(arena.seal(2), E_UNEXPECTED, "duplicate-seal-closed");
    EXPECT_HR(arena.begin(0), DXGI_ERROR_WAS_STILL_DRAWING, "begin-incomplete");
    EXPECT_HR(arena.begin(UINT64_MAX), DXGI_ERROR_DEVICE_REMOVED, "begin-sentinel");
    CheckHR(arena.begin(1), "arena-rewind");
    const std::uint8_t one[1] = { 0xAB };
    UploadSlice c{};
    CheckHR(arena.constants(one, 1, c), "constants-1");
    EXPECT(c.size == 256, "constants-padded-size");
    EXPECT(c.cpu[0] == 0xAB && c.cpu[1] == 0 && c.cpu[255] == 0, "constants-zero-pad");
    std::vector<std::uint8_t> big(70000, 7);
    EXPECT_HR(arena.constants(big.data(), 70000, bad), E_INVALIDARG, "constants-cap");

    // Descriptors: exact fit, exhaustion, rewind.
    Table t0{};
    CheckHR(arena.table(4, t0), "table-exact-fit");
    ++g_tables;
    EXPECT(t0.count == 4, "table-count");
    Table tOver{};
    EXPECT_HR(arena.table(1, tOver), E_OUTOFMEMORY, "table-oom");
    EXPECT_HR(arena.table(0, tOver), E_INVALIDARG, "table-zero");
    CheckHR(arena.seal(2), "arena.seal-2");
    ++g_epochs;
    CheckHR(arena.begin(2), "arena-rewind-2");
    Table t1{};
    CheckHR(arena.table(1, t1), "table-after-rewind");
    ++g_tables;
    EXPECT_HR(arena.seal(0), E_INVALIDARG, "seal-zero");
    EXPECT_HR(arena.seal(UINT64_MAX), E_INVALIDARG, "seal-sentinel");
    EXPECT_HR(arena.seal(2), E_INVALIDARG, "seal-nonmonotonic");
    CheckHR(arena.seal(3), "arena.seal-3");
    ++g_epochs;
    arena.reset();
}

// Resource validation without execution: bad states, bad transitions,
// stale and double release, clearIdle and re-init at changed capacities.
void TestResourcesValidation(ID3D12Device* device)
{
    FrameArena arena;
    CheckHR(arena.init(device, 65536, 8), "val-arena.init");
    CheckHR(arena.begin(0), "val-arena.begin");

    ComPtr<ID3D12CommandAllocator> alloc;
    CheckHR(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc)),
        "val-allocator");
    ComPtr<ID3D12GraphicsCommandList> list;
    CheckHR(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr,
        IID_PPV_ARGS(&list)), "val-list");

    Resources res;
    CheckHR(res.init(device, 2), "val-init");
    EXPECT_HR(res.init(device, 2), E_UNEXPECTED, "reinit-while-live");

    std::vector<std::uint8_t> bytes(64, 0x5A);
    Handle badOut{ 0, 0 };
    const auto bothWriteRead =
        static_cast<D3D12_RESOURCE_STATES>(static_cast<UINT>(D3D12_RESOURCE_STATE_COPY_DEST) |
            static_cast<UINT>(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE));
    EXPECT_HR(res.buffer(list.Get(), arena, bytes.data(), 64, bothWriteRead, badOut), E_INVALIDARG,
        "buffer-copy-dest-mixed");
    EXPECT_HR(res.buffer(list.Get(), arena, bytes.data(), 0,
        D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, badOut), E_INVALIDARG, "buffer-zero");
    EXPECT_HR(res.buffer(nullptr, arena, bytes.data(), 64,
        D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, badOut), E_INVALIDARG, "buffer-null-list");
    EXPECT_HR(res.buffer(list.Get(), arena, nullptr, 64,
        D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, badOut), E_INVALIDARG, "buffer-null-src");

    // Impossible sizes rejected before any D3D call.
    EXPECT_HR(res.buffer(list.Get(), arena, bytes.data(), 3ULL * 1024 * 1024 * 1024,
        D3D12_RESOURCE_STATE_COPY_SOURCE, badOut), E_INVALIDARG, "buffer-impossible");
    const UINT hugeDim = 20000;
    EXPECT_HR(res.rgba8(list.Get(), arena, bytes.data(), hugeDim, 4, hugeDim * 4,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, badOut), E_INVALIDARG, "texture-impossible-w");
    EXPECT_HR(res.rgba8(list.Get(), arena, bytes.data(), 4, hugeDim, 16,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, badOut), E_INVALIDARG, "texture-impossible-h");
    EXPECT_HR(res.rgba8(list.Get(), arena, bytes.data(), 4, 4, 15,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, badOut), E_INVALIDARG, "texture-short-pitch");

    Handle buf{};
    CheckHR(res.buffer(list.Get(), arena, bytes.data(), 64,
        D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, buf), "val-buffer");
    ++g_uploads;
    EXPECT_HR(res.transition(list.Get(), buf, D3D12_RESOURCE_STATE_COPY_DEST,
        D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER), E_INVALIDARG, "transition-wrong-before");
    EXPECT_HR(res.transition(list.Get(), buf, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER,
        bothWriteRead), E_INVALIDARG, "transition-mixed-after");
    CheckHR(res.transition(list.Get(), buf, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER,
        D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER), "transition-noop");
    CheckHR(res.transition(list.Get(), buf, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE), "transition-ok");

    // Stale handles and double release.
    Handle stale{ 99, 1 };
    ID3D12Resource* borrowed = nullptr;
    EXPECT_HR(res.get(stale, &borrowed), E_INVALIDARG, "get-stale-index");
    EXPECT_HR(res.get(buf, nullptr), E_INVALIDARG, "get-null-out");
    EXPECT_HR(res.collect(UINT64_MAX), DXGI_ERROR_DEVICE_REMOVED, "collect-sentinel");
    CheckHR(res.retire(buf, 10), "retire-once");
    EXPECT_HR(res.retire(buf, 11), E_INVALIDARG, "double-retire");
    EXPECT_HR(res.get(buf, &borrowed), E_INVALIDARG, "get-retiring");
    EXPECT_HR(res.transition(list.Get(), buf, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        D3D12_RESOURCE_STATE_COPY_SOURCE), E_INVALIDARG, "transition-retiring");

    // Deferred collect: fence 9 releases nothing, fence 10 releases.
    Handle buf2{};
    CheckHR(res.buffer(list.Get(), arena, bytes.data(), 32,
        D3D12_RESOURCE_STATE_COPY_SOURCE, buf2), "val-buffer-2");
    ++g_uploads;
    CheckHR(res.collect(9), "collect-early");
    EXPECT_HR(res.buffer(list.Get(), arena, bytes.data(), 32,
        D3D12_RESOURCE_STATE_COPY_SOURCE, badOut), E_OUTOFMEMORY, "no-early-reuse");
    // The recording list still references the retiring buffer: discard it
    // before collect(10) releases that resource.
    CloseAndResetList(list.Get(), alloc.Get());
    CheckHR(res.collect(10), "collect-ontime");
    CheckHR(res.buffer(list.Get(), arena, bytes.data(), 32,
        D3D12_RESOURCE_STATE_COPY_SOURCE, badOut), "post-fence-reuse");
    ++g_uploads;

    // clearIdle invalidates everything but preserves generations. Discard
    // the recording list first: it references the buffers clearIdle releases.
    const UINT genBefore = badOut.generation;
    CloseAndResetList(list.Get(), alloc.Get());
    CheckHR(res.clearIdle(), "clear-idle");
    EXPECT_HR(res.get(badOut, &borrowed), E_INVALIDARG, "get-after-clear");
    Handle afterClear{};
    CheckHR(arena.seal(10), "val-arena-seal");
    CheckHR(arena.begin(10), "val-arena-rewind");
    CheckHR(res.buffer(list.Get(), arena, bytes.data(), 32,
        D3D12_RESOURCE_STATE_COPY_SOURCE, afterClear), "reuse-after-clear");
    ++g_uploads;
    EXPECT(afterClear.index == badOut.index && afterClear.generation != genBefore, "clear-keeps-history");

    // Re-init at changed capacities: populate slot 3 at capacity 4, shrink
    // to 2, regrow to 4 and repopulate slot 3. The pre-shrink slot-3 handle
    // must stay rejected even while its live replacement resolves. Every
    // reset below is preceded by discarding the recording list that
    // references the buffers the reset releases.
    CloseAndResetList(list.Get(), alloc.Get());
    res.reset();
    CheckHR(res.init(device, 4), "reinit-4");
    CheckHR(arena.seal(11), "val-arena-seal-2");
    CheckHR(arena.begin(11), "val-arena-rewind-2");
    Handle wide[4]{};
    for (UINT i = 0; i < 4; ++i)
    {
        CheckHR(res.buffer(list.Get(), arena, bytes.data(), 16,
            D3D12_RESOURCE_STATE_COPY_SOURCE, wide[i]), "wide-slot");
        ++g_uploads;
    }
    const Handle slot3Old = wide[3];
    EXPECT(slot3Old.index == 3, "wide-slot3-index");
    CloseAndResetList(list.Get(), alloc.Get());
    res.reset();
    CheckHR(res.init(device, 2), "reinit-shrink-2");
    EXPECT_HR(res.get(slot3Old, &borrowed), E_INVALIDARG, "shrunk-handle-dead");
    CheckHR(arena.seal(12), "val-arena-seal-3");
    CheckHR(arena.begin(12), "val-arena-rewind-3");
    Handle narrow{};
    CheckHR(res.buffer(list.Get(), arena, bytes.data(), 16,
        D3D12_RESOURCE_STATE_COPY_SOURCE, narrow), "narrow-slot");
    ++g_uploads;
    CloseAndResetList(list.Get(), alloc.Get());
    res.reset();
    CheckHR(res.init(device, 4), "reinit-grow-4");
    EXPECT_HR(res.get(slot3Old, &borrowed), E_INVALIDARG, "grown-old-handle-dead");
    EXPECT_HR(res.get(narrow, &borrowed), E_INVALIDARG, "narrow-handle-dead-after-reset");
    CheckHR(arena.seal(13), "val-arena-seal-4");
    CheckHR(arena.begin(13), "val-arena-rewind-4");
    Handle wideAgain[4]{};
    for (UINT i = 0; i < 4; ++i)
    {
        CheckHR(res.buffer(list.Get(), arena, bytes.data(), 16,
            D3D12_RESOURCE_STATE_COPY_SOURCE, wideAgain[i]), "wide-again-slot");
        ++g_uploads;
    }
    const Handle slot3New = wideAgain[3];
    EXPECT(slot3New.index == 3 && slot3New.generation != slot3Old.generation,
        "slot3-repopulated-new-generation");
    // Old generation rejected while the live slot-3 replacement resolves.
    EXPECT_HR(res.get(slot3Old, &borrowed), E_INVALIDARG, "stale-slot3-with-live-replacement");
    EXPECT(borrowed == nullptr, "stale-slot3-borrowed-null");
    ID3D12Resource* liveReplacement = nullptr;
    CheckHR(res.get(slot3New, &liveReplacement), "slot3-live-replacement-get");
    EXPECT(liveReplacement != nullptr, "slot3-live-replacement-borrowed");
    CloseAndResetList(list.Get(), alloc.Get());

    // Odd-width footprints: unpadded out-param must equal width*4 while the
    // footprint pitch stays 256-padded; generations must actually assign.
    // `tex` lives in function scope so its resources outlive the recording
    // list: the list is discarded before any collect/reset below releases
    // a resource it references.
    Resources tex;
    {
        CheckHR(tex.init(device, 2), "tex-init");
        CheckHR(arena.seal(14), "tex-arena-seal-prev");
        CheckHR(arena.begin(20), "tex-arena-begin");
        const UINT tw = 7;
        const UINT th = 5;
        const UINT tight = tw * 4;
        std::vector<std::uint8_t> pixels(static_cast<size_t>(th) * tight);
        FillPixels(tw, th, tight, pixels);
        Handle odd{};
        CheckHR(tex.rgba8(list.Get(), arena, pixels.data(), tw, th, tight,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, odd), "odd-width-tight");
        ++g_uploads;
        ID3D12Resource* borrowedTex = nullptr;
        CheckHR(tex.get(odd, &borrowedTex), "odd-width-get");
        EXPECT(borrowedTex != nullptr, "odd-width-borrowed");
        // Padded source pitch exercises the padded destination path.
        const UINT paddedSrc = 32;
        std::vector<std::uint8_t> pixelsPad(static_cast<size_t>(th) * paddedSrc, 0);
        FillPixels(tw, th, paddedSrc, pixelsPad);
        Handle oddPad{};
        CheckHR(tex.rgba8(list.Get(), arena, pixelsPad.data(), tw, th, paddedSrc,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, oddPad), "odd-width-padded-src");
        ++g_uploads;
        // Even width where padded pitch equals the unpadded row size.
        const UINT ew = 64;
        const UINT eh = 2;
        const UINT ePitch = ew * 4;
        std::vector<std::uint8_t> pixelsEven(static_cast<size_t>(eh) * ePitch);
        FillPixels(ew, eh, ePitch, pixelsEven);
        // Registry is full (cap 2): retire one with a fence, then reuse after collect.
        CheckHR(tex.retire(odd, 30), "tex-retire");
        Handle texProbe{ 0, 0 };
        EXPECT_HR(tex.rgba8(list.Get(), arena, pixelsEven.data(), ew, eh, ePitch,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, texProbe), E_OUTOFMEMORY, "tex-no-early-reuse");
        // Discard the recording list before collect releases the retired
        // texture it references.
        CloseAndResetList(list.Get(), alloc.Get());
        CheckHR(tex.collect(30), "tex-collect");
        const UINT genBeforeTex = odd.generation;
        Handle even{};
        CheckHR(arena.seal(22), "tex-arena-seal");
        CheckHR(arena.begin(22), "tex-arena-begin-2");
        CheckHR(tex.rgba8(list.Get(), arena, pixelsEven.data(), ew, eh, ePitch,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, even), "even-width-reuse");
        ++g_uploads;
        EXPECT(even.index == odd.index && even.generation == genBeforeTex + 1, "generation-assigns");
    }

    // Close and discard the recording list before releasing anything it
    // references (tex/res registries and the arena upload resource).
    CloseAndResetList(list.Get(), alloc.Get());
    tex.reset();
    res.reset();
    arena.reset();
}

// Gated pending work: the private queue waits on an unsignalled gate fence
// so submitted uploads stay pending. Assertions run while the retirement
// fence is unretired (no early reuse, data intact, rewind refused); the CPU
// then signals the gate and bounded waits drain. GateReleaser guarantees the
// release on every path including exception unwind.
void TestPending(ID3D12Device* device, ID3D12CommandQueue* queue)
{
    FrameArena arena;
    CheckHR(arena.init(device, 65536, 8), "pend-arena.init");
    CheckHR(arena.begin(100), "pend-arena.begin");

    ComPtr<ID3D12Fence> doneFence;
    CheckHR(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&doneFence)), "pend-done-fence");
    ComPtr<ID3D12Fence> gateFence;
    CheckHR(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gateFence)), "pend-gate-fence");
    GateReleaser gate{ gateFence.Get(), 1, false };

    ComPtr<ID3D12CommandAllocator> alloc;
    CheckHR(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc)),
        "pend-allocator");
    ComPtr<ID3D12GraphicsCommandList> list;
    CheckHR(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr,
        IID_PPV_ARGS(&list)), "pend-list");

    // Scratch probe arena/list stay open while the main frame is sealed, so
    // reuse probes fail in the registry (OOM) rather than in a closed arena.
    FrameArena scratchArena;
    CheckHR(scratchArena.init(device, 65536, 4), "pend-scratch-arena.init");
    CheckHR(scratchArena.begin(200), "pend-scratch-arena.begin");
    ComPtr<ID3D12CommandAllocator> scratchAlloc;
    CheckHR(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&scratchAlloc)),
        "pend-scratch-allocator");
    ComPtr<ID3D12GraphicsCommandList> scratchList;
    CheckHR(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, scratchAlloc.Get(), nullptr,
        IID_PPV_ARGS(&scratchList)), "pend-scratch-list");

    Resources res;
    CheckHR(res.init(device, 3), "pend-init");

    std::vector<std::uint8_t> pattern(256);
    FillPattern(pattern);
    const UINT ptw = 7;
    const UINT pth = 5;
    const UINT ptight = ptw * 4;
    std::vector<std::uint8_t> pixels(static_cast<size_t>(pth) * ptight);
    FillPixels(ptw, pth, ptight, pixels);

    Handle hBuf{};
    CheckHR(res.buffer(list.Get(), arena, pattern.data(), 256,
        D3D12_RESOURCE_STATE_COPY_SOURCE, hBuf), "pend-buffer");
    ++g_uploads;
    Handle hTex{};
    CheckHR(res.rgba8(list.Get(), arena, pixels.data(), ptw, pth, ptight,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, hTex), "pend-texture");
    ++g_uploads;
    Handle hBuf2{};
    CheckHR(res.buffer(list.Get(), arena, pattern.data(), 128,
        D3D12_RESOURCE_STATE_COPY_SOURCE, hBuf2), "pend-buffer-2");
    ++g_uploads;
    Table tab{};
    CheckHR(arena.table(2, tab), "pend-table");
    ++g_tables;
    CheckHR(arena.seal(101), "pend-seal");
    ++g_epochs;

    // Gate the private queue, then submit real work behind the gate.
    CheckHR(queue->Wait(gateFence.Get(), 1), "pend-gate-wait");
    CheckHR(list->Close(), "pend-list-close");
    ID3D12CommandList* lists[1] = { list.Get() };
    queue->ExecuteCommandLists(1, lists);
    res.submitted();
    CheckHR(queue->Signal(doneFence.Get(), 101), "pend-signal");

    // Work must be pending: the retirement fence cannot be complete yet.
    EXPECT(doneFence->GetCompletedValue() < 101, "work-pending");
    // Retire while the retirement fence is still unretired: the handle goes
    // stale at once but its slot must refuse reuse until the fence passes.
    CheckHR(res.retire(hBuf2, 101), "pend-retire-while-pending");
    ID3D12Resource* stale = nullptr;
    EXPECT_HR(res.get(hBuf2, &stale), E_INVALIDARG, "pending-retired-stale");
    // Fourth resource into a full registry: no early reuse while pending.
    Handle reuseCheck{ 0, 0 };
    EXPECT_HR(res.buffer(scratchList.Get(), scratchArena, pattern.data(), 16,
        D3D12_RESOURCE_STATE_COPY_SOURCE, reuseCheck), E_OUTOFMEMORY, "pend-no-early-reuse");
    // Collecting at the still-unretired completed value releases nothing.
    CheckHR(res.collect(doneFence->GetCompletedValue()), "pending-collect-prior");
    EXPECT_HR(res.buffer(scratchList.Get(), scratchArena, pattern.data(), 16,
        D3D12_RESOURCE_STATE_COPY_SOURCE, reuseCheck), E_OUTOFMEMORY, "pend-still-no-reuse");
    EXPECT_HR(arena.begin(100), DXGI_ERROR_WAS_STILL_DRAWING, "pending-begin-refused");
    // Pending-data integrity is not CPU-read from the mapped upload heap
    // (its map has an empty read range); it is verified below via the
    // post-drain GPU readback of hBuf ("readback-bytes").
    ID3D12Resource* live = nullptr;
    EXPECT_HR(res.get(hBuf, &live), S_OK, "pending-get-live");

    // Release the gate from the CPU and drain with a bounded wait.
    gate.release();
    EventHandle event;
    event.value = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (event.value == nullptr)
        Fatal("pend-event", E_FAIL);
    CheckHR(WaitForValue(doneFence.Get(), 101, event.value, 10000), "pend-drain");
    CheckHR(device->GetDeviceRemovedReason(), "pend-device-ok");

    // Post-fence reuse: the retired slot comes back after the drain.
    CheckHR(res.collect(101), "pend-collect");
    CheckHR(arena.begin(101), "pend-rewind");
    CheckHR(res.buffer(scratchList.Get(), scratchArena, pattern.data(), 16,
        D3D12_RESOURCE_STATE_COPY_SOURCE, reuseCheck), "pend-reuse");
    ++g_uploads;
    // Unsubmitted list: close and discard it before clearIdle()/arena
    // resets below release the resources it references.
    CloseAndResetList(scratchList.Get(), scratchAlloc.Get());

    // Read back the survivors on a fresh list and verify bytes.
    ComPtr<ID3D12CommandAllocator> allocRb;
    CheckHR(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocRb)),
        "pend-allocator-rb");
    ComPtr<ID3D12GraphicsCommandList> listRb;
    CheckHR(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocRb.Get(), nullptr,
        IID_PPV_ARGS(&listRb)), "pend-list-rb");
    CheckHR(res.transition(listRb.Get(), hTex, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        D3D12_RESOURCE_STATE_COPY_SOURCE), "pend-tex-to-copy");
    // Buffers decay to COMMON after submission: promote back for the copy.
    CheckHR(res.transition(listRb.Get(), hBuf, D3D12_RESOURCE_STATE_COMMON,
        D3D12_RESOURCE_STATE_COPY_SOURCE), "pend-buf-to-copy");

    ID3D12Resource* bufRes = nullptr;
    CheckHR(res.get(hBuf, &bufRes), "pend-get-buf");
    D3D12_RESOURCE_DESC bufDesc = bufRes->GetDesc();
    D3D12_HEAP_PROPERTIES rbHeap{};
    rbHeap.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC rbDesc{};
    rbDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rbDesc.Width = bufDesc.Width;
    rbDesc.Height = 1;
    rbDesc.DepthOrArraySize = 1;
    rbDesc.MipLevels = 1;
    rbDesc.SampleDesc.Count = 1;
    rbDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> rbBuf;
    CheckHR(device->CreateCommittedResource(&rbHeap, D3D12_HEAP_FLAG_NONE, &rbDesc,
        D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&rbBuf)), "pend-rb-buf");
    listRb->CopyBufferRegion(rbBuf.Get(), 0, bufRes, 0, 256);

    CheckHR(listRb->Close(), "pend-rb-close");
    ID3D12CommandList* rbLists[1] = { listRb.Get() };
    queue->ExecuteCommandLists(1, rbLists);
    CheckHR(queue->Signal(doneFence.Get(), 102), "pend-signal-2");
    CheckHR(WaitForValue(doneFence.Get(), 102, event.value, 10000), "pend-drain-2");

    void* mapped = nullptr;
    const D3D12_RANGE readAll{ 0, 256 };
    CheckHR(rbBuf->Map(0, &readAll, &mapped), "pend-map");
    const bool match = std::memcmp(mapped, pattern.data(), pattern.size()) == 0;
    const D3D12_RANGE noWrite{ 0, 0 };
    rbBuf->Unmap(0, &noWrite);
    EXPECT(match, "readback-bytes");
    if (match)
        ++g_verified;

    // All recording lists are closed (executed ones drained); release now.
    CheckHR(res.clearIdle(), "pend-clear-idle");
    scratchArena.reset();
    arena.reset();
    res.reset();
}

int Run(bool warp)
{
    ComPtr<ID3D12Debug> debug;
    CheckHR(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)), "debug-layer");
    debug->EnableDebugLayer();

    ComPtr<IDXGIFactory4> factory;
    CheckHR(CreateDXGIFactory2(DXGI_CREATE_FACTORY_DEBUG, IID_PPV_ARGS(&factory)), "factory");

    ComPtr<IDXGIAdapter1> adapter;
    if (warp)
    {
        CheckHR(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)), "warp-adapter");
    }
    else
    {
        for (UINT i = 0; ; ++i)
        {
            ComPtr<IDXGIAdapter1> candidate;
            if (factory->EnumAdapters1(i, &candidate) == DXGI_ERROR_NOT_FOUND)
                break;
            DXGI_ADAPTER_DESC1 desc{};
            if (FAILED(candidate->GetDesc1(&desc)))
                continue;
            if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0)
                continue;
            if (FAILED(D3D12CreateDevice(candidate.Get(), D3D_FEATURE_LEVEL_11_0,
                __uuidof(ID3D12Device), nullptr)))
                continue;
            adapter = candidate;
            break;
        }
        if (adapter.Get() == nullptr)
            Fatal("no-hardware-adapter", E_FAIL);
    }
    DXGI_ADAPTER_DESC1 desc{};
    CheckHR(adapter->GetDesc1(&desc), "adapter-desc");
    std::printf("ADAPTER name=%s hardware=%d\n", NarrowName(desc.Description).c_str(), warp ? 0 : 1);

    ComPtr<ID3D12Device> device;
    CheckHR(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)), "device");
    ComPtr<ID3D12InfoQueue> info;
    CheckHR(device.As(&info), "info-queue");
    // No suppression: the default retrieval filter is untouched, so every
    // debug message is stored; DrainInfo fails on warnings/errors or loss.
    // Stored messages are deliberately not cleared here, so startup issues
    // raised before this point are not missed.
    CheckHR(info->SetMessageCountLimit(4096), "info-message-limit");

    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ComPtr<ID3D12CommandQueue> queue;
    CheckHR(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue)), "queue");

    TestArena(device.Get());
    TestResourcesValidation(device.Get());
    TestPending(device.Get(), queue.Get());

    // Final device health check after all tests, before draining info.
    CheckHR(device->GetDeviceRemovedReason(), "device-ok-after-tests");

    const InfoStats stats = DrainInfo(info.Get(), true);
    EXPECT(!stats.lost, "info-no-lost-messages");
    EXPECT(stats.errors == 0, "info-no-errors");
    EXPECT(stats.warnings == 0, "info-no-warnings");

    std::printf("RESULT checks=%d fails=%d\n", g_checks, g_fails);
    std::printf("COUNTS uploads=%d verified=%d tables=%d epochs=%d\n", g_uploads, g_verified, g_tables,
        g_epochs);
    return g_fails == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char** argv)
{
    try
    {
        bool warp = false;
        bool picked = false;
        for (int i = 1; i < argc; ++i)
        {
            if (std::strcmp(argv[i], "--warp") == 0 || std::strcmp(argv[i], "--hardware") == 0)
            {
                if (picked)
                    throw std::runtime_error("choose one adapter mode");
                picked = true;
                warp = std::strcmp(argv[i], "--warp") == 0;
            }
            else
                throw std::runtime_error("usage: resource_test [--warp|--hardware]");
        }
        return Run(warp);
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
