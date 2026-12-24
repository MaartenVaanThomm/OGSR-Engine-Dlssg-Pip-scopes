#pragma once

// r5_native_local_targets.h — N7 M4 shared local-light depth array ("r5").
//
// Author — Muse Spark 1.3 (T3 Code harness).
//
// Standalone header-only unit. No PCH, no engine includes — only the
// Windows SDK, WRL and the C++ standard library, plus the portable
// level_local.h stock (standard C++ only, for the volume contract).
// C++20, NOMINMAX, namespace r5::native. CPU-recorded D3D12 work only;
// no waits, no persistent maps, no exceptions escape, no global state.
//
// One LocalTargets is shared across all views/slots. It owns a single
// reusable 80-slice R24G8_TYPELESS depth array plus one CPU DSV heap;
// the caller creates its own R24_UNORM_X8_TYPELESS SRVs later, so no
// SRV heap lives here. Each retired view gets its own nested Capture,
// which owns exactly one readback buffer sized for that view's volume
// count and serves tight per-slice depth reads.
//
// Caller lifetime and fence preconditions (all must hold):
// - ensure() runs only for an active nonempty stream, while the queue
//   is idle for this instance (no in-flight draws or captures). It
//   never releases: repeat calls reuse the array.
// - The caller owns every draw: each draw clears its chosen slice
//   through dsv(i) and rasterizes a viewport inside the top-left
//   edge*edge texels (1024 <= edge <= 1536).
// - capture() runs only for a sampled active nonempty stream after ALL
//   draws recorded, with every slice already back in
//   D3D12_RESOURCE_STATE_DEPTH_WRITE. capture() restores that state
//   and records no pixel-shader transitions here.
// - read() runs only after the caller fences the submission that
//   recorded capture(); the copies into the readback complete there.
// - Capture::prepare() runs only on the retired target: it drops the
//   previous read validity, then (re)allocates grow-only when the
//   stream is active, sampled and nonempty.
// - Capture::invalidate() runs only on the retired target: it drops
//   read validity but keeps the readback allocation.
// - reset() runs only while the queue is idle for the instance
//   (no in-flight capture). Recording or cancellation alone never
//   recycles anything: only reset() releases resources.
// - The same ID3D12Device must be used until reset().

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "../../Include/level_local.h"

namespace r5::native
{

class LocalTargets
{
public:
    static constexpr UINT kSlices = level_local::kMaxVolumes;
    static constexpr UINT kEdge = 1536;
    // Worst-case padded footprint for the whole array: 1536*1536 at
    // 4 bytes/pixel is 9 MiB tight per slice, RowPitch already
    // 256-aligned, plus placement alignment per slice. 80 slices (720 MiB)
    // stay below the cap, so a legal ensure()/prepare() never fails on
    // size alone.
    static constexpr UINT64 kMaxReadbackBytes = 800ull * 1024ull * 1024ull;

    static_assert(kSlices == level_local::kMaxVolumes);
    static_assert(kEdge == level_local::kMaxEdge);
    static_assert(level_local::kMinEdge == 1024u);

    class Capture
    {
    public:
        Capture() = default;
        Capture(const Capture&) = delete;
        Capture& operator=(const Capture&) = delete;
        // Moves transfer the readback and all bound state, then leave
        // the source invalid: it rejects read() until its own next
        // successful prepare(). The defaulted move would copy the
        // flags while the ComPtr empties out, leaving a source that
        // still claims sampled_/captured_ against a buffer it no
        // longer owns.
        Capture(Capture&& other) noexcept
        {
            *this = std::move(other);
        }
        Capture& operator=(Capture&& other) noexcept
        {
            if (this != &other)
            {
                readback_ = std::move(other.readback_);
                for (unsigned i = 0; i < kSlices; ++i)
                {
                    footprints_[i] = other.footprints_[i];
                    offsets_[i] = other.offsets_[i];
                    edges_[i] = other.edges_[i];
                }
                totalBytes_ = other.totalBytes_;
                count_ = other.count_;
                device_ = other.device_;
                sampled_ = other.sampled_;
                captured_ = other.captured_;
                other.invalidateState();
            }
            return *this;
        }
        ~Capture() = default;

