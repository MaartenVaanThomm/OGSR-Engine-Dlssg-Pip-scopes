#pragma once
#include "../../Include/r5_diag_gate.h"
#include <cstdlib>

// r5_native_probe.h — per-frame native memory exercise (N1 milestone 2).
//
// Standalone header-only unit. No PCH, no engine includes — only the
// Windows SDK, WRL and the C++ standard library. C++20, NOMINMAX,
// namespace r5::native. Single render thread; record-only here (no waits,
// no per-frame Map/Unmap) and no exceptions escape.
//
// One Probe rides the hybrid NativeFrames ring: one FrameArena per native
// slot (16 MiB upload + 256 shader-visible descriptors each) plus one
// device-level Resources registry (256 entries). The caller drives it
// from the actual hybrid frame: beginFrame() on the slot's open list
// after the slot wait, commit() with the real submission fence, and
// drain() once the queue is idle. Arenas rewind on slot reuse; registry
// entries live whole epochs (upload once, use every frame).
//
// Each epoch uploads three deterministic resources through the acquiring
// slot's arena — a 256-byte buffer, a 128-byte buffer and a 13x7 RGBA8
// texture (odd width, so padded destination rows are exercised) — then
// every frame transitions and copies all three into the slot's persistently
// mapped readback and carves one fresh frame-local SRV. Buffers end each
// frame in COMMON (the registry decays them there after execution);
// the texture is explicitly moved to/from PIXEL_SHADER_RESOURCE. Readback
// memory is compared only at normal slot reuse or drain, once per
// retirement. Any identity mismatch, content mismatch or exhaustion fails
// visibly with a sticky HRESULT: later frames fail closed instead of
// silently running without the exercise.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstring>

#include "r5_native_arena.h"
#include "r5_native_frames.h"
#include "r5_native_resources.h"

#include "r5_native_fail.h"

namespace r5::native
{

class Probe
{
public:
    // One upload arena and one readback buffer per native ring slot.
    // 16 MiB: stock replay peaks at 7,373,056 bytes pre-local, plus
    // 418*6144 palette bytes plus trees in one measured local view;
    // main and pip share the slot, so the 8 MiB arena no longer fit.
    // Descriptors (256), fence and counter semantics are unchanged.
    static constexpr UINT64 kArenaBytes = 32ull * 1024ull * 1024ull;

    // Test override (KiB) of the first arena page, to force growth.
    static UINT64 arenaBytes()
    {
        char value[32]{};
        const DWORD n = r5_diag_gate::envA("OGSR_R5_ARENA_KB", value, sizeof value);
        const UINT64 kib = n > 0 && n < sizeof value ? std::strtoull(value, nullptr, 10) : 0;
        return kib >= 64 ? kib * 1024ull : kArenaBytes;
    }
    static constexpr UINT kArenaDescriptors = 256;
    static constexpr UINT kRegistryCapacity = 256;

    // Deterministic epoch contents.
    static constexpr UINT kVbBytes = 256;
    static constexpr UINT kIbBytes = 128;
    static constexpr UINT kTexWidth = 13; // odd: destination rows pad
    static constexpr UINT kTexHeight = 7;
    static constexpr UINT kTexPixelBytes = 4;
    static constexpr UINT kTexBytes = kTexWidth * kTexHeight * kTexPixelBytes;

    Probe() = default;
    Probe(const Probe&) = delete;
    Probe& operator=(const Probe&) = delete;

