#pragma once

// r5_native_transparent_cache.h — N7 M4 dx12-native transparent cache.
//
// Author: Muse Spark (Meta, Muse Code).
//
// Header-only, standalone unit. No PCH, no engine includes — only the real
// surface-asset headers (level_reflection.h, level_transparent.h), the
// Windows SDK, WRL and the C++ standard library. C++20, NOMINMAX,
// namespace r5::native. CPU-recorded D3D12 work only; no waits, no CPU or
// GPU readbacks, no exceptions escape.
//
// LevelLive owns one TransparentCache and one Upload per frame slot. Once
// per display frame, after the caller has retired its slot and BEFORE both
// views, the caller invokes begin() on the active slot, then registers
// cubes via cube() on the same active direct list (normals() needs no list:
// immutable UPLOAD buffers are filled once by a write-only map), then
// performs only lookups during the draws. Strong owners are kept by the
// cache (immutable shared_ptr, identity by live pointer); nothing is
// evicted or overwritten while resident, rehash validation runs on first
// miss only, and every new cube upload is recorded exactly once. No
// descriptors are created here; the sibling pass binds its own heaps.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "../../Include/level_reflection.h"
#include "../../Include/level_transparent.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#include "r5_native_fail.h"

namespace r5::native
{

class TransparentCache
{
public:
    static constexpr UINT kMaxNormals = 4096; // normal-set entries
    static constexpr UINT64 kMaxNormalsBytes = 256ULL << 20;
    static constexpr UINT kNormalStride = 12;
    static constexpr UINT kCubeFaces = 6;

    // Per-frame-slot staging for cube uploads. The caller retires the slot
    // before the next begin() for that slot, so staging buffers recorded
    // into one submission are never overwritten while in flight. Kept alive
    // by the caller until the referencing submission retires. Normal-set
    // buffers need no staging (UPLOAD heap, filled once at registration).
    struct Upload
    {
        Upload() = default;
        Upload(const Upload&) = delete;
        Upload& operator=(const Upload&) = delete;
        Upload(Upload&& other) noexcept { *this = std::move(other); }
        Upload& operator=(Upload&& other) noexcept
        {
            if (this != &other)
            {
                staging_ = std::move(other.staging_);
                other.staging_.clear();
            }
            return *this;
        }
        ~Upload() = default;

        void reset() noexcept { staging_.clear(); }

        // Number of retained staging resources.
        UINT64 count() const noexcept
        {
            return static_cast<UINT64>(staging_.size());
        }

    private:
        friend class TransparentCache;
        std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> staging_;
    };

    TransparentCache() = default;
    TransparentCache(const TransparentCache&) = delete;
    TransparentCache& operator=(const TransparentCache&) = delete;
    ~TransparentCache() = default;