        // Drops the previous read validity first: read() stays
        // rejected until the next successful capture(). Then, only
        // for an active sampled nonempty stream, ensures a readback
        // that fits the stream's volume count — reusing the existing
        // buffer when it already fits (grow-only), replacing it only
        // when it must grow. Inactive, unsampled or empty streams
        // keep the allocation but stay non-sampled. Any failure
        // leaves read() rejected. Never throws.
        HRESULT prepare(ID3D12Device* device,
            const level_local::Stream& stream, bool sampled) noexcept
        {
            captured_ = false;
            sampled_ = false;
            if (device == nullptr)
                return E_INVALIDARG;
            if (device_ != nullptr && device_ != device)
                return E_UNEXPECTED;
            if (device_ == nullptr)
                device_ = device;
            if (!sampled || !stream.active || stream.generation == 0u ||
                stream.volumes.empty())
            {
                count_ = 0;
                return S_OK;
            }
            const size_t n = stream.volumes.size();
            if (n == 0 || n > kSlices)
                return E_INVALIDARG;
            for (size_t i = 0; i < n; ++i)
            {
                const level_local::Volume& v = stream.volumes[i];
                if (v.ordinal != static_cast<std::uint32_t>(i) ||
                    v.edge < level_local::kMinEdge ||
                    v.edge > level_local::kMaxEdge)
                {
                    count_ = 0;
                    return E_INVALIDARG;
                }
            }

            const D3D12_RESOURCE_DESC desc = arrayDesc();
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT placed[kSlices]{};
            UINT rows[kSlices]{};
            UINT64 rowBytes[kSlices]{};
            UINT64 total = 0;
            device->GetCopyableFootprints(&desc, 0,
                static_cast<UINT>(n), 0, placed, rows, rowBytes,
                &total);
            for (size_t i = 0; i < n; ++i)
            {
                if (!validDepthFootprint(placed[i].Footprint,
                        rows[i]) ||
                    (placed[i].Offset %
                        D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT) != 0)
                {
                    count_ = 0;
                    return E_UNEXPECTED;
                }
            }
            if (total == 0 || total > kMaxReadbackBytes)
            {
                count_ = 0;
                return E_UNEXPECTED;
            }
            const UINT64 lastEnd = placed[n - 1].Offset +
                static_cast<UINT64>(placed[n - 1].Footprint.RowPitch) *
                static_cast<UINT64>(placed[n - 1].Footprint.Height);
            if (lastEnd > total)
            {
                count_ = 0;
                return E_UNEXPECTED;
            }

            if (!readback_ || totalBytes_ < total)
            {
                Microsoft::WRL::ComPtr<ID3D12Resource> fresh;
                const HRESULT hr = createReadback(device, total, fresh);
                if (FAILED(hr) || !fresh)
                {
                    count_ = 0;
                    return FAILED(hr) ? hr : E_FAIL;
                }
                readback_ = std::move(fresh);
                totalBytes_ = total;
            }
            for (size_t i = 0; i < n; ++i)
            {
                footprints_[i] = placed[i].Footprint;
                offsets_[i] = placed[i].Offset;
                edges_[i] = stream.volumes[i].edge;
            }
            count_ = static_cast<UINT>(n);
            sampled_ = true;
            return S_OK;
        }

