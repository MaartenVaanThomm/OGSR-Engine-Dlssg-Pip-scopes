#pragma once

// r5_native_resources.h — device-level registry of persistent default-heap
// buffers and RGBA8 textures ("r5 native").
//
// Standalone header-only unit. No PCH, no engine includes — only the
// Windows SDK, WRL and the C++ standard library. C++20, NOMINMAX,
// namespace r5::native. Single render thread; no GPU work is performed
// here beyond recording copies and barriers onto the caller's list,
// and no exceptions escape.
//
// Ownership: the registry owns every default-heap resource it creates.
// get() lends a borrowed pointer (no AddRef) valid until retire(),
// collect(), clearIdle() or reset(). retire() invalidates the handle
// immediately but keeps the resource alive until collect() observes a
// fence at or past the handle's last-use fence. The caller supplies
// that fence (last use, or a conservative later value); collect()
// releases only entries whose fence is retired, never earlier.
// clearIdle() is for after a verified queue drain: it releases
// everything and invalidates all handles while preserving generations.
// submitted() is called after each ExecuteCommandLists and decays
// every buffer's tracked state to COMMON (implicit decay); textures
// keep their explicitly transitioned state.
//
// Failure model: invalid arguments (null pointers, zero sizes, short
// pitch, unsupported states, stale or retiring handles, bad fences)
// report E_INVALIDARG; use before init or re-init while live reports
// E_UNEXPECTED; exhaustion reports E_OUTOFMEMORY; collect(UINT64_MAX)
// reports DXGI_ERROR_DEVICE_REMOVED. Failed calls record nothing and
// never leave commands referencing destroyed resources: every fallible
// allocation completes before anything is recorded.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

#include "r5_native_arena.h"

#include "r5_native_fail.h"

namespace r5::native
{
// Generational identity. Zero generation is never issued and never valid.
struct Handle
{
    UINT index;
    UINT generation;
};

class Resources
{
public:
    Resources() = default;
    ~Resources() { reset(); }

    Resources(const Resources&) = delete;
    Resources& operator=(const Resources&) = delete;

    Resources(Resources&&) = delete;
    Resources& operator=(Resources&&) = delete;