    // Pins device/generation until reset() and resets the retired slot once
    // for both views. A second device or a different generation is rejected
    // until reset(). No descriptors are created.
    HRESULT begin(ID3D12Device* device, UINT32 generation, Upload& slot) noexcept
    {
        try
        {
            if (device == nullptr)
                return E_POINTER;
            if (generation == 0)
                return E_INVALIDARG;
            if (ready_)
            {
                if (device_ != device || generation_ != generation)
                    return R5_UNEXPECTED;
            }
            else
            {
                device_ = device;
                generation_ = generation;
                ready_ = true;
            }
            slot.reset();
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            return E_OUTOFMEMORY;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    HRESULT cube(ID3D12GraphicsCommandList* list, Upload& slot,
        const std::shared_ptr<const level_reflection::Cube>& source) noexcept
    {
        try
        {
            if (list == nullptr || source == nullptr)
                return E_POINTER;
            if (!ready_)
                return R5_UNEXPECTED;
            if (findCube(source.get()) != nullptr)
                return S_OK; // resident: no re-validation, no re-upload
            if (!level_reflection::validate(*source, true))
                return E_INVALIDARG;
            if (cubes_.size() >= level_reflection::maxCubes)
                return E_FAIL; // count overflow
            const UINT64 tightBytes =
                static_cast<UINT64>(source->bytes.size());
            if (tightBytes == 0 ||
                tightBytes > level_reflection::maxCubeBytes ||
                totalCubeBytes_ > level_reflection::maxCacheBytes - tightBytes)
                return E_FAIL;
            const DXGI_FORMAT format = toDxgi(source->format);
            if (format == DXGI_FORMAT_UNKNOWN)
                return E_INVALIDARG;

            const UINT levels = source->levels;
            const UINT numSubs = kCubeFaces * levels;
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            desc.Width = source->edge;
            desc.Height = source->edge;
            desc.DepthOrArraySize = kCubeFaces;
            desc.MipLevels = static_cast<UINT16>(levels);
            desc.Format = format;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;

            std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints;
            std::vector<UINT> rows;
            std::vector<UINT64> rowBytes;
            std::vector<UINT64> subEnds;
            std::vector<UINT64> tightOff;
            try
            {
                footprints.resize(numSubs);
                rows.resize(numSubs);
                rowBytes.resize(numSubs);
                subEnds.resize(numSubs);
                tightOff.resize(numSubs);
            }
            catch (const std::bad_alloc&)
            {
                return E_OUTOFMEMORY;
            }
            UINT64 transferBytes = 0;
            device_->GetCopyableFootprints(&desc, 0, numSubs, 0,
                footprints.data(), rows.data(), rowBytes.data(),
                &transferBytes);
            if (transferBytes == 0 || transferBytes == UINT64_MAX)
                return E_FAIL;

            // Validate every subresource against the real mip-major tight
            // chain (all six faces at each mip, in increasing mip order:
            // mip 0 of the six faces, then mip 1, and so on; D3D12
            // subresource is face*levels+mip) before touching any upload
            // memory.
            const bool compressed =
                level_texture::detail::formatCompressed(source->format);
            UINT64 tightOffset = 0;
            for (UINT m = 0; m < levels; ++m)
            {
                UINT32 w = source->edge >> m;
                if (w == 0)
                    w = 1;
                UINT32 expectedRow = 0, expectedRows = 0;
                if (!level_texture::layout(source->format, w, w,
                        expectedRow, expectedRows) ||
                    expectedRow == 0 || expectedRows == 0)
                    return E_INVALIDARG;
                const UINT64 mipBytes =
                    static_cast<UINT64>(expectedRow) * expectedRows;
                if (mipBytes > tightBytes - tightOffset ||
                    mipBytes > (tightBytes - tightOffset) / kCubeFaces)
                    return E_INVALIDARG;
                const UINT32 footprintW =
                    compressed ? ((w + 3u) & ~3u) : w;
                for (UINT f = 0; f < kCubeFaces; ++f)
                {
                    const UINT s = f * levels + m;
                    if (footprints[s].Footprint.Format != format ||
                        footprints[s].Footprint.Width != footprintW ||
                        footprints[s].Footprint.Height != footprintW ||
                        footprints[s].Footprint.Depth != 1 || rows[s] == 0 ||
                        rows[s] != expectedRows || rowBytes[s] != expectedRow ||
                        rowBytes[s] == 0 ||
                        footprints[s].Footprint.RowPitch < rowBytes[s] ||
                        (footprints[s].Footprint.RowPitch %
                            D3D12_TEXTURE_DATA_PITCH_ALIGNMENT) != 0)
                        return E_INVALIDARG;
                    if ((footprints[s].Offset %
                            D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT) != 0)
                        return E_INVALIDARG;
                    if (footprints[s].Offset > transferBytes)
                        return E_INVALIDARG;
                    const UINT64 rowExtent =
                        static_cast<UINT64>(rows[s] - 1) *
                            footprints[s].Footprint.RowPitch +
                        rowBytes[s];
                    if (rowExtent > transferBytes - footprints[s].Offset)
                        return E_INVALIDARG;
                    const UINT64 subEnd =
                        footprints[s].Offset + rowExtent;
                    for (UINT j = 0; j < s; ++j)
                    {
                        if (footprints[s].Offset < subEnds[j] &&
                            footprints[j].Offset < subEnd)
                            return E_INVALIDARG; // overlapping subresources
                    }
                    subEnds[s] = subEnd;
                    tightOff[s] =
                        tightOffset + static_cast<UINT64>(f) * mipBytes;
                }
                tightOffset += mipBytes * kCubeFaces;
            }
            if (tightOffset != tightBytes)
                return E_INVALIDARG;

            // Reserve all cache and staging space before recording: the
            // post-record push_backs below then cannot allocate, so a
            // failed call leaves no partial cache state behind.
            try
            {
                reserveOne(cubes_, static_cast<size_t>(
                    level_reflection::maxCubes));
                reserveOne(slot.staging_, static_cast<size_t>(
                    level_reflection::maxCubes));
            }
            catch (const std::bad_alloc&)
            {
                return E_OUTOFMEMORY;
            }

            // Stage owned strong refs before recording any copy; the
            // post-record moves into the reserved vectors are noexcept.
            // One dedicated staging buffer per cube, held by the retired
            // slot until its submission retires.
            Microsoft::WRL::ComPtr<ID3D12Resource> texture;
            Microsoft::WRL::ComPtr<ID3D12Resource> staging;
            D3D12_HEAP_PROPERTIES defaultHeap{};
            defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
            HRESULT hr = device_->CreateCommittedResource(&defaultHeap,
                D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                IID_PPV_ARGS(&texture));
            if (FAILED(hr))
                return hr;
            hr = createBuffer(D3D12_HEAP_TYPE_UPLOAD, transferBytes,
                D3D12_RESOURCE_STATE_GENERIC_READ, &staging);
            if (FAILED(hr))
                return hr;

            const D3D12_RANGE noRead{ 0, 0 }; // write-only fill
            void* cpu = nullptr;
            hr = staging->Map(0, &noRead, &cpu);
            if (FAILED(hr) || cpu == nullptr)
                return FAILED(hr) ? hr : E_FAIL;
            std::memset(cpu, 0, static_cast<size_t>(transferBytes));
            auto* base = static_cast<BYTE*>(cpu);
            for (UINT s = 0; s < numSubs; ++s)
            {
                const UINT64 offset = footprints[s].Offset;
                const UINT pitch = footprints[s].Footprint.RowPitch;
                const size_t tightRow = static_cast<size_t>(rowBytes[s]);
                for (UINT y = 0; y < rows[s]; ++y)
                {
                    std::memcpy(
                        base + static_cast<size_t>(offset) +
                            static_cast<size_t>(y) * pitch,
                        source->bytes.data() +
                            static_cast<size_t>(tightOff[s]) +
                            static_cast<size_t>(y) * tightRow,
                        tightRow);
                }
            }
            staging->Unmap(0, nullptr);

            for (UINT s = 0; s < numSubs; ++s)
            {
                D3D12_TEXTURE_COPY_LOCATION dst{};
                dst.pResource = texture.Get();
                dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                dst.SubresourceIndex = s;
                D3D12_TEXTURE_COPY_LOCATION src{};
                src.pResource = staging.Get();
                src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                src.PlacedFootprint = footprints[s];
                list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            }
            const D3D12_RESOURCE_BARRIER toReadable =
                transition(texture.Get(),
                    D3D12_RESOURCE_STATE_COPY_DEST,
                    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            list->ResourceBarrier(1, &toReadable);

            // No-fail publish: capacity is reserved above and every move
            // here is noexcept (shared_ptr/ComPtr ref traffic only), so
            // recording can never strand a texture or a staging buffer.
            CubeEntry entry;
            entry.source = source.get();
            entry.owner = source;
            entry.resource = texture;
            cubes_.push_back(std::move(entry));
            slot.staging_.push_back(std::move(staging));
            totalCubeBytes_ += tightBytes;
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            return E_OUTOFMEMORY;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    // Immutable normal-set vertex buffer: UPLOAD heap, GENERIC_READ, filled
    // once by a write-only map, so no command list and no staging slot are
    // needed. Stride is 12 bytes, one Normal per vertex.
    HRESULT normals(
        const std::shared_ptr<const level_transparent::Normals>& source) noexcept
    {
        static_assert(sizeof(level_transparent::Normal) == kNormalStride,
            "level_transparent::Normal must be 12 bytes");
        try
        {
            if (source == nullptr)
                return E_POINTER;
            if (!ready_)
                return R5_UNEXPECTED;
            if (findNormals(source.get()) != nullptr)
                return S_OK; // resident: no re-validation, no re-upload
            if (!level_transparent::validateNormals(
                    *source, source->rows.size(), true))
                return E_INVALIDARG;
            if (normals_.size() >= kMaxNormals)
                return E_FAIL; // count overflow
            if (source->rows.size() > UINT64_MAX / kNormalStride)
                return E_FAIL;
            const UINT64 byteSize = static_cast<UINT64>(
                source->rows.size()) * kNormalStride;
            if (byteSize == 0 || byteSize > kMaxNormalsBytes ||
                totalNormalsBytes_ > kMaxNormalsBytes - byteSize)
                return E_FAIL;

            // Reserve cache space before creating anything: the post-fill
            // push_back below then cannot allocate, so a failed call leaves
            // no partial cache state behind.
            try
            {
                reserveOne(normals_, static_cast<size_t>(kMaxNormals));
            }
            catch (const std::bad_alloc&)
            {
                return E_OUTOFMEMORY;
            }

            Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
            HRESULT hr = createBuffer(D3D12_HEAP_TYPE_UPLOAD, byteSize,
                D3D12_RESOURCE_STATE_GENERIC_READ, &buffer);
            if (FAILED(hr))
                return hr;

            const D3D12_RANGE noRead{ 0, 0 }; // write-only fill
            void* cpu = nullptr;
            hr = buffer->Map(0, &noRead, &cpu);
            if (FAILED(hr) || cpu == nullptr)
                return FAILED(hr) ? hr : E_FAIL;
            std::memcpy(cpu, source->rows.data(),
                static_cast<size_t>(byteSize));
            buffer->Unmap(0, nullptr);

            D3D12_VERTEX_BUFFER_VIEW vbv{};
            vbv.BufferLocation = buffer->GetGPUVirtualAddress();
            vbv.SizeInBytes = static_cast<UINT>(byteSize);
            vbv.StrideInBytes = kNormalStride;

            // No-fail publish: capacity is reserved above and every move
            // here is noexcept (shared_ptr/ComPtr ref traffic only), so a
            // failed call can never strand a buffer.
            NormalsEntry entry;
            entry.source = source.get();
            entry.owner = source;
            entry.resource = buffer;
            entry.view = vbv;
            normals_.push_back(std::move(entry));
            totalNormalsBytes_ += byteSize;
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            return E_OUTOFMEMORY;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    // Borrowed texture for one registered cube (no AddRef); the cache keeps
    // the strong owner until idle reset. Registered cubes only: this never
    // uploads, validates or mutates cache state.
    HRESULT lookup(const level_reflection::Cube* source,
        ID3D12Resource*& texture) const noexcept
    {
        if (source == nullptr)
            return E_POINTER;
        texture = nullptr;
        const CubeEntry* entry = findCube(source);
        if (entry == nullptr || !entry->resource)
            return E_INVALIDARG;
        texture = entry->resource.Get();
        return S_OK;
    }

    // Vertex buffer view for one registered normal set. Registered sets
    // only: this never uploads, validates or mutates cache state.
    HRESULT lookup(const level_transparent::Normals* source,
        D3D12_VERTEX_BUFFER_VIEW& vb) const noexcept
    {
        if (source == nullptr)
            return E_POINTER;
        const NormalsEntry* entry = findNormals(source);
        if (entry == nullptr)
            return E_INVALIDARG;
        vb = entry->view;
        return S_OK;
    }

    // Owned cube textures plus normal-set buffers (not staging).
    UINT64 count() const noexcept
    {
        return static_cast<UINT64>(cubes_.size() + normals_.size());
    }

    // Releases everything and unpins. Call only while the caller has
    // verified the queue is idle for this cache.
    void reset() noexcept
    {
        cubes_.clear();
        normals_.clear();
        device_ = nullptr;
        generation_ = 0;
        totalCubeBytes_ = 0;
        totalNormalsBytes_ = 0;
        ready_ = false;
    }

private:
    struct CubeEntry
    {
        const level_reflection::Cube* source = nullptr;
        std::shared_ptr<const level_reflection::Cube> owner;
        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
    };

    struct NormalsEntry
    {
        const level_transparent::Normals* source = nullptr;
        std::shared_ptr<const level_transparent::Normals> owner;
        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
        D3D12_VERTEX_BUFFER_VIEW view{};
    };

    static DXGI_FORMAT toDxgi(level_texture::Format format) noexcept
    {
        switch (format)
        {
        case level_texture::Format::BC1:
            return DXGI_FORMAT_BC1_UNORM;
        case level_texture::Format::BC2:
            return DXGI_FORMAT_BC2_UNORM;
        case level_texture::Format::BC3:
            return DXGI_FORMAT_BC3_UNORM;
        case level_texture::Format::RGBA8:
            return DXGI_FORMAT_R8G8B8A8_UNORM;
        case level_texture::Format::BGRA8:
            return DXGI_FORMAT_B8G8R8A8_UNORM;
        case level_texture::Format::BGRX8:
            return DXGI_FORMAT_B8G8R8X8_UNORM;
        default:
            return DXGI_FORMAT_UNKNOWN;
        }
    }

    // Geometric bounded pre-reservation: when the vector is full, grows
    // by ~1.5x clamped to the caller's hard limit, so the post-record
    // push_backs cannot allocate and therefore cannot fail. Throws
    // std::bad_alloc only; callers invoke it before recording anything.
    template <typename T>
    static void reserveOne(std::vector<T>& vec, size_t limit)
    {
        if (vec.size() == vec.capacity())
        {
            size_t want = vec.size() + vec.size() / 2 + 1;
            if (want <= vec.size())
                want = vec.size() + 1; // overflow guard
            if (want > limit)
                want = limit;
            vec.reserve(want);
        }
    }

    static D3D12_RESOURCE_BARRIER transition(ID3D12Resource* resource,
        D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) noexcept
    {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = resource;
        barrier.Transition.StateBefore = before;
        barrier.Transition.StateAfter = after;
        barrier.Transition.Subresource =
            D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        return barrier;
    }

    HRESULT createBuffer(D3D12_HEAP_TYPE heapType, UINT64 bytes,
        D3D12_RESOURCE_STATES state, ID3D12Resource** out)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = heapType;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = bytes;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        return device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
            &desc, state, nullptr, IID_PPV_ARGS(out));
    }

    const CubeEntry* findCube(
        const level_reflection::Cube* source) const noexcept
    {
        for (const CubeEntry& entry : cubes_)
        {
            if (entry.source == source)
                return &entry;
        }
        return nullptr;
    }

    const NormalsEntry* findNormals(
        const level_transparent::Normals* source) const noexcept
    {
        for (const NormalsEntry& entry : normals_)
        {
            if (entry.source == source)
                return &entry;
        }
        return nullptr;
    }

    std::vector<CubeEntry> cubes_;
    std::vector<NormalsEntry> normals_;
    ID3D12Device* device_ = nullptr; // creating device; non-owned
    UINT32 generation_ = 0;
    UINT64 totalCubeBytes_ = 0;
    UINT64 totalNormalsBytes_ = 0;
    bool ready_ = false;
};

} // namespace r5::native