        // Copies slice i out of the readback into tight rows of
        // little-endian uint32 depth codes: exactly edge*edge codes
        // from the top-left edge*edge texels. Requires a sampled
        // prepare() and a capture() recorded after it, plus the
        // caller's fence completion for that submission. Only the
        // depth plane was copied, so the high byte of every code is
        // explicitly cleared — the stencil plane never reaches the
        // readback. Maps with an accurate read range, never holds
        // the map, and unmaps with an empty write range. Invalid
        // indices return E_INVALIDARG and leave out untouched. Never
        // throws.
        HRESULT read(UINT i, std::vector<std::uint8_t>& out) const noexcept
        {
            if (i >= count_ || i >= kSlices)
                return E_INVALIDARG;
            if (!sampled_ || !captured_ || !readback_)
                return E_UNEXPECTED;
            const UINT edge = edges_[i];
            if (edge < level_local::kMinEdge || edge > level_local::kMaxEdge)
                return E_UNEXPECTED;
            const D3D12_SUBRESOURCE_FOOTPRINT& footprint = footprints_[i];
            const UINT64 tightEdgeRow = static_cast<UINT64>(edge) * 4ull;
            if (footprint.Width != kEdge || footprint.Height != kEdge ||
                footprint.Depth != 1 ||
                footprint.RowPitch < static_cast<UINT>(tightEdgeRow) ||
                (footprint.RowPitch % D3D12_TEXTURE_DATA_PITCH_ALIGNMENT) != 0)
            {
                return E_UNEXPECTED;
            }
            if (totalBytes_ == 0 || totalBytes_ > kMaxReadbackBytes)
                return E_UNEXPECTED;
            const UINT64 end = offsets_[i] +
                static_cast<UINT64>(footprint.RowPitch) *
                    static_cast<UINT64>(edge - 1) +
                tightEdgeRow;
            if (end > totalBytes_)
                return E_UNEXPECTED;

            const UINT64 tightBytes = tightEdgeRow *
                static_cast<UINT64>(edge);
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

            const D3D12_RANGE readRange{ 0,
                static_cast<SIZE_T>(totalBytes_) };
            void* cpu = nullptr;
            ID3D12Resource* readback = readback_.Get();
            const HRESULT hr = readback->Map(0, &readRange, &cpu);
            if (FAILED(hr) || cpu == nullptr)
                return FAILED(hr) ? hr : E_FAIL;

            const BYTE* src = static_cast<const BYTE*>(cpu) +
                static_cast<std::size_t>(offsets_[i]);
            BYTE* dst = out.data();
            const std::size_t rowBytes = static_cast<std::size_t>(tightEdgeRow);
            const std::size_t pitch =
                static_cast<std::size_t>(footprint.RowPitch);
            for (UINT y = 0; y < edge; ++y)
            {
                const BYTE* row = src + static_cast<std::size_t>(y) * pitch;
                for (std::size_t b = 0; b < rowBytes; ++b)
                    dst[static_cast<std::size_t>(y) * rowBytes + b] = row[b];
            }
            // Stencil was never copied: force the top byte of every
            // code to zero so callers read pure 24-bit depth in the
            // low three bytes.
            for (std::size_t p = 3; p < outBytes; p += 4)
                dst[p] = 0;

            const D3D12_RANGE wrote{ 0, 0 }; // CPU never writes readbacks
            readback->Unmap(0, &wrote);
            return S_OK;
        }

        // Owned readback resources: 1 when allocated, else 0. Never
        // counts slices.
        UINT count() const noexcept
        {
            return readback_ ? 1u : 0u;
        }

        // Drops read validity but keeps the readback allocation, so a
        // later prepare() for the same count allocates nothing.
        // Idempotent.
        void invalidate() noexcept
        {
            captured_ = false;
        }

        // Releases the readback and all bound state, including the
        // device binding. Call only while the queue is idle for this
        // capture. Idempotent. Never throws.
        void reset() noexcept
        {
            invalidateState();
        }

    private:
        friend class LocalTargets;

        static D3D12_RESOURCE_DESC arrayDesc() noexcept
        {
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            desc.Width = kEdge;
            desc.Height = kEdge;
            desc.DepthOrArraySize = kSlices;
            desc.MipLevels = 1;
            desc.Format = DXGI_FORMAT_R24G8_TYPELESS;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
            desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
            return desc;
        }

        static bool validDepthFootprint(
            const D3D12_SUBRESOURCE_FOOTPRINT& footprint,
            UINT rows) noexcept
        {
            // Depth-plane copies may report R32_TYPELESS or
            // R24_UNORM_X8_TYPELESS depending on the driver; either
            // way the footprint is used exactly as returned.
            if (footprint.Format != DXGI_FORMAT_R32_TYPELESS &&
                footprint.Format != DXGI_FORMAT_R24_UNORM_X8_TYPELESS &&
                footprint.Format != DXGI_FORMAT_R24G8_TYPELESS)
            {
                return false;
            }
            const UINT64 tightRow = static_cast<UINT64>(kEdge) * 4ull;
            return rows == kEdge && footprint.Width == kEdge &&
                footprint.Height == kEdge && footprint.Depth == 1 &&
                static_cast<UINT64>(footprint.RowPitch) >= tightRow &&
                (footprint.RowPitch %
                    D3D12_TEXTURE_DATA_PITCH_ALIGNMENT) == 0;
        }