    // Preallocates a fixed registry of `capacity` slots. Rejects re-init
    // while live; reset() first. Generations survive reset/clear and
    // capacity changes so an old handle can never become valid again:
    // backing storage never shrinks, only the active prefix is used.
    HRESULT init(ID3D12Device* device, UINT capacity)
    {
        if (initialized_)
            return R5_UNEXPECTED;
        if (device == nullptr || capacity == 0)
            return E_INVALIDARG;
        try
        {
            if (entries_.size() < capacity)
                entries_.resize(capacity);
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        for (UINT i = 0; i < capacity; ++i)
        {
            Entry& e = entries_[i];
            e.resource.Reset();
            e.state = D3D12_RESOURCE_STATE_COMMON;
            e.fence = 0;
            e.live = false;
            e.retiring = false;
            e.isTexture = false;
        }
        capacity_ = capacity;
        device_ = device;
        initialized_ = true;
        return S_OK;
    }

    // Uploads `src` (exactly `bytes`) through the frame arena into a new
    // persistent default-heap buffer, copies on `list`, then transitions
    // to `finalState` when it differs from COPY_DEST. The buffer is
    // created in COMMON: the runtime ignores a COPY_DEST initial state
    // for buffers (debug warning 1328) and effectively creates them in
    // COMMON, so the COMMON -> COPY_DEST transition is recorded
    // explicitly after all fallible work, before the copy.
    HRESULT buffer(ID3D12GraphicsCommandList* list, FrameArena& arena, const void* src, UINT64 bytes,
        D3D12_RESOURCE_STATES finalState, Handle& out)
    {
        if (!initialized_)
            return R5_UNEXPECTED;
        if (list == nullptr || src == nullptr)
            return E_INVALIDARG;
        if (bytes == 0 || !IsBufferState(finalState))
            return E_INVALIDARG;
        if (bytes > 2048ULL * 1024ULL * 1024ULL)
            return E_INVALIDARG;
        const UINT free = FindFree();
        if (free == UINT32_MAX)
            return E_OUTOFMEMORY;
        if (entries_[free].generation == UINT_MAX)
            return E_OUTOFMEMORY;

        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
        HRESULT hr = CreateBuffer(bytes, &resource);
        if (FAILED(hr))
            return hr;

        UploadSlice slice{};
        hr = arena.upload(bytes, 16, slice);
        if (FAILED(hr))
            return hr;
        memcpy(slice.cpu, src, static_cast<size_t>(bytes));
        TransitionBarrier(list, resource.Get(), D3D12_RESOURCE_STATE_COMMON,
            D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyBufferRegion(resource.Get(), 0, slice.resource, slice.offset, bytes);
        D3D12_RESOURCE_STATES tracked = D3D12_RESOURCE_STATE_COPY_DEST;
        if (finalState != D3D12_RESOURCE_STATE_COPY_DEST)
        {
            TransitionBarrier(list, resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST, finalState);
            tracked = finalState;
        }
        Publish(free, resource, tracked, false, out);
        return S_OK;
    }

    // Uploads tightly described RGBA8 pixels (`srcPitch` bytes per source
    // row, may exceed width*4) through the frame arena into a new
    // single-mip Texture2D, handling padded destination rows via
    // GetCopyableFootprints. Odd widths are fine.
    HRESULT rgba8(ID3D12GraphicsCommandList* list, FrameArena& arena, const void* src, UINT width,
        UINT height, UINT srcPitch, D3D12_RESOURCE_STATES finalState, Handle& out)
    {
        if (!initialized_)
            return R5_UNEXPECTED;
        if (list == nullptr || src == nullptr)
            return E_INVALIDARG;
        if (width == 0 || height == 0 || !IsTextureState(finalState))
            return E_INVALIDARG;
        if (width > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION || height > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION)
            return E_INVALIDARG;
        const UINT64 rowBytes = static_cast<UINT64>(width) * 4;
        if (static_cast<UINT64>(srcPitch) < rowBytes)
            return E_INVALIDARG;
        const UINT free = FindFree();
        if (free == UINT32_MAX)
            return E_OUTOFMEMORY;
        if (entries_[free].generation == UINT_MAX)
            return E_OUTOFMEMORY;

        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;

        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
        UINT numRows = 0;
        UINT64 rowPitch = 0;
        UINT64 totalBytes = 0;
        device_->GetCopyableFootprints(&desc, 0, 1, 0, &layout, &numRows, &rowPitch, &totalBytes);
        if (numRows != height || totalBytes == 0)
            return R5_UNEXPECTED;
        // Out-param rowPitch is the UNPADDED row size: it must equal width*4
        // exactly. The footprint's RowPitch is the PADDED destination pitch:
        // it must cover the row and stay 256 aligned.
        if (rowPitch != rowBytes)
            return R5_UNEXPECTED;
        if (layout.Footprint.Width != width || layout.Footprint.Height != height)
            return R5_UNEXPECTED;
        if (layout.Footprint.Format != DXGI_FORMAT_R8G8B8A8_UNORM)
            return R5_UNEXPECTED;
        const UINT64 paddedPitch = layout.Footprint.RowPitch;
        if (paddedPitch < rowBytes)
            return R5_UNEXPECTED;
        if ((paddedPitch % D3D12_TEXTURE_DATA_PITCH_ALIGNMENT) != 0)
            return R5_UNEXPECTED;
        if (layout.Offset != 0)
            return R5_UNEXPECTED;
        if (totalBytes < paddedPitch * static_cast<UINT64>(numRows - 1) + rowBytes)
            return R5_UNEXPECTED;

        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
        HRESULT hr = CreateTexture(desc, &resource);
        if (FAILED(hr))
            return hr;

        UploadSlice slice{};
        hr = arena.upload(totalBytes, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT, slice);
        if (FAILED(hr))
            return hr;
        const BYTE* srcRow = static_cast<const BYTE*>(src);
        const UINT64 dstPitch = layout.Footprint.RowPitch;
        const size_t copyBytes = static_cast<size_t>(rowBytes);
        for (UINT r = 0; r < numRows; ++r)
            memcpy(slice.cpu + static_cast<size_t>(r) * static_cast<size_t>(dstPitch),
                srcRow + static_cast<size_t>(r) * srcPitch, copyBytes);

        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.pResource = resource.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.SubresourceIndex = 0;
        D3D12_TEXTURE_COPY_LOCATION srcLoc{};
        srcLoc.pResource = slice.resource;
        srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        srcLoc.PlacedFootprint.Offset = slice.offset + layout.Offset;
        srcLoc.PlacedFootprint.Footprint = layout.Footprint;
        list->CopyTextureRegion(&dst, 0, 0, 0, &srcLoc, nullptr);
        D3D12_RESOURCE_STATES tracked = D3D12_RESOURCE_STATE_COPY_DEST;
        if (finalState != D3D12_RESOURCE_STATE_COPY_DEST)
        {
            TransitionBarrier(list, resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST, finalState);
            tracked = finalState;
        }
        Publish(free, resource, tracked, true, out);
        return S_OK;
    }

    // Borrows the live resource (no AddRef). Rejects null output,
    // unknown generations and retiring entries.
    HRESULT get(Handle h, ID3D12Resource** borrowed)
    {
        if (!initialized_)
            return R5_UNEXPECTED;
        if (borrowed == nullptr)
            return E_INVALIDARG;
        *borrowed = nullptr;
        const Entry* e = FindLive(h);
        if (e == nullptr)
            return E_INVALIDARG;
        *borrowed = e->resource.Get();
        return S_OK;
    }

    // Records a transition after validating the tracked `before` state.
    // Identical before/after is a no-op success.
    HRESULT transition(
        ID3D12GraphicsCommandList* list, Handle h, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
    {
        if (!initialized_)
            return R5_UNEXPECTED;
        if (list == nullptr)
            return E_INVALIDARG;
        Entry* e = FindLive(h);
        if (e == nullptr)
            return E_INVALIDARG;
        if (e->isTexture ? (!IsTextureState(before) || !IsTextureState(after))
                         : (!IsBufferState(before) || !IsBufferState(after)))
            return E_INVALIDARG;
        if (e->state != before)
            return E_INVALIDARG;
        if (before == after)
            return S_OK;
        TransitionBarrier(list, e->resource.Get(), before, after);
        e->state = after;
        return S_OK;
    }

    // Invalidates the handle at once; the resource survives until
    // collect() sees `fence` retired. Double retire and bad fences fail.
    HRESULT retire(Handle h, UINT64 fence)
    {
        if (!initialized_)
            return R5_UNEXPECTED;
        if (fence == 0 || fence == UINT64_MAX)
            return E_INVALIDARG;
        Entry* e = FindLive(h);
        if (e == nullptr)
            return E_INVALIDARG;
        e->live = false;
        e->retiring = true;
        e->fence = fence;
        return S_OK;
    }

    // Releases every retiring entry whose fence is at or below the
    // verified `completed` value. Never releases early.
    HRESULT collect(UINT64 completed)
    {
        if (!initialized_)
            return R5_UNEXPECTED;
        if (completed == UINT64_MAX)
            return DXGI_ERROR_DEVICE_REMOVED;
        for (UINT i = 0; i < capacity_; ++i)
        {
            Entry& e = entries_[i];
            if (!e.retiring || e.fence == 0 || e.fence > completed)
                continue;
            e.resource.Reset();
            e.retiring = false;
            e.fence = 0;
            e.state = D3D12_RESOURCE_STATE_COMMON;
        }
        return S_OK;
    }

    // Releases everything after a verified queue drain. All handles stay
    // invalid; generations are preserved so reuse issues fresh identities.
    HRESULT clearIdle()
    {
        if (!initialized_)
            return R5_UNEXPECTED;
        for (UINT i = 0; i < capacity_; ++i)
        {
            Entry& e = entries_[i];
            e.resource.Reset();
            e.live = false;
            e.retiring = false;
            e.fence = 0;
            e.state = D3D12_RESOURCE_STATE_COMMON;
            e.isTexture = false;
        }
        return S_OK;
    }

    // Decays every buffer's tracked state to COMMON after the caller
    // executes its lists. Textures are untouched.
    void submitted()
    {
        if (!initialized_)
            return;
        for (UINT i = 0; i < capacity_; ++i)
        {
            Entry& e = entries_[i];
            if (e.live || e.retiring)
            {
                if (!e.isTexture)
                    e.state = D3D12_RESOURCE_STATE_COMMON;
            }
        }
    }

    // Full teardown for device destruction. Safe on an empty registry.
    // Keeps slot generations and backing storage so a later init() at
    // any capacity cannot resurrect handles.
    void reset()
    {
        for (Entry& e : entries_)
        {
            e.resource.Reset();
            e.live = false;
            e.retiring = false;
            e.fence = 0;
            e.state = D3D12_RESOURCE_STATE_COMMON;
            e.isTexture = false;
        }
        device_.Reset();
        capacity_ = 0;
        initialized_ = false;
    }

private:
    struct Entry
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
        D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
        UINT64 fence = 0;
        UINT generation = 0;
        bool live = false;
        bool retiring = false;
        bool isTexture = false;
    };

    static bool IsBufferState(D3D12_RESOURCE_STATES s)
    {
        if (s == D3D12_RESOURCE_STATE_COMMON)
            return true;
        constexpr UINT kAllowed = static_cast<UINT>(D3D12_RESOURCE_STATE_COPY_DEST) |
            static_cast<UINT>(D3D12_RESOURCE_STATE_COPY_SOURCE) |
            static_cast<UINT>(D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER) |
            static_cast<UINT>(D3D12_RESOURCE_STATE_INDEX_BUFFER) |
            static_cast<UINT>(D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT) |
            static_cast<UINT>(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE) |
            static_cast<UINT>(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        const UINT bits = static_cast<UINT>(s);
        if (bits == 0 || (bits & ~kAllowed) != 0)
            return false;
        if ((bits & static_cast<UINT>(D3D12_RESOURCE_STATE_COPY_DEST)) != 0 &&
            bits != static_cast<UINT>(D3D12_RESOURCE_STATE_COPY_DEST))
            return false;
        return true;
    }

    static bool IsTextureState(D3D12_RESOURCE_STATES s)
    {
        if (s == D3D12_RESOURCE_STATE_COMMON)
            return true;
        constexpr UINT kAllowed = static_cast<UINT>(D3D12_RESOURCE_STATE_COPY_DEST) |
            static_cast<UINT>(D3D12_RESOURCE_STATE_COPY_SOURCE) |
            static_cast<UINT>(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE) |
            static_cast<UINT>(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        const UINT bits = static_cast<UINT>(s);
        if (bits == 0 || (bits & ~kAllowed) != 0)
            return false;
        if ((bits & static_cast<UINT>(D3D12_RESOURCE_STATE_COPY_DEST)) != 0 &&
            bits != static_cast<UINT>(D3D12_RESOURCE_STATE_COPY_DEST))
            return false;
        return true;
    }

    static void TransitionBarrier(
        ID3D12GraphicsCommandList* list, ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
    {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = resource;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore = before;
        barrier.Transition.StateAfter = after;
        list->ResourceBarrier(1, &barrier);
    }

    HRESULT CreateBuffer(UINT64 bytes, Microsoft::WRL::ComPtr<ID3D12Resource>* out)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = bytes;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        // Buffers only: created in COMMON (a COPY_DEST initial state is
        // ignored with warning 1328); buffer() records the promotion to
        // COPY_DEST before copying. Textures keep COPY_DEST below.
        return device_->CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(out->GetAddressOf()));
    }

    HRESULT CreateTexture(const D3D12_RESOURCE_DESC& desc, Microsoft::WRL::ComPtr<ID3D12Resource>* out)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        return device_->CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(out->GetAddressOf()));
    }

    UINT FindFree() const
    {
        for (UINT i = 0; i < capacity_; ++i)
        {
            const Entry& e = entries_[i];
            if (!e.live && !e.retiring && e.generation != UINT_MAX)
                return i;
        }
        return UINT32_MAX;
    }

    Entry* FindLive(Handle h)
    {
        if (h.generation == 0 || h.index >= capacity_ || h.index >= entries_.size())
            return nullptr;
        Entry& e = entries_[h.index];
        if (!e.live || e.generation != h.generation)
            return nullptr;
        return &e;
    }

    const Entry* FindLive(Handle h) const
    {
        if (h.generation == 0 || h.index >= capacity_ || h.index >= entries_.size())
            return nullptr;
        const Entry& e = entries_[h.index];
        if (!e.live || e.generation != h.generation)
            return nullptr;
        return &e;
    }

    void Publish(UINT index, Microsoft::WRL::ComPtr<ID3D12Resource>& resource, D3D12_RESOURCE_STATES tracked, bool isTexture, Handle& out)
    {
        Entry& e = entries_[index];
        // FindFree() never hands out an exhausted (UINT_MAX) slot, so the
        // increment below cannot wrap to zero; generations never recycle.
        const UINT next = e.generation + 1;
        e.generation = next;
        e.resource = resource;
        e.state = tracked;
        e.fence = 0;
        e.live = true;
        e.retiring = false;
        e.isTexture = isTexture;
        out.index = index;
        out.generation = next;
    }

    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    std::vector<Entry> entries_;
    UINT capacity_ = 0;
    bool initialized_ = false;
};

} // namespace r5::native
