#pragma once

// r5_native_models.h — N7 M1 deferred-only animated model cache (Worker A).
//
// Author: Muse Spark (Meta, T3 Code).
// N7 M4 water borrowed-image accessor by DeepSeek V4.1 Flash (OpenCode Go).
//
// Header-only, standalone unit. No PCH, no engine includes — only the real
// surface-asset header (level_model_assets.h), the Windows SDK, WRL and the
// C++ standard library. C++20, NOMINMAX, namespace r5::native. CPU-recorded
// D3D12 work only; no waits, no CPU or GPU readbacks, no exceptions escape.
//
// LevelLive owns one ModelCache and one Upload per frame slot. Once per
// deferred display frame, after the caller has retired its slot and BEFORE
// both the PiP and the main passes, the caller invokes begin() on the active
// list's slot, then registers geometry and images via geometry()/image() on
// the same active direct list that later draws, then performs only lookups
// during the draws. The same queue guarantees first-use state for the later
// slots: images keep their COPY_DEST entry state with no transitions, while
// vertex buffers are created in COMMON (a COPY_DEST initial state is ignored
// with debug warning 1328) and record an explicit COMMON -> COPY_DEST
// promotion before the copy. Strong owners are kept by the cache (immutable shared_ptr,
// identity by live pointer); nothing is evicted or overwritten while
// resident, validateGeometry/Image(true) runs on first miss only, and every
// new image/geometry upload is recorded exactly once. The sibling pass binds
// its existing static sampler heap; this cache owns one fixed shader-visible
// CBV_SRV_UAV heap holding one SRV per image (capacity 512) plus six separate
// position-SRV slots at the tail, one per (frame slot 0..2, target 0..1).
// N7 M4 particle position SRVs by DeepSeek V4.1 Flash (OpenCode, T3 Code).

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "../../Include/level_model_assets.h"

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
#include "../../Include/r5_timing.h"

namespace r5::native
{

class ModelCache
{
public:
    static constexpr UINT kHeapSize = level_model_surface::maxImages; // image SRV capacity
    static constexpr UINT kPositionFrameSlots = 3;
    static constexpr UINT kPositionTargets = 2;
    static constexpr UINT kPositionSlots =
        kPositionFrameSlots * kPositionTargets;
    static constexpr UINT kTotalDescriptors = kHeapSize + kPositionSlots;

    // Per-frame-slot staging pair. The caller retires the slot before the
    // next begin() for that slot, so staging buffers recorded into one
    // submission are never overwritten while in flight. Kept alive by the
    // caller until the referencing submission retires.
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
        friend class ModelCache;
        std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> staging_;
    };

    ModelCache() = default;
    ModelCache(const ModelCache&) = delete;
    ModelCache& operator=(const ModelCache&) = delete;
    ~ModelCache() = default;