        static HRESULT createReadback(ID3D12Device* device, UINT64 bytes,
            Microsoft::WRL::ComPtr<ID3D12Resource>& out) noexcept
        {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_READBACK;
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width = bytes;
            desc.Height = 1;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.Format = DXGI_FORMAT_UNKNOWN;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            const HRESULT hr = device->CreateCommittedResource(&heap,
                D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_COPY_DEST,
                nullptr, IID_PPV_ARGS(&out));
            if (FAILED(hr) || !out)
                return FAILED(hr) ? hr : E_FAIL;
            return S_OK;
        }

        // Full reset: releases the buffer and every bound flag,
        // including the device binding and the captured/sampled
        // gates, so a moved-from or reset capture rejects read().
        void invalidateState() noexcept
        {
            readback_.Reset();
            for (unsigned i = 0; i < kSlices; ++i)
            {
                footprints_[i] = D3D12_SUBRESOURCE_FOOTPRINT{};
                offsets_[i] = 0;
                edges_[i] = 0;
            }
            totalBytes_ = 0;
            count_ = 0;
            device_ = nullptr;
            sampled_ = false;
            captured_ = false;
        }

        Microsoft::WRL::ComPtr<ID3D12Resource> readback_;
        D3D12_SUBRESOURCE_FOOTPRINT footprints_[kSlices]{};
        UINT64 offsets_[kSlices]{};
        UINT edges_[kSlices]{};
        UINT64 totalBytes_ = 0;
        UINT count_ = 0;
        ID3D12Device* device_ = nullptr;
        bool sampled_ = false;
        bool captured_ = false;
    };

    LocalTargets() = default;
    LocalTargets(const LocalTargets&) = delete;
    LocalTargets& operator=(const LocalTargets&) = delete;
    // Moves transfer the array and all bound state, then leave the
    // source invalid: it rejects capture() until its own next
    // successful ensure(). The defaulted move would copy the flags
    // while the ComPtrs empty out, leaving a source that still
    // claims sized_ against a texture it no longer owns.
    LocalTargets(LocalTargets&& other) noexcept
    {
        *this = std::move(other);
    }
    LocalTargets& operator=(LocalTargets&& other) noexcept
    {
        if (this != &other)
        {
            texture_ = std::move(other.texture_);
            dsvHeap_ = std::move(other.dsvHeap_);
            for (unsigned i = 0; i < kSlices; ++i)
                footprints_[i] = other.footprints_[i];
            dsvStride_ = other.dsvStride_;
            device_ = other.device_;
            sized_ = other.sized_;
            arrayEdge_ = other.arrayEdge_;
            other.invalidate();
        }
        return *this;
    }
    ~LocalTargets() = default;

    // (Re)uses the shared depth array. First call creates the
    // 80-slice R24G8_TYPELESS texture at the requested edge with a D24_UNORM_S8_UINT
    // 1/0 optimized clear, initially in DEPTH_WRITE, plus one CPU DSV
    // heap with a per-slice DSV; later calls reuse everything and
    // never release. Requires a different device to fail rather than
    // rebuild: the same device must be used until reset(). Any
    // failure leaves the object invalid for capture(). Never throws.
    HRESULT ensure(ID3D12Device* device, UINT arrayEdge = kEdge) noexcept
    {
        if (device == nullptr || (arrayEdge != kEdge && arrayEdge != level_local::kPreviewMaxEdge))
            return E_INVALIDARG;
        if (sized_ && texture_ && dsvHeap_)
        {
            if (device_ != device || arrayEdge_ != arrayEdge)
                return E_UNEXPECTED;
            return S_OK;
        }

        // First use (or rebuild after reset): release everything
        // owned, then rebuild. Runs only while the queue is idle, so
        // no fence is outstanding here. Any failure below leaves the
        // object invalid for capture().
        invalidate();
        arrayEdge_ = arrayEdge;
        HRESULT hr = createTexture(device);
        if (FAILED(hr))
            return hr;
        hr = createHeap(device);
        if (FAILED(hr))
        {
            invalidate();
            return hr;
        }
        createViews(device);
        // The large interactive array cannot be sampled for reference dumps.
        hr = arrayEdge_ == kEdge ? computeFootprints(device) : S_OK;
        if (FAILED(hr))
        {
            invalidate();
            return hr;
        }
        device_ = device;
        sized_ = true;
        return S_OK;
    }

