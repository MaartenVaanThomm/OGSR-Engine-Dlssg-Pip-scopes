#pragma once

// r5_native_frames.h — independent 3-slot native D3D12 frame ring (N1).
//
// Standalone: Windows SDK + WRL + C++ standard headers only, no engine
// includes, no PCH. Header-only; included by r5_device.cpp alone, never by
// shared engine interfaces (those stay free of native D3D12 types).
//
// Hybrid ownership: the native side owns the D3D12 device, DIRECT queue
// and fence first; the R4 world, loading, UI and compose then attach as
// 11On12 legacy services on top (see createNativeHybrid). Native frames own
// only their per-slot allocators, lists and proof buffers; they share the
// single existing DIRECT queue and the one monotonic fence timeline with
// compose (r5_device.cpp issues one signal per present covering every
// submitted list).
//
// Proof of real native submission: each slot owns one 8-byte UPLOAD buffer
// and one 8-byte READBACK buffer, both persistently mapped at init (upload
// with an empty read range; the CPU only writes it). Every submit writes a
// unique serial through the upload map and records one GPU CopyBufferRegion
// upload->readback. The readback map is read and compared ONLY after the
// slot's fence retires — at normal ring reuse or drain — never with a
// per-frame wait or a per-frame map/unmap. Each serial counts once.
//
// N1m2 reuse: begin() leaves the slot's list OPEN with the proof already
// recorded, so further commands may be recorded on it before the caller
// closes and executes. fenceFor()/serialFor()/listFor() identify the
// slot, its fence value and its serial for that work.
//
// Render-thread only, no locks. Any failure poisons the ring with a sticky
// HRESULT: later submits and drains fail closed with it instead of silently
// reverting to compatibility-only work.

#include <windows.h>

#include <d3d12.h>

#include <wrl/client.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "r5_native_fail.h"
#include "../../Include/r5_timing.h"

namespace r5
{

// Independent native frame slots. At most three submits are in flight: the
// ring reuses the oldest slot, waiting only when that slot is still busy.
inline constexpr unsigned kNativeFrameSlots = 3;

// Private fault build: every successful signal on the frame fence is noted, so
// a value signalled twice shows in the teardown evidence. Nothing otherwise.
#if defined(OGSR_PRIVATE_FAULT)
struct FenceAudit
{
    unsigned long long last = 0, signals = 0, reuse = 0;
};
inline FenceAudit& fenceAudit()
{
    static FenceAudit audit;
    return audit;
}
#endif
inline void noteSignal([[maybe_unused]] unsigned long long value) noexcept
{
#if defined(OGSR_PRIVATE_FAULT)
    FenceAudit& audit = fenceAudit();
    ++audit.signals;
    if (value <= audit.last)
        ++audit.reuse;
    else
        audit.last = value;
#endif
}

// Blocks until fence >= value (S_OK when already complete). The ONLY
// blocking wait primitive; present() calls it solely for allocator reuse,
// the ring solely for protected slot reuse. Removal and timeout fail
// closed; the caller poisons or aborts on failure.
inline HRESULT WaitForValue(ID3D12Fence* fence, unsigned long long value, HANDLE event)
{
    const auto first = fence->GetCompletedValue();
    if (first == UINT64_MAX) return DXGI_ERROR_DEVICE_REMOVED;
    if (first >= value)
        return S_OK;
    r5_timing::Span span("gpu_wait", nullptr, r5_timing::Kind::Phase);
    const HRESULT hr = fence->SetEventOnCompletion(value, event);
    if (FAILED(hr))
        return hr;
    // The shared auto-reset event may still be armed for an older value whose
    // wait timed out, so a wake-up alone is not completion.
    const ULONGLONG deadline = GetTickCount64() + 30000;
    for (;;)
    {
        const ULONGLONG now = GetTickCount64();
        const DWORD status = WaitForSingleObject(event, now < deadline ? static_cast<DWORD>(deadline - now) : 0);
        const auto completed = fence->GetCompletedValue();
        if (completed == UINT64_MAX) return DXGI_ERROR_DEVICE_REMOVED;
        if (completed >= value) return S_OK;
        if (status != WAIT_OBJECT_0 || GetTickCount64() >= deadline) return DXGI_ERROR_DEVICE_HUNG;
    }
}

class NativeFrames
{
public:
    NativeFrames() = default;
    NativeFrames(const NativeFrames&) = delete;
    NativeFrames& operator=(const NativeFrames&) = delete;