    // Builds every arena, readback map and the registry. Fails closed and
    // zeroes the cumulative counters; a partial build releases itself.
    HRESULT init(ID3D12Device* device)
    {
        reset();
        uploads_ = verified_ = tables_ = epochs_ = 0;
        if (device == nullptr)
            return E_INVALIDARG;

        D3D12_RESOURCE_DESC texDesc{};
        texDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        texDesc.Width = kTexWidth;
        texDesc.Height = kTexHeight;
        texDesc.DepthOrArraySize = 1;
        texDesc.MipLevels = 1;
        texDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        texDesc.SampleDesc.Count = 1;
        texDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
        UINT rowCount = 0;
        UINT64 rowPitch = 0;
        UINT64 totalBytes = 0;
        device->GetCopyableFootprints(&texDesc, 0, 1, 0, &layout, &rowCount, &rowPitch, &totalBytes);
        // The padded destination pitch is Footprint.RowPitch (256-aligned);
        // the out-param row pitch is the unpadded source row and must not
        // be used for readback indexing. The texture is fixed height, so a
        // short layout is a failure, not a smaller verify.
        if (rowCount != kTexHeight || totalBytes == 0 || rowPitch < kTexWidth * kTexPixelBytes ||
            layout.Footprint.RowPitch < kTexWidth * kTexPixelBytes)
        {
            reset();
            return R5_UNEXPECTED;
        }
        texFoot_ = layout.Footprint;
        texRows_ = rowCount;
        texRowPitch_ = layout.Footprint.RowPitch;

        for (unsigned i = 0; i < kNativeFrameSlots; ++i)
        {
            Slot& s = slots_[i];
            HRESULT hr = s.arena.init(device, arenaBytes(), kArenaDescriptors);
            if (FAILED(hr))
            {
                reset();
                return hr;
            }
            hr = createBuffer(device, kTexBase + totalBytes, &s.readback);
            if (FAILED(hr))
            {
                reset();
                return hr;
            }
            const D3D12_RANGE read{ 0, static_cast<SIZE_T>(kTexBase + totalBytes) };
            void* cpu = nullptr;
            hr = s.readback->Map(0, &read, &cpu);
            if (FAILED(hr))
            {
                reset();
                return hr;
            }
            s.readCpu = cpu;
        }

        HRESULT hr = resources_.init(device, kRegistryCapacity);
        if (FAILED(hr))
        {
            reset();
            return hr;
        }

        fillExpected();
        device_ = device;
        initialized_ = true;
        return S_OK;
    }

    // Releases everything (valid after idle); counters survive for shutdown
    // evidence, init() zeroes them. Idempotent.
    void reset() noexcept
    {
        for (unsigned i = 0; i < kNativeFrameSlots; ++i)
        {
            Slot& s = slots_[i];
            if (s.readCpu != nullptr)
            {
                if (s.readback)
                {
                    const D3D12_RANGE wrote{ 0, 0 }; // CPU never writes
                    s.readback->Unmap(0, &wrote);
                }
                s.readCpu = nullptr;
            }
            s.readback.Reset();
            s.arena.reset();
            pending_[i] = false;
        }
        resources_.reset();
        device_.Reset();
        vb_ = Handle{};
        ib_ = Handle{};
        tex_ = Handle{};
        tableLive_ = false;
        epochLive_ = false;
        freshEpoch_ = false;
        current_ = kNativeFrameSlots;
        completed_ = 0;
        initialized_ = false;
        brokenHr_ = S_OK;
    }

    bool initialized() const { return initialized_; }
    bool healthy() const { return initialized_ && SUCCEEDED(brokenHr_); }
    // Borrowed registry for the next milestone; null unless initialized.
    // Non-const: the backend owns it and N2 records through it.
    Resources* registry() { return initialized_ ? &resources_ : nullptr; }
    const Resources* registry() const { return initialized_ ? &resources_ : nullptr; }

    // Borrowed SRV table carved by the latest exerciseFrame (the M2
    // epoch texture's t0 view, valid until the next beginFrame, drain or
    // reset). Lets the N1m3 pipe sample through t0 without carving a
    // duplicate per-slot SRV. Empty (null heap) when no frame is open.
    Table frameTable() const { return tableLive_ ? table_ : Table{}; }

    // Borrowed slot arena for per-frame uploads (b0 constants). Null
    // unless initialized or for an out-of-range slot.
    FrameArena* arenaFor(unsigned slot)
    {
        return (initialized_ && slot < kNativeFrameSlots) ? &slots_[slot].arena : nullptr;
    }

    unsigned long long uploads() const { return uploads_; }
    unsigned long long verified() const { return verified_; }
    unsigned long long tables() const { return tables_; }
    unsigned long long epochs() const { return epochs_; }

    void poison(HRESULT hr)
    {
        if (SUCCEEDED(brokenHr_) && FAILED(hr))
            brokenHr_ = hr;
    }