    // Pins device/generation until reset() and resets only slot. Creates the
    // fixed 512-descriptor shader-visible heap on first call. A second
    // device or a different generation is rejected until reset().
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
                D3D12_DESCRIPTOR_HEAP_DESC heap{};
                heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
                heap.NumDescriptors = kTotalDescriptors;
                heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
                HRESULT hr = device->CreateDescriptorHeap(
                    &heap, IID_PPV_ARGS(&heap_));
                if (FAILED(hr))
                    return hr;
                srvStride_ = device->GetDescriptorHandleIncrementSize(
                    D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
                if (srvStride_ == 0)
                {
                    heap_.Reset();
                    return E_FAIL;
                }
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

    HRESULT image(ID3D12GraphicsCommandList* list, Upload& slot,
        const std::shared_ptr<const level_model_surface::Image>& source) noexcept
    {
        try
        {
            if (list == nullptr || source == nullptr)
                return E_POINTER;
            if (!ready_)
                return R5_UNEXPECTED;
            if (findImage(source.get()) != nullptr)
                return S_OK; // resident: no re-validation, no re-upload
            r5_timing::Span span("model_image_upload");
            if (!level_model_surface::validateImage(*source, true))
                return E_INVALIDARG;
            if (images_.size() >= level_model_surface::maxImages ||
                images_.size() >= kHeapSize)
                return E_FAIL; // heap slot / count overflow
            const UINT64 tightBytes =
                static_cast<UINT64>(source->bytes.size());
            if (tightBytes == 0 ||
                tightBytes > level_model_surface::maxImageBytes ||
                totalImageBytes_ > level_model_surface::maxTextureBytes - tightBytes)
                return E_FAIL;
            const DXGI_FORMAT format = toDxgi(source->format);
            if (format == DXGI_FORMAT_UNKNOWN)
                return E_INVALIDARG;

            const UINT16 levels = static_cast<UINT16>(source->levels);
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            desc.Width = source->width;
            desc.Height = source->height;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = levels;
            desc.Format = format;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;

            std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints;
            std::vector<UINT> rows;
            std::vector<UINT64> rowBytes;
            std::vector<UINT64> subEnds;
            try
            {
                footprints.resize(levels);
                rows.resize(levels);
                rowBytes.resize(levels);
                subEnds.resize(levels);
            }
            catch (const std::bad_alloc&)
            {
                return E_OUTOFMEMORY;
            }
            UINT64 transferBytes = 0;
            device_->GetCopyableFootprints(&desc, 0, levels, 0,
                footprints.data(), rows.data(), rowBytes.data(),
                &transferBytes);
            if (transferBytes == 0 || transferBytes == UINT64_MAX)
                return E_FAIL;

            // Conservative transfer bound derived from the tight chain:
            // per mip, the 256-aligned tight row pitch times the row
            // count, plus one 512-byte placement pad per mip for
            // subresource offset rounding. Every multiply and add is
            // overflow-checked. A tightBytes multiple cannot bound this:
            // padding dominates small BC tails (BC1 8x8..1x1 is 56 tight
            // bytes against 1544 padded) and thin images.
            {
                UINT64 bound = 0;
                UINT32 bw = source->width, bh = source->height;
                bool boundOk = true;
                for (UINT i = 0; i < levels; ++i)
                {
                    UINT32 tightRow = 0, tightRows = 0;
                    if (!level_texture::layout(source->format, bw, bh,
                            tightRow, tightRows) ||
                        tightRow == 0 || tightRows == 0)
                    {
                        boundOk = false;
                        break;
                    }
                    const UINT64 alignedPitch =
                        (static_cast<UINT64>(tightRow) +
                            (D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1)) &
                        ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
                    if (alignedPitch > UINT64_MAX / tightRows)
                    {
                        boundOk = false;
                        break;
                    }
                    const UINT64 mipBound = alignedPitch * tightRows;
                    if (mipBound > UINT64_MAX -
                            (D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT - 1))
                    {
                        boundOk = false;
                        break;
                    }
                    const UINT64 padded = mipBound +
                        (D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT - 1);
                    if (padded > UINT64_MAX - bound)
                    {
                        boundOk = false;
                        break;
                    }
                    bound += padded;
                    bw = bw > 1u ? bw >> 1 : 1u;
                    bh = bh > 1u ? bh >> 1 : 1u;
                }
                if (!boundOk)
                    return E_INVALIDARG;
                if (transferBytes > bound)
                    return E_FAIL;
            }

            // Validate every mip (small BC mips included) against the real
            // tight layout before touching any upload memory.
            UINT64 tightOffset = 0;
            UINT32 w = source->width, h = source->height;
            for (UINT i = 0; i < levels; ++i)
            {
                UINT32 expectedRow = 0, expectedRows = 0;
                const bool compressed =
                    level_texture::detail::formatCompressed(source->format);
                const UINT32 footprintW =
                    compressed ? ((w + 3u) & ~3u) : w;
                const UINT32 footprintH =
                    compressed ? ((h + 3u) & ~3u) : h;
                if (!level_texture::layout(
                        source->format, w, h, expectedRow, expectedRows) ||
                    footprints[i].Footprint.Format != format ||
                    footprints[i].Footprint.Width != footprintW ||
                    footprints[i].Footprint.Height != footprintH ||
                    footprints[i].Footprint.Depth != 1 || rows[i] == 0 ||
                    rows[i] != expectedRows || rowBytes[i] != expectedRow ||
                    rowBytes[i] == 0 ||
                    footprints[i].Footprint.RowPitch < rowBytes[i] ||
                    (footprints[i].Footprint.RowPitch %
                        D3D12_TEXTURE_DATA_PITCH_ALIGNMENT) != 0)
                    return E_INVALIDARG;
                if ((footprints[i].Offset %
                        D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT) != 0)
                    return E_INVALIDARG;
                if (footprints[i].Offset > transferBytes)
                    return E_INVALIDARG;
                const UINT64 rowExtent = static_cast<UINT64>(rows[i] - 1) *
                        footprints[i].Footprint.RowPitch +
                    rowBytes[i];
                if (rowExtent > transferBytes - footprints[i].Offset)
                    return E_INVALIDARG;
                const UINT64 subEnd =
                    footprints[i].Offset + rowExtent;
                for (UINT j = 0; j < i; ++j)
                {
                    if (footprints[i].Offset < subEnds[j] &&
                        footprints[j].Offset < subEnd)
                        return E_INVALIDARG; // overlapping subresources
                }
                subEnds[i] = subEnd;
                const UINT64 mipBytes =
                    static_cast<UINT64>(expectedRow) * expectedRows;
                if (mipBytes > tightBytes - tightOffset)
                    return E_INVALIDARG;
                tightOffset += mipBytes;
                w = w > 1u ? w >> 1 : 1u;
                h = h > 1u ? h >> 1 : 1u;
            }
            if (tightOffset != tightBytes)
                return E_INVALIDARG;

            // Reserve all cache and staging space before recording: the
            // post-record push_backs below then cannot allocate, so a
            // failed call leaves no partial cache state behind.
            try
            {
                reserveOne(images_, static_cast<size_t>(
                    level_model_surface::maxImages < kHeapSize
                        ? level_model_surface::maxImages
                        : kHeapSize));
                reserveOne(slot.staging_, static_cast<size_t>(
                    level_model_surface::maxImages) +
                    level_model_surface::maxGeometries);
            }
            catch (const std::bad_alloc&)
            {
                return E_OUTOFMEMORY;
            }

            // Stage owned strong refs before recording any copy; the
            // post-record moves into the reserved vectors are noexcept.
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

            const D3D12_RANGE noRead{ 0, 0 };
            void* cpu = nullptr;
            hr = staging->Map(0, &noRead, &cpu);
            if (FAILED(hr) || cpu == nullptr)
                return FAILED(hr) ? hr : E_FAIL;
            std::memset(cpu, 0, static_cast<size_t>(transferBytes));
            auto* base = static_cast<BYTE*>(cpu);
            tightOffset = 0;
            for (UINT i = 0; i < levels; ++i)
            {
                const UINT64 offset = footprints[i].Offset;
                const UINT pitch = footprints[i].Footprint.RowPitch;
                const size_t tightRow = static_cast<size_t>(rowBytes[i]);
                for (UINT y = 0; y < rows[i]; ++y)
                {
                    std::memcpy(
                        base + static_cast<size_t>(offset) +
                            static_cast<size_t>(y) * pitch,
                        source->bytes.data() +
                            static_cast<size_t>(tightOffset) +
                            static_cast<size_t>(y) * tightRow,
                        tightRow);
                }
                tightOffset += static_cast<UINT64>(rowBytes[i]) * rows[i];
            }
            staging->Unmap(0, nullptr);

            for (UINT i = 0; i < levels; ++i)
            {
                D3D12_TEXTURE_COPY_LOCATION dst{};
                dst.pResource = texture.Get();
                dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                dst.SubresourceIndex = i;
                D3D12_TEXTURE_COPY_LOCATION src{};
                src.pResource = staging.Get();
                src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                src.PlacedFootprint = footprints[i];
                list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            }
            const D3D12_RESOURCE_BARRIER toReadable =
                transition(texture.Get(),
                    D3D12_RESOURCE_STATE_COPY_DEST,
                    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            list->ResourceBarrier(1, &toReadable);

            // Heap slots are written once only, at the next free index.
            const UINT heapSlot = static_cast<UINT>(images_.size());
            D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
            srv.Format = format;
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srv.Shader4ComponentMapping =
                D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srv.Texture2D.MostDetailedMip = 0;
            srv.Texture2D.MipLevels = levels;
            D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle =
                heap_->GetCPUDescriptorHandleForHeapStart();
            cpuHandle.ptr += static_cast<SIZE_T>(heapSlot) * srvStride_;
            device_->CreateShaderResourceView(texture.Get(), &srv, cpuHandle);
            D3D12_GPU_DESCRIPTOR_HANDLE gpuHandle =
                heap_->GetGPUDescriptorHandleForHeapStart();
            gpuHandle.ptr += static_cast<UINT64>(heapSlot) * srvStride_;

            // No-fail publish: capacity is reserved above and every move
            // here is noexcept (shared_ptr/ComPtr ref traffic only), so
            // recording can never strand a texture or a heap slot.
            ImageEntry entry;
            entry.source = source.get();
            entry.owner = source;
            entry.resource = texture;
            entry.gpu = gpuHandle;
            images_.push_back(std::move(entry));
            slot.staging_.push_back(std::move(staging));
            totalImageBytes_ += tightBytes;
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

    HRESULT geometry(ID3D12GraphicsCommandList* list, Upload& slot,
        const std::shared_ptr<const level_model_surface::Geometry>& source) noexcept
    {
        try
        {
            if (list == nullptr || source == nullptr)
                return E_POINTER;
            if (!ready_)
                return R5_UNEXPECTED;
            if (findGeometry(source.get()) != nullptr)
                return S_OK; // resident: no re-validation, no re-upload
            r5_timing::Span span("model_geometry_upload");
            if (!level_model_surface::validateGeometry(*source, true))
                return E_INVALIDARG;
            if (geometries_.size() >= level_model_surface::maxGeometries)
                return E_FAIL; // count overflow
            const UINT64 byteSize = static_cast<UINT64>(
                                        source->vertices.size()) *
                sizeof(level_model_surface::Vertex);
            if (byteSize == 0 ||
                byteSize > level_model_surface::maxGeometryBytes ||
                totalGeometryBytes_ >
                    level_model_surface::maxGeometryBytes - byteSize)
                return E_FAIL;

            // Reserve all cache and staging space before recording: the
            // post-record push_backs below then cannot allocate, so a
            // failed call leaves no partial cache state behind.
            try
            {
                reserveOne(geometries_, static_cast<size_t>(
                    level_model_surface::maxGeometries));
                reserveOne(slot.staging_, static_cast<size_t>(
                    level_model_surface::maxImages) +
                    level_model_surface::maxGeometries);
            }
            catch (const std::bad_alloc&)
            {
                return E_OUTOFMEMORY;
            }

            // Stage owned strong refs before recording any copy; the
            // post-record moves into the reserved vectors are noexcept.
            Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
            Microsoft::WRL::ComPtr<ID3D12Resource> staging;
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width = byteSize;
            desc.Height = 1;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.Format = DXGI_FORMAT_UNKNOWN;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            D3D12_HEAP_PROPERTIES defaultHeap{};
            defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
            // Buffers start in COMMON: the runtime ignores a COPY_DEST
            // initial state for buffers (debug warning 1328), so the
            // COMMON -> COPY_DEST promotion is recorded explicitly below.
            // Textures keep their COPY_DEST initial state.
            HRESULT hr = device_->CreateCommittedResource(&defaultHeap,
                D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_COMMON, nullptr,
                IID_PPV_ARGS(&buffer));
            if (FAILED(hr))
                return hr;
            hr = createBuffer(D3D12_HEAP_TYPE_UPLOAD, byteSize,
                D3D12_RESOURCE_STATE_GENERIC_READ, &staging);
            if (FAILED(hr))
                return hr;

            const D3D12_RANGE noRead{ 0, 0 };
            void* cpu = nullptr;
            hr = staging->Map(0, &noRead, &cpu);
            if (FAILED(hr) || cpu == nullptr)
                return FAILED(hr) ? hr : E_FAIL;
            std::memcpy(cpu, source->vertices.data(),
                static_cast<size_t>(byteSize));
            staging->Unmap(0, nullptr);

            const D3D12_RESOURCE_BARRIER toCopy = transition(buffer.Get(),
                D3D12_RESOURCE_STATE_COMMON,
                D3D12_RESOURCE_STATE_COPY_DEST);
            list->ResourceBarrier(1, &toCopy);
            list->CopyBufferRegion(buffer.Get(), 0, staging.Get(), 0,
                byteSize);
            const D3D12_RESOURCE_BARRIER toReadable = transition(buffer.Get(),
                D3D12_RESOURCE_STATE_COPY_DEST,
                D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
            list->ResourceBarrier(1, &toReadable);

            D3D12_VERTEX_BUFFER_VIEW vbv{};
            vbv.BufferLocation = buffer->GetGPUVirtualAddress();
            vbv.SizeInBytes = static_cast<UINT>(byteSize);
            vbv.StrideInBytes = sizeof(level_model_surface::Vertex);

            // No-fail publish: capacity is reserved above and every move
            // here is noexcept (shared_ptr/ComPtr ref traffic only), so
            // recording can never strand a buffer.
            GeometryEntry entry;
            entry.source = source.get();
            entry.owner = source;
            entry.resource = buffer;
            entry.view = vbv;
            geometries_.push_back(std::move(entry));
            slot.staging_.push_back(std::move(staging));
            totalGeometryBytes_ += byteSize;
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

    ID3D12DescriptorHeap* heap() const noexcept { return heap_.Get(); }

    // Creates (or overwrites after the slot retired) one of six tail SRVs
    // for the deferred Position plane of one (frame slot index, target).
    // The texture stays owned by the caller; the caller must not overwrite
    // this descriptor while the submission that references it is in flight.
    HRESULT position(ID3D12Resource* texture, UINT frameSlot, UINT targetIndex,
        D3D12_GPU_DESCRIPTOR_HANDLE& out) noexcept
    {
        try
        {
            if (!ready_ || !heap_ || srvStride_ == 0)
                return R5_UNEXPECTED;
            if (texture == nullptr)
                return E_POINTER;
            if (frameSlot >= kPositionFrameSlots ||
                targetIndex >= kPositionTargets)
            {
                return E_INVALIDARG;
            }
            const D3D12_RESOURCE_DESC desc = texture->GetDesc();
            if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
                desc.Width == 0 || desc.Height == 0 ||
                desc.DepthOrArraySize != 1 || desc.MipLevels != 1 ||
                desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT ||
                desc.SampleDesc.Count != 1 || desc.SampleDesc.Quality != 0 ||
                (desc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
            {
                return E_INVALIDARG;
            }
            const UINT slot = kHeapSize +
                frameSlot * kPositionTargets + targetIndex;
            if (slot >= kTotalDescriptors)
                return R5_UNEXPECTED;
            D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
            srv.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srv.Shader4ComponentMapping =
                D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srv.Texture2D.MostDetailedMip = 0;
            srv.Texture2D.MipLevels = 1;
            D3D12_CPU_DESCRIPTOR_HANDLE cpu =
                heap_->GetCPUDescriptorHandleForHeapStart();
            cpu.ptr += static_cast<SIZE_T>(slot) * srvStride_;
            device_->CreateShaderResourceView(texture, &srv, cpu);
            D3D12_GPU_DESCRIPTOR_HANDLE gpu =
                heap_->GetGPUDescriptorHandleForHeapStart();
            gpu.ptr += static_cast<UINT64>(slot) * srvStride_;
            out = gpu;
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    HRESULT lookup(const level_model_surface::Image* source,
        D3D12_GPU_DESCRIPTOR_HANDLE& out) const
    {
        if (source == nullptr)
            return E_POINTER;
        const ImageEntry* entry = findImage(source);
        if (entry == nullptr)
            return E_INVALIDARG;
        out = entry->gpu;
        return S_OK;
    }

    // Borrowed resource for one registered image (no AddRef); the cache
    // keeps the strong owner until idle reset. Registered images only:
    // this never uploads, validates or mutates cache state.
    HRESULT borrow(const level_model_surface::Image* source,
        ID3D12Resource** out) const noexcept
    {
        if (source == nullptr || out == nullptr)
            return E_POINTER;
        *out = nullptr;
        const ImageEntry* entry = findImage(source);
        if (entry == nullptr || !entry->resource)
            return E_INVALIDARG;
        *out = entry->resource.Get();
        return S_OK;
    }

    HRESULT lookup(const level_model_surface::Geometry* source,
        D3D12_VERTEX_BUFFER_VIEW& out) const
    {
        if (source == nullptr)
            return E_POINTER;
        const GeometryEntry* entry = findGeometry(source);
        if (entry == nullptr)
            return E_INVALIDARG;
        out = entry->view;
        return S_OK;
    }

    // Owned geometry plus image resources (not heap memory or staging).
    UINT64 count() const noexcept
    {
        return static_cast<UINT64>(images_.size() + geometries_.size());
    }

    // Releases everything and unpins. Call only while the caller has
    // verified the queue is idle for this cache.
    void reset() noexcept
    {
        images_.clear();
        geometries_.clear();
        heap_.Reset();
        device_ = nullptr;
        generation_ = 0;
        srvStride_ = 0;
        totalImageBytes_ = 0;
        totalGeometryBytes_ = 0;
        ready_ = false;
    }

private:
    struct ImageEntry
    {
        const level_model_surface::Image* source = nullptr;
        std::shared_ptr<const level_model_surface::Image> owner;
        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
        D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
    };

    struct GeometryEntry
    {
        const level_model_surface::Geometry* source = nullptr;
        std::shared_ptr<const level_model_surface::Geometry> owner;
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

    const ImageEntry* findImage(
        const level_model_surface::Image* source) const noexcept
    {
        for (const ImageEntry& entry : images_)
        {
            if (entry.source == source)
                return &entry;
        }
        return nullptr;
    }

    const GeometryEntry* findGeometry(
        const level_model_surface::Geometry* source) const noexcept
    {
        for (const GeometryEntry& entry : geometries_)
        {
            if (entry.source == source)
                return &entry;
        }
        return nullptr;
    }

    std::vector<ImageEntry> images_;
    std::vector<GeometryEntry> geometries_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
    ID3D12Device* device_ = nullptr; // creating device; non-owned
    UINT32 generation_ = 0;
    UINT srvStride_ = 0;
    UINT64 totalImageBytes_ = 0;
    UINT64 totalGeometryBytes_ = 0;
    bool ready_ = false;
};

} // namespace r5::native
