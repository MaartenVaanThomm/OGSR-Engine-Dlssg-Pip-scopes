#pragma once

// r5_native_shadow_targets.h — N7 M2 A shadow-map depth attachments.
//
// Author — Muse Spark 1.3 (T3 Code harness).
//
// Header-only unit. Includes portable shadow sizes, the
// Windows SDK, WRL and the C++ standard library. C++20, NOMINMAX,
// namespace r5::native. CPU-recorded D3D12 work only; no waits, no
// persistent maps, no exceptions escape, no global state.
//
// One ShadowTargets is embedded later in each retired slot/view. It
// owns exactly three depth textures plus their lazy readbacks and one
// CPU DSV heap; the consumer creates its own R24_UNORM_X8_TYPELESS
// SRVs later, so no SRV heap lives here.
//
// Caller lifetime and fence preconditions (all must hold):
// - ensure() runs only at retired slot reuse, when no fence still
//   references the previous contents.
// - At capture() all three owned textures must already be back in
//   D3D12_RESOURCE_STATE_DEPTH_WRITE. capture() restores that state.
// - read() runs only after the caller fences the submission that
//   recorded capture(); the copy into each readback completes there.
// - reset() and any ensure() that rebuilds run only while the queue is
//   idle for this instance (no in-flight capture). Readbacks are
//   otherwise retained across frames so no allocation happens per frame.
// - Recording or cancellation alone never recycles anything: only
//   ensure() on rebuild, or reset(), releases resources.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstddef>
#include <cstdint>
#include <utility>
#include "../../Include/level_shadow_sizes.h"
#include <vector>

namespace r5::native
{

class ShadowTargets
{
public:
    static constexpr UINT kMapCount = 3;
    // Readbacks are restricted to the reference dimensions. Interactive
    // sizes above the reference profile require no staging buffers.
    static constexpr UINT64 kMaxReadbackBytes = 32ull * 1024ull * 1024ull;

    static constexpr UINT edge(UINT i) noexcept { return level_shadow::SunSizes{}.edge(i); }
    UINT mapEdge(UINT i) const noexcept { return sizes_.edge(i); }

    ShadowTargets() = default;
    ShadowTargets(const ShadowTargets&) = delete;
    ShadowTargets& operator=(const ShadowTargets&) = delete;
    // Moves transfer every owned resource and all bound state, then leave
    // the source invalid: it rejects capture()/read() until its own next
    // successful ensure(). The defaulted move would copy the flags while
    // the ComPtrs empty out, leaving a source that still claims sized_/
    // sampled_ against resources it no longer owns.
    ShadowTargets(ShadowTargets&& other) noexcept
    {
        *this = std::move(other);
    }
    ShadowTargets& operator=(ShadowTargets&& other) noexcept
    {
        if (this != &other)
        {
            for (unsigned i = 0; i < kMapCount; ++i)
            {
                textures_[i] = std::move(other.textures_[i]);
                readbacks_[i] = std::move(other.readbacks_[i]);
                footprints_[i] = other.footprints_[i];
                readbackBytes_[i] = other.readbackBytes_[i];
            }
            dsvHeap_ = std::move(other.dsvHeap_);
            dsvStride_ = other.dsvStride_;
            sampled_ = other.sampled_;
            sized_ = other.sized_;
            sizes_ = other.sizes_;
            captured_ = other.captured_;
            other.invalidate();
        }
        return *this;
    }
    ~ShadowTargets() = default;