    // Records this frame's exercise onto the slot's open native list:
    // collects retired registry entries, rewinds the slot arena, uploads
    // the epoch once, then transitions/copies all three resources into
    // the slot readback and carves one fresh SRV. `completed` is the
    // verified retired fence (the slot wait already happened in the ring).
    // A reused slot verifies its retired readback first, exactly once.
    HRESULT beginFrame(ID3D12GraphicsCommandList* list, unsigned slot, UINT64 completed)
    {
        if (!open(list, slot))
            return openHr(list, slot);
        if (current_ < kNativeFrameSlots)
            return R5_UNEXPECTED; // previous frame never committed nor abandoned
        tableLive_ = false;
        completed_ = completed;
        if (pending_[slot])
        {
            if (const HRESULT hr = verifySlot(slot); FAILED(hr))
            {
                poison(hr);
                return hr;
            }
            ++verified_;
            pending_[slot] = false;
        }
        HRESULT hr = resources_.collect(completed);
        if (FAILED(hr))
        {
            poison(hr);
            return hr;
        }
        hr = slots_[slot].arena.begin(completed);
        if (FAILED(hr))
        {
            poison(hr);
            return hr;
        }
        if (!epochLive_)
        {
            hr = uploadEpoch(list, slot);
            if (FAILED(hr))
            {
                poison(hr);
                return hr;
            }
            freshEpoch_ = true;
        }
        hr = exerciseFrame(list, slot);
        if (FAILED(hr))
        {
            poison(hr);
            return hr;
        }
        current_ = slot;
        return S_OK;
    }

    // After ExecuteCommandLists: buffers decay to COMMON on the host side
    // to match the implicit device decay; textures keep their state.
    void executed() { resources_.submitted(); }

    // Seals the frame's arena with the real submission fence and counts
    // the committed frame. Call once per successful submit.
    HRESULT commit(UINT64 signalled)
    {
        if (!initialized_ || FAILED(brokenHr_))
            return FAILED(brokenHr_) ? brokenHr_ : R5_UNEXPECTED;
        if (current_ >= kNativeFrameSlots)
            return R5_UNEXPECTED;
        if (signalled == 0 || signalled == UINT64_MAX)
        {
            poison(E_INVALIDARG);
            return E_INVALIDARG;
        }
        const HRESULT hr = slots_[current_].arena.seal(signalled);
        if (FAILED(hr))
        {
            poison(hr);
            return hr;
        }
        ++tables_;
        pending_[current_] = true;
        if (freshEpoch_)
        {
            uploads_ += 3;
            ++epochs_;
            freshEpoch_ = false;
        }
        current_ = kNativeFrameSlots;
        return S_OK;
    }

    // Rolls back a frame whose lists never executed. Any abandoned frame
    // leaves its slot arena begun but never sealed, and FrameArena has no
    // abort helper, so the next begin on that slot would fail: poison
    // unconditionally instead of silently continuing on an open arena.
    // Unsent epoch uploads need no retiring; drain and teardown release
    // them safely.
    void abandon()
    {
        if (!initialized_ || current_ >= kNativeFrameSlots)
            return;
        current_ = kNativeFrameSlots;
        freshEpoch_ = false;
        tableLive_ = false;
        epochLive_ = false;
        vb_ = Handle{};
        ib_ = Handle{};
        tex_ = Handle{};
        poison(E_ABORT);
    }

    // Verifies every pending slot while the queue is known idle, then
    // collects and clears the registry (the epoch ends here). Keeps
    // verifying after a failure but returns the first HRESULT.
    HRESULT drain(UINT64 completed)
    {
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (!initialized_)
            return S_OK;
        HRESULT first = S_OK;
        for (unsigned i = 0; i < kNativeFrameSlots; ++i)
        {
            if (!pending_[i])
                continue;
            const HRESULT hr = verifySlot(i);
            if (FAILED(hr))
            {
                poison(hr);
                if (SUCCEEDED(first))
                    first = hr;
                continue;
            }
            ++verified_;
            pending_[i] = false;
        }
        HRESULT hr = resources_.collect(completed);
        if (FAILED(hr) && SUCCEEDED(first))
            first = hr;
        hr = resources_.clearIdle();
        if (FAILED(hr) && SUCCEEDED(first))
            first = hr;
        if (FAILED(first))
            poison(first);
        tableLive_ = false;
        epochLive_ = false;
        freshEpoch_ = false;
        vb_ = Handle{};
        ib_ = Handle{};
        tex_ = Handle{};
        return first;
    }

private:
    struct Slot
    {
        FrameArena arena;
        Microsoft::WRL::ComPtr<ID3D12Resource> readback; // READBACK, persistently mapped
        void* readCpu = nullptr; // persistent readback map, read only after retirement
    };