    ID3D12Resource* texture() const noexcept
    {
        return texture_.Get();
    }

    D3D12_CPU_DESCRIPTOR_HANDLE dsv(UINT i) const noexcept
    {
        if (i >= kSlices || !dsvHeap_ || dsvStride_ == 0)
            return D3D12_CPU_DESCRIPTOR_HANDLE{};
        D3D12_CPU_DESCRIPTOR_HANDLE handle =
            dsvHeap_->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>(dsvStride_ * i);
        return handle;
    }

    // Copies the depth plane (subresources 0..N-1) of the array into
    // the capture's readback: DEPTH_WRITE -> COPY_SOURCE ->
    // DEPTH_WRITE, one barrier each way over the whole resource and
    // one full-subresource copy per volume with a null box. Requires
    // a sized array, a sampled prepared capture from the same device
    // whose volume count and per-slice edges still match the stream,
    // and present readback storage. Records barriers and
    // whole-subresource copies only; the caller owns every other
    // transition and the submit fence. Verifies the count+edges
    // identity before recording any list command, so a mismatch
    // records nothing. Any failure clears the capture's read
    // validity: read() stays rejected until the next successful
    // capture(). Never throws.
    HRESULT capture(ID3D12GraphicsCommandList* list,
        const level_local::Stream& stream, Capture& out) noexcept
    {
        if (list == nullptr)
        {
            out.captured_ = false;
            return E_INVALIDARG;
        }
        if (!sized_ || !texture_ || device_ == nullptr || arrayEdge_ != kEdge)
        {
            out.captured_ = false;
            return E_UNEXPECTED;
        }
        if (out.device_ == nullptr || out.device_ != device_ ||
            !out.sampled_ || !out.readback_ || out.count_ == 0)
        {
            out.captured_ = false;
            return E_UNEXPECTED;
        }
        if (!stream.active || stream.generation == 0u ||
            stream.volumes.size() != out.count_)
        {
            out.captured_ = false;
            return E_INVALIDARG;
        }
        for (UINT i = 0; i < out.count_; ++i)
        {
            if (stream.volumes[i].ordinal != i ||
                stream.volumes[i].edge != out.edges_[i])
            {
                out.captured_ = false;
                return E_INVALIDARG;
            }
        }
        if (out.totalBytes_ == 0 ||
            out.totalBytes_ > kMaxReadbackBytes)
        {
            out.captured_ = false;
            return E_UNEXPECTED;
        }

        D3D12_RESOURCE_BARRIER enter = transition(texture_.Get(),
            D3D12_RESOURCE_STATE_DEPTH_WRITE,
            D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->ResourceBarrier(1, &enter);

        for (UINT i = 0; i < out.count_; ++i)
        {
            D3D12_TEXTURE_COPY_LOCATION dst{};
            dst.pResource = out.readback_.Get();
            dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            dst.PlacedFootprint.Offset = out.offsets_[i];
            dst.PlacedFootprint.Footprint = out.footprints_[i];
            D3D12_TEXTURE_COPY_LOCATION src{};
            src.pResource = texture_.Get();
            src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            // Depth plane of slice i of a one-mip array: subresource
            // i. The stencil plane never reaches the readback. The
            // null box copies the full depth plane; cropping to the
            // top-left edge*edge texels happens on the CPU read.
            src.SubresourceIndex = i;
            list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        }

        D3D12_RESOURCE_BARRIER leave = transition(texture_.Get(),
            D3D12_RESOURCE_STATE_COPY_SOURCE,
            D3D12_RESOURCE_STATE_DEPTH_WRITE);
        list->ResourceBarrier(1, &leave);
        out.captured_ = true;
        return S_OK;
    }

    // Owned array texture resources: 1 when created, else 0. Never
    // counts slices or the descriptor heap.
    UINT count() const noexcept
    {
        return texture_ ? 1u : 0u;
    }

    // Releases everything owned, including the device binding. Call
    // only while the queue is idle for this instance. Idempotent.
    // Never throws.
    void reset() noexcept
    {
        invalidate();
    }

private:
    static D3D12_RESOURCE_DESC arrayDesc() noexcept
    {
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = kEdge;
        desc.Height = kEdge;
        desc.DepthOrArraySize = kSlices;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_R24G8_TYPELESS;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        return desc;
    }

    static D3D12_RESOURCE_BARRIER transition(
        ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
        D3D12_RESOURCE_STATES after) noexcept
    {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = resource;
        barrier.Transition.StateBefore = before;
        barrier.Transition.StateAfter = after;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        return barrier;
    }

    HRESULT createTexture(ID3D12Device* device) noexcept
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc = arrayDesc();
        desc.Width = desc.Height = arrayEdge_;
        D3D12_CLEAR_VALUE clear{};
        clear.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        clear.DepthStencil.Depth = 1.0f;
        clear.DepthStencil.Stencil = 0;
        const HRESULT hr = device->CreateCommittedResource(&heap,
            D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear,
            IID_PPV_ARGS(&texture_));
        if (FAILED(hr) || !texture_)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    HRESULT createHeap(ID3D12Device* device) noexcept
    {
        D3D12_DESCRIPTOR_HEAP_DESC dsvDesc{};
        dsvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        dsvDesc.NumDescriptors = kSlices;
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

    void createViews(ID3D12Device* device) noexcept
    {
        D3D12_CPU_DESCRIPTOR_HANDLE base =
            dsvHeap_->GetCPUDescriptorHandleForHeapStart();
        for (UINT i = 0; i < kSlices; ++i)
        {
            D3D12_CPU_DESCRIPTOR_HANDLE handle = base;
            handle.ptr += static_cast<SIZE_T>(dsvStride_ * i);
            D3D12_DEPTH_STENCIL_VIEW_DESC view{};
            view.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
            view.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
            view.Texture2DArray.MipSlice = 0;
            view.Texture2DArray.FirstArraySlice = i;
            view.Texture2DArray.ArraySize = 1;
            device->CreateDepthStencilView(texture_.Get(), &view, handle);
        }
    }

    HRESULT computeFootprints(ID3D12Device* device) noexcept
    {
        const D3D12_RESOURCE_DESC desc = arrayDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT placed[kSlices]{};
        UINT rows[kSlices]{};
        UINT64 rowBytes[kSlices]{};
        UINT64 totalBytes = 0;
        device->GetCopyableFootprints(&desc, 0, kSlices, 0, placed,
            rows, rowBytes, &totalBytes);
        for (unsigned i = 0; i < kSlices; ++i)
        {
            if (!Capture::validDepthFootprint(placed[i].Footprint,
                    rows[i]) ||
                (placed[i].Offset %
                    D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT) != 0)
            {
                return E_UNEXPECTED;
            }
            footprints_[i] = placed[i].Footprint;
        }
        if (totalBytes == 0 || totalBytes > kMaxReadbackBytes)
            return E_UNEXPECTED;
        return S_OK;
    }

    // Drops every owned resource and all bound state. The object
    // accepts no capture() until the next successful ensure().
    void invalidate() noexcept
    {
        texture_.Reset();
        dsvHeap_.Reset();
        for (unsigned i = 0; i < kSlices; ++i)
            footprints_[i] = D3D12_SUBRESOURCE_FOOTPRINT{};
        dsvStride_ = 0;
        device_ = nullptr;
        sized_ = false;
    }

    Microsoft::WRL::ComPtr<ID3D12Resource> texture_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dsvHeap_;
    D3D12_SUBRESOURCE_FOOTPRINT footprints_[kSlices]{};
    UINT dsvStride_ = 0;
    UINT arrayEdge_ = kEdge;
    ID3D12Device* device_ = nullptr;
    bool sized_ = false;
};

} // namespace r5::native