    // (Re)creates the owned depth textures and DSV heap on first use and
    // keeps them on reuse while extents match. Rebuild only on the retired
    // slot. Creates the readbacks lazily only when sampled is
    // true. Never releases on unsampled reuse: readbacks persist until
    // reset() at idle. Every call invalidates the previous capture:
    // read() stays rejected until the next sampled capture(). Any
    // failure leaves the object invalid for capture() and read().
    HRESULT ensure(ID3D12Device* device, bool sampled, level_shadow::SunSizes sizes = {})
    {
        // Any new retired binding invalidates the previous capture: read()
        // stays rejected until the next sampled capture() records afresh.
        // sampled_ is cleared here too, before any validation, so an
        // early-return failure below leaves capture()/read() rejected
        // instead of aliasing stale maps from a previous successful
        // sampled ensure(). Owned resources are retained: only a rebuild
        // or reset() releases them.
        captured_ = false;
        sampled_ = false;
        if (device == nullptr || !sizes.valid() || (sampled && sizes != level_shadow::SunSizes{}))
            return E_INVALIDARG;

        if (sized_ && sizes == sizes_ && textures_[0] && textures_[1] && textures_[2] && dsvHeap_)
        {
            sampled_ = sampled;
            if (sampled)
            {
                const HRESULT hr = ensureReadbacks(device);
                if (FAILED(hr))
                {
                    invalidate();
                    return hr;
                }
            }
            return S_OK;
        }

        // First use (or rebuild after reset): release everything owned,
        // then rebuild. Runs only at retired reuse, so no fence is
        // outstanding here. Any failure below leaves the object invalid
        // for capture()/read().
        invalidate();
        sizes_ = sizes;
        HRESULT hr = createTextures(device);
        if (FAILED(hr))
            return hr;
        hr = createHeap(device);
        if (FAILED(hr))
        {
            invalidate();
            return hr;
        }
        createViews(device);
        hr = sizes_ == level_shadow::SunSizes{} ? computeFootprints(device) : S_OK;
        if (FAILED(hr))
        {
            invalidate();
            return hr;
        }
        sized_ = true;
        sampled_ = sampled;
        if (sampled)
        {
            hr = ensureReadbacks(device);
            if (FAILED(hr))
            {
                invalidate();
                return hr;
            }
        }
        return S_OK;
    }

    ID3D12Resource* texture(UINT i) const
    {
        if (i >= kMapCount)
            return nullptr;
        return textures_[i].Get();
    }

    D3D12_CPU_DESCRIPTOR_HANDLE dsv(UINT i) const
    {
        if (i >= kMapCount || !dsvHeap_ || dsvStride_ == 0)
            return D3D12_CPU_DESCRIPTOR_HANDLE{};
        D3D12_CPU_DESCRIPTOR_HANDLE handle =
            dsvHeap_->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>(dsvStride_ * i);
        return handle;
    }