    // Builds every slot (allocator, closed list, upload + readback buffers,
    // both persistently mapped). Fails closed: partial state is released
    // and the ring stays not-ready. Resets the cumulative verified count.
    HRESULT init(ID3D12Device* device)
    {
        release();
        verifiedTotal_ = 0;
        submitNext_ = 1;
        if (!device)
            return E_POINTER;
        for (unsigned i = 0; i < kNativeFrameSlots; ++i)
        {
            Slot& s = slots_[i];
            HRESULT hr = device->CreateCommandAllocator(
                D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&s.allocator));
            if (FAILED(hr))
            {
                release();
                return hr;
            }
            hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
                s.allocator.Get(), nullptr, IID_PPV_ARGS(&s.list));
            if (FAILED(hr))
            {
                release();
                return hr;
            }
            hr = s.list->Close();
            if (FAILED(hr))
            {
                release();
                return hr;
            }
            hr = createBuffer(device, sizeof(unsigned long long),
                D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, &s.upload);
            if (FAILED(hr))
            {
                release();
                return hr;
            }
            hr = createBuffer(device, sizeof(unsigned long long),
                D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, &s.readback);
            if (FAILED(hr))
            {
                release();
                return hr;
            }
            // Upload is CPU-write-only: empty read range. Readback is mapped
            // once with the range the CPU will read; it is only *read*
            // after the slot's fence retires (begin reuse or drain).
            const D3D12_RANGE empty{ 0, 0 };
            void* cpu = nullptr;
            hr = s.upload->Map(0, &empty, &cpu);
            if (FAILED(hr))
            {
                release();
                return hr;
            }
            s.cpu = cpu;
            const D3D12_RANGE read{ 0, sizeof(unsigned long long) };
            void* readCpu = nullptr;
            hr = s.readback->Map(0, &read, &readCpu);
            if (FAILED(hr))
            {
                release();
                return hr;
            }
            s.readCpu = readCpu;
        }
        ready_ = true;
        return S_OK;
    }

    // Frees every GPU object (unmaps first). Idempotent; safe on partial
    // state. The cumulative verified count deliberately survives so it
    // stays readable after teardown; init() starts it fresh.
    void release()
    {
        for (unsigned i = 0; i < kNativeFrameSlots; ++i)
        {
            Slot& s = slots_[i];
            if (s.cpu)
            {
                if (s.upload)
                {
                    const D3D12_RANGE wrote{ 0, sizeof(unsigned long long) };
                    s.upload->Unmap(0, &wrote);
                }
                s.cpu = nullptr;
            }
            if (s.readCpu)
            {
                if (s.readback)
                {
                    const D3D12_RANGE wrote{ 0, 0 }; // CPU never writes readback
                    s.readback->Unmap(0, &wrote);
                }
                s.readCpu = nullptr;
            }
            s.readback.Reset();
            s.upload.Reset();
            s.list.Reset();
            s.allocator.Reset();
            s.fence = 0;
            s.serial = 0;
        }
        ready_ = false;
        brokenHr_ = S_OK;
    }

    // Acquires the next slot (indexed by submission serial): waits only when
    // that slot is still busy, verifies its retired serial exactly once,
    // resets the allocator + list, writes the new serial through the
    // persistent upload map and records the proof copy. The list stays OPEN
    // for further (N1m2) recording. No allocation, no map/unmap, no wait
    // when the slot already retired. A poisoned ring fails with the sticky
    // HRESULT: it never silently skips the native submit.
    HRESULT begin(ID3D12Fence* fence, HANDLE event, ID3D12GraphicsCommandList** openList,
        unsigned* slotOut, unsigned long long* serialOut)
    {
        if (openList)
            *openList = nullptr;
        if (slotOut)
            *slotOut = 0;
        if (serialOut)
            *serialOut = 0;
        if (!openList || !slotOut || !serialOut)
            return E_POINTER;
        if (!ready_)
            return R5_UNEXPECTED;
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (!fence || !event)
            return E_INVALIDARG;
        const unsigned long long serial = submitNext_;
        const unsigned slot = static_cast<unsigned>((serial - 1) % kNativeFrameSlots);
        Slot& s = slots_[slot];
        if (s.fence != 0)
        {
            const HRESULT hr = WaitForValue(fence, s.fence, event);
            if (FAILED(hr))
            {
                poison(hr);
                return hr;
            }
            // Retired: read the persistent readback map (no map/unmap) and
            // count this serial exactly once.
            if (const HRESULT vhr = verifySlot(slot); FAILED(vhr))
            {
                poison(vhr);
                return vhr;
            }
            ++verifiedTotal_;
            s.fence = 0;
            s.serial = 0;
        }
        HRESULT hr = s.allocator->Reset();
        if (FAILED(hr))
        {
            poison(hr);
            return hr;
        }
        hr = s.list->Reset(s.allocator.Get(), nullptr);
        if (FAILED(hr))
        {
            poison(hr);
            return hr;
        }
        std::memcpy(s.cpu, &serial, sizeof serial);
        // Proof of native execution: the GPU copies this serial into the
        // per-slot readback buffer.
        s.list->CopyBufferRegion(
            s.readback.Get(), 0, s.upload.Get(), 0, sizeof(unsigned long long));
        *openList = s.list.Get();
        *slotOut = slot;
        *serialOut = serial;
        return S_OK;
    }

    // Abandons a slot acquired by begin() after a pre-submit failure
    // elsewhere (the submission never executes, so nothing retires). Closes
    // the list without executing and clears the unpublished serial; a Close
    // failure poisons the ring. Never signals, never counts.
    void abandon(unsigned slot)
    {
        if (slot >= kNativeFrameSlots || !ready_)
            return;
        Slot& s = slots_[slot];
        const HRESULT hr = s.list->Close();
        if (FAILED(hr))
            poison(hr);
        s.serial = 0;
    }

    // Publishes a slot after its list executed and the shared timeline
    // signalled `signalled`. Call exactly once per successful submit; void
    // because the GPU work is already ordered by the caller's signal.
    void publish(unsigned slot, unsigned long long serial, unsigned long long signalled)
    {
        if (slot >= kNativeFrameSlots || !ready_)
            return;
        if (signalled == 0 || serial == 0)
        {
            poison(E_FAIL); // 0 is the "no work" sentinel: never publish it
            return;
        }
        Slot& s = slots_[slot];
        s.fence = signalled;
        s.serial = serial;
        submitNext_ = serial + 1;
        if (submitNext_ == 0)
            submitNext_ = 1; // past 2^64 submits: skip the empty sentinel
    }

    // Verifies every pending slot against its retired serial. The caller
    // guarantees the shared queue is idle. Keeps verifying after a failure
    // but returns the first HRESULT. Counts verified slots once and clears
    // them; failures poison the ring. The total survives (cumulative). A
    // poisoned ring stays failed even with nothing pending: drains never
    // report healthy on a broken ring.
    HRESULT drainVerify()
    {
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (!ready_)
            return S_OK; // nothing built: nothing pending
        HRESULT first = S_OK;
        for (unsigned i = 0; i < kNativeFrameSlots; ++i)
        {
            Slot& s = slots_[i];
            if (s.fence == 0)
                continue;
            const HRESULT hr = verifySlot(i);
            if (FAILED(hr))
            {
                poison(hr);
                if (SUCCEEDED(first))
                    first = hr;
                continue;
            }
            ++verifiedTotal_;
            s.fence = 0;
            s.serial = 0;
        }
        return first;
    }

    // Sticky failure for Execute-then-signal faults (work queued with no
    // fence to retire it): later submits and drains fail closed with it.
    void poison(HRESULT hr)
    {
        if (SUCCEEDED(brokenHr_) && FAILED(hr))
            brokenHr_ = hr;
    }

    // Usable for submits: built and not poisoned. Never used to skip native
    // work: begin()/drainVerify() enforce the sticky failure themselves.
    bool ready() const { return ready_ && SUCCEEDED(brokenHr_); }
    // Cumulative GPU-verified proof frames. Survives drain/resize/release.
    unsigned long long verified() const { return verifiedTotal_; }
    // N1m2 introspection: open list, shared-timeline fence, serial per slot.
    ID3D12GraphicsCommandList* listFor(unsigned slot) const
    {
        return slot < kNativeFrameSlots ? slots_[slot].list.Get() : nullptr;
    }
    unsigned long long fenceFor(unsigned slot) const
    {
        return slot < kNativeFrameSlots ? slots_[slot].fence : 0;
    }
    unsigned long long serialFor(unsigned slot) const
    {
        return slot < kNativeFrameSlots ? slots_[slot].serial : 0;
    }