    static constexpr UINT64 kVbOff = 0;
    static constexpr UINT64 kIbOff = kVbBytes;
    static constexpr UINT64 kTexBase = 512; // 512-aligned texture copy destination

    static HRESULT createBuffer(ID3D12Device* device, UINT64 size, ID3D12Resource** out)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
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
            &heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(out));
    }

    bool open(ID3D12GraphicsCommandList* list, unsigned slot) const
    {
        return initialized_ && SUCCEEDED(brokenHr_) && list != nullptr && slot < kNativeFrameSlots;
    }

    HRESULT openHr(ID3D12GraphicsCommandList*, unsigned) const
    {
        if (!initialized_)
            return R5_UNEXPECTED;
        if (FAILED(brokenHr_))
            return brokenHr_;
        return E_INVALIDARG;
    }

    // Uploads the epoch's three resources through the acquiring slot's
    // arena. A partial epoch never executes (the caller abandons), so what
    // was published is simply left for drain/teardown to release.
    HRESULT uploadEpoch(ID3D12GraphicsCommandList* list, unsigned slot)
    {
        FrameArena& arena = slots_[slot].arena;
        Handle vb{};
        Handle ib{};
        Handle tex{};
        HRESULT hr = resources_.buffer(list, arena, vbExpect_, kVbBytes, D3D12_RESOURCE_STATE_COMMON, vb);
        if (FAILED(hr))
            return hr;
        hr = resources_.buffer(list, arena, ibExpect_, kIbBytes, D3D12_RESOURCE_STATE_COMMON, ib);
        if (FAILED(hr))
            return hr;
        hr = resources_.rgba8(list, arena, texExpect_, kTexWidth, kTexHeight,
            kTexWidth * kTexPixelBytes, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, tex);
        if (FAILED(hr))
            return hr;
        vb_ = vb;
        ib_ = ib;
        tex_ = tex;
        epochLive_ = true;
        return S_OK;
    }

    // Uses every epoch resource on this frame: buffers travel through
    // their use states to COPY_SOURCE and back to COMMON, the texture
    // moves explicitly to/from PIXEL_SHADER_RESOURCE, all three are
    // copied into the slot readback, and one fresh SRV is carved.
    HRESULT exerciseFrame(ID3D12GraphicsCommandList* list, unsigned slot)
    {
        ID3D12Resource* vbRes = nullptr;
        ID3D12Resource* ibRes = nullptr;
        ID3D12Resource* texRes = nullptr;
        HRESULT hr = resources_.get(vb_, &vbRes);
        if (FAILED(hr))
            return hr;
        hr = resources_.get(ib_, &ibRes);
        if (FAILED(hr))
            return hr;
        hr = resources_.get(tex_, &texRes);
        if (FAILED(hr))
            return hr;
        Slot& s = slots_[slot];

        hr = resources_.transition(list, vb_,
            D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
        if (FAILED(hr))
            return hr;
        hr = resources_.transition(list, vb_,
            D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, D3D12_RESOURCE_STATE_COPY_SOURCE);
        if (FAILED(hr))
            return hr;
        list->CopyBufferRegion(s.readback.Get(), kVbOff, vbRes, 0, kVbBytes);
        hr = resources_.transition(list, vb_,
            D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
        if (FAILED(hr))
            return hr;

        hr = resources_.transition(list, ib_,
            D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_INDEX_BUFFER);
        if (FAILED(hr))
            return hr;
        hr = resources_.transition(list, ib_,
            D3D12_RESOURCE_STATE_INDEX_BUFFER, D3D12_RESOURCE_STATE_COPY_SOURCE);
        if (FAILED(hr))
            return hr;
        list->CopyBufferRegion(s.readback.Get(), kIbOff, ibRes, 0, kIbBytes);
        hr = resources_.transition(list, ib_,
            D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
        if (FAILED(hr))
            return hr;

        hr = resources_.transition(list, tex_,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE);
        if (FAILED(hr))
            return hr;
        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.pResource = s.readback.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Offset = kTexBase;
        dst.PlacedFootprint.Footprint = texFoot_;
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = texRes;
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        hr = resources_.transition(list, tex_,
            D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        if (FAILED(hr))
            return hr;

        Table table{};
        hr = s.arena.table(1, table);
        if (FAILED(hr))
            return hr;
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        device_->CreateShaderResourceView(texRes, &srv, table.cpu);
        table_ = table;
        tableLive_ = true;
        return S_OK;
    }

    // Compares the slot's retired readback against the known epoch data:
    // both buffers fully, the texture's active bytes per row (destination
    // rows pad to 256, source rows are width*4). Call only after the
    // slot's fence retired. Never waits, never maps.
    HRESULT verifySlot(unsigned slot)
    {
        const Slot& s = slots_[slot];
        if (s.readCpu == nullptr)
            return R5_UNEXPECTED;
        const BYTE* base = static_cast<const BYTE*>(s.readCpu);
        if (std::memcmp(base + kVbOff, vbExpect_, kVbBytes) != 0)
            return E_FAIL;
        if (std::memcmp(base + kIbOff, ibExpect_, kIbBytes) != 0)
            return E_FAIL;
        for (UINT r = 0; r < texRows_; ++r)
        {
            const BYTE* got = base + kTexBase + static_cast<size_t>(r) * static_cast<size_t>(texRowPitch_);
            const BYTE* want = texExpect_ + static_cast<size_t>(r) * kTexWidth * kTexPixelBytes;
            if (std::memcmp(got, want, kTexWidth * kTexPixelBytes) != 0)
                return E_FAIL;
        }
        return S_OK;
    }

    void fillExpected()
    {
        for (UINT i = 0; i < kVbBytes; ++i)
            vbExpect_[i] = static_cast<BYTE>((i * 31u + 7u) & 0xFFu);
        for (UINT i = 0; i < kIbBytes; ++i)
            ibExpect_[i] = static_cast<BYTE>((i * 17u + 3u) & 0xFFu);
        for (UINT y = 0; y < kTexHeight; ++y)
        {
            for (UINT x = 0; x < kTexWidth; ++x)
            {
                BYTE* px = texExpect_ + (static_cast<size_t>(y) * kTexWidth + x) * kTexPixelBytes;
                px[0] = static_cast<BYTE>((x * 16u) & 0xFFu);
                px[1] = static_cast<BYTE>((y * 32u) & 0xFFu);
                px[2] = static_cast<BYTE>(((x + y) * 8u) & 0xFFu);
                px[3] = 255;
            }
        }
    }

    Slot slots_[kNativeFrameSlots];
    bool pending_[kNativeFrameSlots]{};
    Table table_{};
    bool tableLive_ = false;
    Resources resources_;
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    D3D12_SUBRESOURCE_FOOTPRINT texFoot_{};
    UINT texRows_ = 0;
    UINT64 texRowPitch_ = 0;
    BYTE vbExpect_[kVbBytes]{};
    BYTE ibExpect_[kIbBytes]{};
    BYTE texExpect_[kTexBytes]{};
    Handle vb_{};
    Handle ib_{};
    Handle tex_{};
    bool epochLive_ = false;
    bool freshEpoch_ = false;
    unsigned current_ = kNativeFrameSlots;
    UINT64 completed_ = 0;
    bool initialized_ = false;
    HRESULT brokenHr_ = S_OK;
    unsigned long long uploads_ = 0;
    unsigned long long verified_ = 0;
    unsigned long long tables_ = 0;
    unsigned long long epochs_ = 0;
};

} // namespace r5::native