    // Copies the depth plane (subresource 0) of each owned map into its
    // readback: DEPTH_WRITE -> COPY_SOURCE -> DEPTH_WRITE. Requires a
    // sampled ensure(), all maps already in DEPTH_WRITE, and present
    // readbacks. Records barriers and whole-resource copies only; the
    // caller owns every other transition and the submit fence. Any
    // failure invalidates the previous capture: read() stays rejected
    // until the next successful capture().
    HRESULT capture(ID3D12GraphicsCommandList* list)
    {
        if (list == nullptr)
        {
            captured_ = false;
            return E_INVALIDARG;
        }
        if (!sized_ || !sampled_)
        {
            captured_ = false;
            return E_UNEXPECTED;
        }
        for (unsigned i = 0; i < kMapCount; ++i)
        {
            if (!textures_[i] || !readbacks_[i])
            {
                captured_ = false;
                return E_UNEXPECTED;
            }
        }

        D3D12_RESOURCE_BARRIER enter[kMapCount]{};
        for (unsigned i = 0; i < kMapCount; ++i)
            enter[i] = transition(textures_[i].Get(),
                D3D12_RESOURCE_STATE_DEPTH_WRITE,
                D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->ResourceBarrier(kMapCount, enter);

        for (unsigned i = 0; i < kMapCount; ++i)
            copyToReadback(list, readbacks_[i].Get(), footprints_[i],
                textures_[i].Get());

        D3D12_RESOURCE_BARRIER leave[kMapCount]{};
        for (unsigned i = 0; i < kMapCount; ++i)
            leave[i] = transition(textures_[i].Get(),
                D3D12_RESOURCE_STATE_COPY_SOURCE,
                D3D12_RESOURCE_STATE_DEPTH_WRITE);
        list->ResourceBarrier(kMapCount, leave);
        captured_ = true;
        return S_OK;
    }

    // Copies one map out of its readback into tight rows of
    // little-endian uint32 depth codes. Requires a sampled ensure(), a
    // capture() recorded after that ensure(), and the caller's fence
    // completion for that submission. Reads issued after a newer
    // ensure() but before its capture() are rejected. Only the depth
    // plane is copied, so the high byte of every code is explicitly
    // cleared — the stencil plane never reaches the readback. Maps with
    // an accurate read range, skips footprint padding, never holds the
    // map, and unmaps with an empty write range. Invalid indices return
    // E_INVALIDARG and leave out untouched.
    HRESULT read(UINT i, std::vector<std::uint8_t>& out) const
    {
        if (i >= kMapCount)
            return E_INVALIDARG;
        if (!sized_ || !sampled_ || !captured_ || !readbacks_[i])
            return E_UNEXPECTED;
        const UINT extent = mapEdge(i);
        if (extent == 0)
            return E_UNEXPECTED;

        const UINT64 tightRow = static_cast<UINT64>(extent) * 4ull;
        const D3D12_SUBRESOURCE_FOOTPRINT& footprint = footprints_[i];
        if (footprint.RowPitch < tightRow || footprint.Height != extent ||
            footprint.Width != extent || footprint.Depth != 1)
        {
            return E_UNEXPECTED;
        }
        const UINT64 totalBytes = readbackBytes_[i];
        if (totalBytes == 0 || totalBytes > kMaxReadbackBytes)
            return E_UNEXPECTED;

        const UINT64 tightBytes = tightRow * static_cast<UINT64>(extent);
        if (tightBytes == 0 || tightBytes > kMaxReadbackBytes)
            return E_UNEXPECTED;
        const std::size_t outBytes = static_cast<std::size_t>(tightBytes);
        try
        {
            out.resize(outBytes);
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }

        const D3D12_RANGE readRange{ 0, static_cast<SIZE_T>(totalBytes) };
        void* cpu = nullptr;
        ID3D12Resource* readback = readbacks_[i].Get();
        const HRESULT hr = readback->Map(0, &readRange, &cpu);
        if (FAILED(hr) || cpu == nullptr)
            return FAILED(hr) ? hr : E_FAIL;

        const BYTE* src = static_cast<const BYTE*>(cpu);
        BYTE* dst = out.data();
        const std::size_t rowBytes = static_cast<std::size_t>(tightRow);
        for (UINT y = 0; y < extent; ++y)
        {
            const BYTE* row = src + static_cast<std::size_t>(y) *
                static_cast<std::size_t>(footprint.RowPitch);
            for (std::size_t b = 0; b < rowBytes; ++b)
                dst[static_cast<std::size_t>(y) * rowBytes + b] = row[b];
        }
        // Stencil was never copied: force the top byte of every code to
        // zero so callers read pure 24-bit depth in the low three bytes.
        for (std::size_t p = 3; p < outBytes; p += 4)
            dst[p] = 0;

        const D3D12_RANGE wrote{ 0, 0 }; // CPU never writes readbacks
        readback->Unmap(0, &wrote);
        return S_OK;
    }

    // Owned depth textures plus allocated readback resources. Never
    // counts the descriptor heap.
    UINT targetCount() const
    {
        UINT count = 0;
        for (unsigned i = 0; i < kMapCount; ++i)
        {
            if (textures_[i])
                ++count;
            if (readbacks_[i])
                ++count;
        }
        return count;
    }

    // Releases everything owned. Call only while the queue is idle for
    // this instance. Idempotent.
    void reset()
    {
        invalidate();
    }

private:
    static D3D12_RESOURCE_DESC textureDesc(UINT extent)
    {
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = extent;
        desc.Height = extent;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_R24G8_TYPELESS;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        return desc;
    }

    static D3D12_RESOURCE_BARRIER transition(
        ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
        D3D12_RESOURCE_STATES after)
    {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = resource;
        barrier.Transition.StateBefore = before;
        barrier.Transition.StateAfter = after;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        return barrier;
    }

    static void copyToReadback(ID3D12GraphicsCommandList* list,
        ID3D12Resource* readback, const D3D12_SUBRESOURCE_FOOTPRINT& footprint,
        ID3D12Resource* source)
    {
        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.pResource = readback;
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Offset = 0;
        dst.PlacedFootprint.Footprint = footprint;
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = source;
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        // Subresource 0 of a one-slice one-mip depth texture: the depth
        // plane only. The stencil plane never reaches the readback.
        src.SubresourceIndex = 0;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }

    HRESULT createTextures(ID3D12Device* device)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        for (unsigned i = 0; i < kMapCount; ++i)
        {
            const UINT extent = mapEdge(i);
            if (extent == 0)
                return E_UNEXPECTED;
            const D3D12_RESOURCE_DESC desc = textureDesc(extent);
            D3D12_CLEAR_VALUE clear{};
            clear.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
            clear.DepthStencil.Depth = 1.0f;
            clear.DepthStencil.Stencil = 0;
            const HRESULT hr = device->CreateCommittedResource(&heap,
                D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear,
                IID_PPV_ARGS(&textures_[i]));
            if (FAILED(hr) || !textures_[i])
                return FAILED(hr) ? hr : E_FAIL;
        }
        return S_OK;
    }