private:
    struct Slot
    {
        Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator;
        Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list;
        Microsoft::WRL::ComPtr<ID3D12Resource> upload; // UPLOAD, persistently mapped
        Microsoft::WRL::ComPtr<ID3D12Resource> readback; // READBACK, persistently mapped
        void* cpu = nullptr; // persistent upload map, valid while upload lives
        void* readCpu = nullptr; // persistent readback map, read only after retirement
        unsigned long long fence = 0; // shared-timeline signal value, 0 = no pending work
        unsigned long long serial = 0; // proof serial copied this generation, 0 = none
    };

    static HRESULT createBuffer(ID3D12Device* device, unsigned long long size,
        D3D12_HEAP_TYPE heapType, D3D12_RESOURCE_STATES state, ID3D12Resource** out)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = heapType;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = size;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        return device->CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(out));
    }

    // Compares the slot's persistent readback map against its serial. Call
    // only after the slot's fence retires (ring reuse wait or queue-idle
    // drain). No Map/Unmap here: the only maps live in init(), the only
    // unmaps in release().
    HRESULT verifySlot(unsigned slot)
    {
        const Slot& s = slots_[slot];
        unsigned long long got = 0;
        std::memcpy(&got, s.readCpu, sizeof got);
        if (got != s.serial)
            return E_FAIL; // GPU copy never landed: fail closed
        return S_OK;
    }

    Slot slots_[kNativeFrameSlots];
    bool ready_ = false;
    HRESULT brokenHr_ = S_OK; // sticky poison: SUCCEEDED = healthy
    unsigned long long submitNext_ = 1; // next proof serial; 0 is never issued
    unsigned long long verifiedTotal_ = 0; // cumulative verified proofs
};

} // namespace r5