    HRESULT createHeap(ID3D12Device* device)
    {
        D3D12_DESCRIPTOR_HEAP_DESC dsvDesc{};
        dsvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        dsvDesc.NumDescriptors = kMapCount;
        const HRESULT hr = device->CreateDescriptorHeap(&dsvDesc,
            IID_PPV_ARGS(&dsvHeap_));
        if (FAILED(hr) || !dsvHeap_)
            return FAILED(hr) ? hr : E_FAIL;

        dsvStride_ = device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
        if (dsvStride_ == 0)
            return E_UNEXPECTED;
        return S_OK;
    }

    void createViews(ID3D12Device* device)
    {
        D3D12_CPU_DESCRIPTOR_HANDLE base =
            dsvHeap_->GetCPUDescriptorHandleForHeapStart();
        for (unsigned i = 0; i < kMapCount; ++i)
        {
            D3D12_CPU_DESCRIPTOR_HANDLE handle = base;
            handle.ptr += static_cast<SIZE_T>(dsvStride_ * i);
            D3D12_DEPTH_STENCIL_VIEW_DESC view{};
            view.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
            view.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
            device->CreateDepthStencilView(textures_[i].Get(), &view, handle);
        }
    }

    HRESULT computeFootprints(ID3D12Device* device)
    {
        for (unsigned i = 0; i < kMapCount; ++i)
        {
            const UINT extent = mapEdge(i);
            if (extent == 0)
                return E_UNEXPECTED;
            const D3D12_RESOURCE_DESC desc = textureDesc(extent);
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT placed{};
            UINT rows = 0;
            UINT64 totalBytes = 0;
            device->GetCopyableFootprints(&desc, 0, 1, 0, &placed, &rows,
                nullptr, &totalBytes);
            // Depth-plane copies may report R32_TYPELESS or
            // R24_UNORM_X8_TYPELESS depending on the driver; either way
            // the footprint is used exactly as returned.
            if (placed.Footprint.Format != DXGI_FORMAT_R32_TYPELESS &&
                placed.Footprint.Format != DXGI_FORMAT_R24_UNORM_X8_TYPELESS &&
                placed.Footprint.Format != DXGI_FORMAT_R24G8_TYPELESS)
            {
                return E_UNEXPECTED;
            }
            const UINT64 tightRow = static_cast<UINT64>(extent) * 4ull;
            if (rows != extent || totalBytes == 0 ||
                totalBytes > kMaxReadbackBytes ||
                placed.Footprint.Width != extent ||
                placed.Footprint.Height != extent ||
                placed.Footprint.Depth != 1 ||
                placed.Footprint.RowPitch < tightRow)
            {
                return E_UNEXPECTED;
            }
            footprints_[i] = placed.Footprint;
            readbackBytes_[i] = totalBytes;
        }
        return S_OK;
    }

    HRESULT ensureReadbacks(ID3D12Device* device)
    {
        for (unsigned i = 0; i < kMapCount; ++i)
        {
            if (readbacks_[i])
                continue;
            const UINT64 totalBytes = readbackBytes_[i];
            if (totalBytes == 0 || totalBytes > kMaxReadbackBytes)
                return E_INVALIDARG;
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_READBACK;
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width = totalBytes;
            desc.Height = 1;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.Format = DXGI_FORMAT_UNKNOWN;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            const HRESULT hr = device->CreateCommittedResource(&heap,
                D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_COPY_DEST,
                nullptr, IID_PPV_ARGS(&readbacks_[i]));
            if (FAILED(hr) || !readbacks_[i])
                return FAILED(hr) ? hr : E_FAIL;
        }
        return S_OK;
    }

    void releaseOwned()
    {
        for (unsigned i = 0; i < kMapCount; ++i)
        {
            textures_[i].Reset();
            readbacks_[i].Reset();
            footprints_[i] = D3D12_SUBRESOURCE_FOOTPRINT{};
            readbackBytes_[i] = 0;
        }
        dsvHeap_.Reset();
        dsvStride_ = 0;
    }

    // Drops every owned resource and all bound state. The object accepts
    // no capture() or read() until the next successful ensure().
    void invalidate()
    {
        releaseOwned();
        sampled_ = false;
        sized_ = false;
        captured_ = false;
    }

    Microsoft::WRL::ComPtr<ID3D12Resource> textures_[kMapCount];
    Microsoft::WRL::ComPtr<ID3D12Resource> readbacks_[kMapCount];
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dsvHeap_;
    D3D12_SUBRESOURCE_FOOTPRINT footprints_[kMapCount]{};
    UINT64 readbackBytes_[kMapCount]{};
    UINT dsvStride_ = 0;
    bool sampled_ = false;
    level_shadow::SunSizes sizes_{};
    bool sized_ = false;
    bool captured_ = false;
};

} // namespace r5::native
