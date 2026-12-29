#pragma once

// r5_native_meadow.h — N7 native meadow grass pass.
//
// Standalone header-only unit. Only the Windows SDK, WRL, the C++ standard
// library, the portable level_meadow contract, the level view (whose meadow
// stream is appended by a sibling), the resident ModelCache, the level
// texture tables and the sibling MeadowPipeline
// (r5_native_meadow_pipeline.h, which itself includes level_meadow_shader.h)
// are used. C++20, NOMINMAX, namespace r5::native. CPU-recorded D3D12 work
// only: no submits, no waits, no D3D11, no readbacks; no exceptions escape;
// no global state; no frame arena.
//
// One MeadowPass owns one MeadowPipeline, prepared lazily on the first
// non-empty record() and released by reset() while the queue is idle. It
// also owns the baked quad index buffer and the immutable grass geometry
// VB/IB cache: UPLOAD-heap resources written once via a {0, 0} Map, keyed
// by live mesh pointer with a strong shared_ptr owner per entry. Meshes are
// inspect-validated once on first registration; later records only
// fast-validate. The cache is bounded (at most 64 unique meshes and 256 MiB
// of VB/IB bytes); exceeding either bound reports E_OUTOFMEMORY. Device and
// meadow generation pin on the first validated record; a different device
// or generation reports E_UNEXPECTED. COM owners stay alive across every
// failure: record() never releases pass or target resources, only reset()
// (called while idle) does.
//
// Target is per retired view only: default constructible, nothrow movable,
// never copied. It owns a shader-visible SRV heap (grow-only, two entries
// per staged draw — t0 base then t1 hemi, or the base fallback for grass —
// plus one trailing wind entry) and one reusable UPLOAD buffer holding the
// 1024-aligned Constants block (800 bytes) followed by the 1024-aligned
// LodVertex stream and the 1024-aligned Instance stream, persistently
// mapped. Target::reset() releases everything; count() reports the owned
// GPU resources (heap plus upload buffer); invalidate() clears stale output
// only (the sampled receipt); issued() reads the sampled receipt (empty
// when unsampled).
//
// record() validates the active generation with
// level_meadow::validate(view.meadow, false), then draws the validated
// stream: every LOD quad group first (one instanced draw of one instance
// over the baked quad index buffer with correct R4 quad index ordering),
// then every grass batch instanced. Per draw it binds pipeline, root
// signature, heaps, the b0 constants view, the b1 draw id dword, the t0/t1
// base/hemi (or base fallback) tables, the t2 wind waves table and the s0
// level sampler table, plus input assembly, viewport/scissor from
// view.width/height and the three RTVs with the DSV. Images come from the
// caller's ModelCache through its borrowed lookup like water (explicit
// correctly typed all-mip 2D SRVs, valid t1 fallback on grass); the wind
// SRV reuses the textureLookup(view.shadows.wind.image) descriptor that is
// already PIXEL|NON_PIXEL, with no transition; the sampler is the real
// level sampler heap start via textureTables like Forward. An active but
// empty stream needs no heap and records no commands. invalidate() runs
// before each new record so no stale receipt survives.
//
// Sampled only: after each actual DrawIndexedInstanced exactly 12 words
// are appended, with no headers: drawId, object (UINT_MAX for LOD),
// vertices, indices, instanceCount (1 for LOD), 0, the LE64 FNV-1a hash of
// the tight LodVertex bytes (or the tight Instance bytes), the LE64
// meshHash (0 for LOD) and the LE64 baseHash. LOD draws use drawId
// 0x50000000|zeroBasedLodOrdinal, grass draws
// 0x40000000|zeroBasedGrassBatchOrdinal.
//
// Failure model: null device/list/rtvs pointers report E_POINTER; an
// inactive stream, a failed validate, zero or oversized dimensions, a
// missing or zero RTV/DSV, a non-finite frame word or an inspect/bounds
// failure on a newly registered mesh report E_INVALIDARG; a device or
// generation mismatch, a missing pipeline root or a missing resident asset
// report E_UNEXPECTED; allocation exhaustion reports E_OUTOFMEMORY or
// propagates; anything else propagates from the failing call. The issued
// receipt is empty after every failure.
//
// Author: Muse Spark 1.3 (Meta, T3 Code)

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <utility>
#include <vector>

#include "../../Include/level_meadow.h"
#include "../../Include/level_view.h"
#include "r5_native_meadow_pipeline.h"
#include "r5_native_models.h"
#include "r5_native_textures.h"

#include "r5_native_fail.h"

namespace r5::native
{

class MeadowPass
{
public:
    // Appended words per sampled draw; see the file contract above.
    static constexpr std::uint32_t kReceiptWords = 12;
    // Draw id bases: LOD quads then grass batches, ordinals zero-based.
    static constexpr std::uint32_t kLodDrawId = 0x50000000u;
    static constexpr std::uint32_t kGrassDrawId = 0x40000000u;
    // Immutable mesh cache bounds: unique pointers and VB/IB bytes.
    static constexpr std::size_t kMaxMeshes = 64;
    static constexpr std::uint64_t kMaxMeshBytes = 256ull * 1024ull * 1024ull;
    // Every region of the target upload starts at a multiple of this.
    static constexpr std::uint64_t kUploadAlign = 1024;
    static_assert(sizeof(level_meadow_shader::Constants) == 800,
        "meadow constants must stay 800 bytes");
    static_assert(sizeof(level_meadow_shader::Constants) <= kUploadAlign,
        "meadow constants must fit one aligned upload slot");
    static_assert(sizeof(level_meadow::LodVertex) == 76,
        "meadow LodVertex must stay 76 bytes");
    static_assert(sizeof(level_meadow::Instance) == 80,
        "meadow Instance must stay 80 bytes");
    static_assert(sizeof(level_meadow::Vertex) == 24,
        "meadow Vertex must stay 24 bytes");

    class Target
    {
    public:
        Target() = default;
        Target(const Target&) = delete;
        Target& operator=(const Target&) = delete;
        Target(Target&& other) noexcept
        {
            *this = std::move(other);
        }
        Target& operator=(Target&& other) noexcept
        {
            if (this != &other)
            {
                releaseResources();
                heap_ = std::move(other.heap_);
                upload_ = std::move(other.upload_);
                uploadCpu_ = other.uploadCpu_;
                uploadGpu_ = other.uploadGpu_;
                uploadSize_ = other.uploadSize_;
                device_ = other.device_;
                heapStride_ = other.heapStride_;
                heapCapacity_ = other.heapCapacity_;
                issued_ = std::move(other.issued_);
                other.uploadCpu_ = nullptr;
                other.uploadGpu_ = 0;
                other.uploadSize_ = 0;
                other.device_ = nullptr;
                other.heapStride_ = 0;
                other.heapCapacity_ = 0;
                other.issued_.clear();
            }
            return *this;
        }
        ~Target() = default;

        // Releases the SRV heap and the upload buffer. Call only while the
        // queue is idle for this instance. Idempotent.
        void reset() noexcept
        {
            releaseResources();
            issued_.clear();
            device_ = nullptr;
        }

        // Clears stale output only: the sampled receipt. Heap, upload
        // buffer and the creating device are kept.
        void invalidate() noexcept
        {
            issued_.clear();
        }

        // Owned GPU resources: the shader-visible SRV heap plus the
        // persistently mapped upload buffer.
        UINT64 count() const noexcept
        {
            return (heap_ ? 1ull : 0ull) + (upload_ ? 1ull : 0ull);
        }

        const std::vector<std::uint32_t>& issued() const noexcept
        {
            return issued_;
        }

    private:
        friend class MeadowPass;

        void releaseResources() noexcept
        {
            if (upload_ && uploadCpu_ != nullptr)
            {
                upload_->Unmap(0, nullptr);
                uploadCpu_ = nullptr;
            }
            upload_.Reset();
            uploadGpu_ = 0;
            uploadSize_ = 0;
            heap_.Reset();
            heapStride_ = 0;
            heapCapacity_ = 0;
        }

        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
        Microsoft::WRL::ComPtr<ID3D12Resource> upload_;
        void* uploadCpu_ = nullptr;
        D3D12_GPU_VIRTUAL_ADDRESS uploadGpu_ = 0;
        UINT64 uploadSize_ = 0;
        ID3D12Device* device_ = nullptr; // creating device; non-owned
        UINT heapStride_ = 0;
        UINT heapCapacity_ = 0; // descriptors currently committed
        std::vector<std::uint32_t> issued_;
    };

    MeadowPass() = default;
    MeadowPass(const MeadowPass&) = delete;
    MeadowPass& operator=(const MeadowPass&) = delete;
    MeadowPass(MeadowPass&&) noexcept = default;
    MeadowPass& operator=(MeadowPass&&) noexcept = default;
    ~MeadowPass() = default;

    // Releases the pipeline, the baked quad index buffer and every cached
    // mesh. Call only while the queue is idle for this instance.
    // Idempotent.
    void reset() noexcept
    {
        meshes_.clear();
        meshBytes_ = 0;
        quadIb_.Reset();
        pipeline_.reset();
        device_ = nullptr;
        generation_ = 0;
        pinned_ = false;
    }

    // Owned GPU resources for the baked quad IB and the cached meshes: one
    // for the quad IB plus two (VB and IB) per cached mesh entry.
    UINT64 count() const noexcept
    {
        UINT64 resources = quadIb_ ? 1ull : 0ull;
        for (const MeshEntry& entry : meshes_)
            resources += (entry.vb ? 1ull : 0ull) + (entry.ib ? 1ull : 0ull);
        return resources;
    }

    // Repeats the grass draws of the last record() on this target with the
    // caller's pipeline, which reads the meadow constants at b0. The upload
    // buffer still holds them and the instances. Nothing is drawn for an
    // empty stream; drawn counts the batches.
    HRESULT drawGrass(ID3D12GraphicsCommandList* list, const Target& target,
        const level_meadow::Stream& meadow, UINT constantsSlot, UINT& drawn) const
    {
        drawn = 0;
        if (!meadow.active || meadow.batches.empty())
            return S_OK;
        if (list == nullptr || !target.upload_ || target.uploadGpu_ == 0)
            return R5_UNEXPECTED;
        UINT64 lodVerts = 0;
        for (const level_meadow::Lod& lod : meadow.lods)
            lodVerts += lod.vertices.size();
        UINT64 instance = target.uploadGpu_ + alignUp(kUploadAlign +
            lodVerts * sizeof(level_meadow::LodVertex), kUploadAlign);
        list->SetGraphicsRootConstantBufferView(constantsSlot, target.uploadGpu_);
        for (const level_meadow::Grass& batch : meadow.batches)
        {
            const MeshEntry* entry = findMesh(batch.mesh.get());
            if (entry == nullptr || !entry->vb || !entry->ib)
                return R5_UNEXPECTED;
            const UINT bytes = static_cast<UINT>(batch.instances.size() *
                sizeof(level_meadow::Instance));
            const D3D12_VERTEX_BUFFER_VIEW vbs[2] = {
                {entry->vb->GetGPUVirtualAddress(),
                    entry->vertices * static_cast<UINT>(sizeof(level_meadow::Vertex)),
                    static_cast<UINT>(sizeof(level_meadow::Vertex))},
                {instance, bytes, static_cast<UINT>(sizeof(level_meadow::Instance))}};
            const D3D12_INDEX_BUFFER_VIEW ib{entry->ib->GetGPUVirtualAddress(),
                entry->indices * static_cast<UINT>(sizeof(std::uint16_t)), DXGI_FORMAT_R16_UINT};
            list->IASetVertexBuffers(0, 2, vbs);
            list->IASetIndexBuffer(&ib);
            list->DrawIndexedInstanced(entry->indices,
                static_cast<UINT>(batch.instances.size()), 0, 0, 0);
            instance += bytes;
            ++drawn;
        }
        return S_OK;
    }

    // Records one validated meadow view: LOD quad draws first, then grass
    // batch draws. See the file contract for validation, binding and the
    // sampled receipt. No heap or command is touched on an active empty
    // stream; every failure keeps all COM owners alive and leaves the
    // receipt empty.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        Target& target, const level_view::View& view, const ModelCache& models,
        const D3D12_CPU_DESCRIPTOR_HANDLE* rtvs, D3D12_CPU_DESCRIPTOR_HANDLE dsv,
        bool sampled) noexcept
    {
        try
        {
            return stage(device, list, target, view, models, rtvs, dsv,
                sampled);
        }
        catch (const std::bad_alloc&)
        {
            target.issued_.clear();
            return E_OUTOFMEMORY;
        }
        catch (...)
        {
            target.issued_.clear();
            return E_FAIL;
        }
    }

private:
    struct MeshEntry
    {
        const level_meadow::Mesh* key = nullptr;
        std::shared_ptr<const level_meadow::Mesh> owner;
        Microsoft::WRL::ComPtr<ID3D12Resource> vb;
        Microsoft::WRL::ComPtr<ID3D12Resource> ib;
        UINT vertices = 0;
        UINT indices = 0;
        UINT64 bytes = 0;
    };

    struct StagedImage
    {
        ID3D12Resource* resource = nullptr; // borrowed; never stored
        D3D12_RESOURCE_DESC desc{};
    };

    static constexpr std::uint64_t kFnvBasis = 14695981039346656037ULL;
    static constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

    static void fnvFloatLe(float value, std::uint64_t& state) noexcept
    {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        for (int b = 0; b < 4; ++b)
        {
            state ^= static_cast<std::uint64_t>((bits >> (8 * b)) & 0xFFu);
            state *= kFnvPrime;
        }
    }

    static void fnvU32Le(std::uint32_t value, std::uint64_t& state) noexcept
    {
        for (int b = 0; b < 4; ++b)
        {
            state ^= static_cast<std::uint64_t>((value >> (8 * b)) & 0xFFu);
            state *= kFnvPrime;
        }
    }

    // FNV-1a 64 over the tight little-endian LodVertex bytes in member
    // order, matching the harvest byte order of the receipt contract.
    static std::uint64_t hashLod(const level_meadow::LodVertex* vertices,
        std::size_t count) noexcept
    {
        std::uint64_t state = kFnvBasis;
        for (std::size_t i = 0; i < count; ++i)
        {
            const level_meadow::LodVertex& v = vertices[i];
            for (float f : v.p0)
                fnvFloatLe(f, state);
            for (float f : v.p1)
                fnvFloatLe(f, state);
            for (float f : v.n0)
                fnvFloatLe(f, state);
            for (float f : v.n1)
                fnvFloatLe(f, state);
            fnvU32Le(v.sunAf, state);
            for (float f : v.t0)
                fnvFloatLe(f, state);
            for (float f : v.t1)
                fnvFloatLe(f, state);
            fnvU32Le(v.rgbh0, state);
            fnvU32Le(v.rgbh1, state);
        }
        return state;
    }

    // FNV-1a 64 over the tight little-endian Instance bytes in harvest
    // word order.
    static std::uint64_t hashInstances(const level_meadow::Instance* instances,
        std::size_t count) noexcept
    {
        std::uint64_t state = kFnvBasis;
        for (std::size_t i = 0; i < count; ++i)
        {
            for (float f : instances[i].data)
                fnvFloatLe(f, state);
        }
        return state;
    }

    static bool finite16(const float* values) noexcept
    {
        if (values == nullptr)
            return false;
        for (int i = 0; i < 16; ++i)
        {
            if (!std::isfinite(values[i]))
                return false;
        }
        return true;
    }

    static bool finite4(const float* values) noexcept
    {
        if (values == nullptr)
            return false;
        return std::isfinite(values[0]) && std::isfinite(values[1]) &&
            std::isfinite(values[2]) && std::isfinite(values[3]);
    }

    static bool finite3(const float* values) noexcept
    {
        if (values == nullptr)
            return false;
        return std::isfinite(values[0]) && std::isfinite(values[1]) &&
            std::isfinite(values[2]);
    }

    static UINT64 alignUp(UINT64 value, UINT64 align) noexcept
    {
        return (value + align - 1ull) / align * align;
    }

    static HRESULT createUpload(ID3D12Device* device, UINT64 bytes,
        Microsoft::WRL::ComPtr<ID3D12Resource>& out)
    {
        out.Reset();
        if (bytes == 0)
            return E_INVALIDARG;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_UPLOAD;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = bytes;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        HRESULT hr = device->CreateCommittedResource(&heap,
            D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
            IID_PPV_ARGS(&out));
        return FAILED(hr) || !out ? (FAILED(hr) ? hr : E_FAIL) : S_OK;
    }

    // Immutable write-once fill of an upload buffer through a {0, 0} Map.
    static HRESULT writeOnce(ID3D12Resource* resource, const void* data,
        std::size_t bytes)
    {
        if (resource == nullptr || (data == nullptr && bytes != 0))
            return E_INVALIDARG;
        const D3D12_RANGE noRead{ 0, 0 };
        void* mapped = nullptr;
        HRESULT hr = resource->Map(0, &noRead, &mapped);
        if (FAILED(hr) || mapped == nullptr)
            return FAILED(hr) ? hr : E_FAIL;
        if (bytes != 0)
            std::memcpy(mapped, data, bytes);
        resource->Unmap(0, nullptr);
        return S_OK;
    }

    // Registers one grass mesh: pointer cache hit keeps the strong owner,
    // first registration inspect-validates and uploads VB/IB once. Never
    // releases on failure; entries are committed only on full success.
    HRESULT registerMesh(ID3D12Device* device,
        const std::shared_ptr<const level_meadow::Mesh>& mesh)
    {
        if (mesh == nullptr)
            return E_INVALIDARG;
        for (const MeshEntry& entry : meshes_)
        {
            if (entry.key == mesh.get())
            {
                return level_meadow::validateMesh(*mesh, false)
                    ? S_OK : E_INVALIDARG;
            }
        }
        if (!level_meadow::validateMesh(*mesh, true))
            return E_INVALIDARG;
        if (meshes_.size() >= kMaxMeshes)
            return E_OUTOFMEMORY;
        const UINT64 vbBytes = static_cast<UINT64>(mesh->vertices.size()) *
            sizeof(level_meadow::Vertex);
        const UINT64 ibBytes = static_cast<UINT64>(mesh->indices.size()) *
            sizeof(std::uint16_t);
        if (vbBytes == 0 || ibBytes == 0 || vbBytes > UINT_MAX ||
            ibBytes > UINT_MAX)
        {
            return E_INVALIDARG;
        }
        if (meshBytes_ + vbBytes + ibBytes > kMaxMeshBytes)
            return E_OUTOFMEMORY;
        Microsoft::WRL::ComPtr<ID3D12Resource> vb;
        HRESULT hr = createUpload(device, vbBytes, vb);
        if (FAILED(hr))
            return hr;
        hr = writeOnce(vb.Get(), mesh->vertices.data(),
            static_cast<std::size_t>(vbBytes));
        if (FAILED(hr))
            return hr;
        Microsoft::WRL::ComPtr<ID3D12Resource> ib;
        hr = createUpload(device, ibBytes, ib);
        if (FAILED(hr))
            return hr;
        hr = writeOnce(ib.Get(), mesh->indices.data(),
            static_cast<std::size_t>(ibBytes));
        if (FAILED(hr))
            return hr;
        MeshEntry entry{};
        entry.key = mesh.get();
        entry.owner = mesh;
        entry.vb = std::move(vb);
        entry.ib = std::move(ib);
        entry.vertices = static_cast<UINT>(mesh->vertices.size());
        entry.indices = static_cast<UINT>(mesh->indices.size());
        entry.bytes = vbBytes + ibBytes;
        meshes_.push_back(std::move(entry)); // may throw; owners kept
        meshBytes_ += vbBytes + ibBytes;
        return S_OK;
    }

    const MeshEntry* findMesh(const level_meadow::Mesh* key) const noexcept
    {
        for (const MeshEntry& entry : meshes_)
        {
            if (entry.key == key)
                return &entry;
        }
        return nullptr;
    }

    // Baked quad index buffer for at most kMaxLodQuads quads with correct
    // R4 quad index ordering (0, 1, 2, 3, 2, 1); draws add their own
    // base-vertex offset. Written once, never resized.
    HRESULT ensureQuadIb(ID3D12Device* device)
    {
        if (quadIb_)
            return S_OK;
        constexpr UINT quads = level_meadow::kMaxLodQuads;
        constexpr UINT64 bytes = static_cast<UINT64>(quads) * 6u *
            sizeof(std::uint16_t);
        Microsoft::WRL::ComPtr<ID3D12Resource> indices;
        HRESULT hr = createUpload(device, bytes, indices);
        if (FAILED(hr))
            return hr;
        const D3D12_RANGE noRead{ 0, 0 };
        void* mapped = nullptr;
        hr = indices->Map(0, &noRead, &mapped);
        if (FAILED(hr) || mapped == nullptr)
            return FAILED(hr) ? hr : E_FAIL;
        std::uint16_t* out = static_cast<std::uint16_t*>(mapped);
        std::size_t cursor = 0;
        for (UINT quad = 0; quad < quads; ++quad)
        {
            const std::uint16_t base =
                static_cast<std::uint16_t>(quad * 4u);
            out[cursor++] = base;
            out[cursor++] = static_cast<std::uint16_t>(base + 1u);
            out[cursor++] = static_cast<std::uint16_t>(base + 2u);
            out[cursor++] = static_cast<std::uint16_t>(base + 3u);
            out[cursor++] = static_cast<std::uint16_t>(base + 2u);
            out[cursor++] = static_cast<std::uint16_t>(base + 1u);
        }
        indices->Unmap(0, nullptr);
        quadIb_ = std::move(indices);
        return S_OK;
    }

    // Grow-only target heap: create the bigger heap first and swap only on
    // success, so a failure keeps the old owners alive.
    static HRESULT ensureHeap(ID3D12Device* device, Target& target,
        UINT needed)
    {
        if (target.heap_ && target.device_ == device &&
            target.heapCapacity_ >= needed && target.heapStride_ != 0)
        {
            return S_OK;
        }
        D3D12_DESCRIPTOR_HEAP_DESC desc{};
        desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        desc.NumDescriptors = needed;
        desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap;
        HRESULT hr = device->CreateDescriptorHeap(&desc,
            IID_PPV_ARGS(&heap));
        if (FAILED(hr) || !heap)
            return FAILED(hr) ? hr : E_FAIL;
        const UINT stride = device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        if (stride == 0)
            return E_FAIL;
        target.heap_ = std::move(heap);
        target.heapStride_ = stride;
        target.heapCapacity_ = needed;
        target.device_ = device;
        return S_OK;
    }

    // Grow-only target upload: create, map and swap only on success.
    static HRESULT ensureUpload(ID3D12Device* device, Target& target,
        UINT64 needed)
    {
        if (target.upload_ && target.uploadCpu_ != nullptr &&
            target.device_ == device && target.uploadSize_ >= needed &&
            target.uploadGpu_ != 0)
        {
            return S_OK;
        }
        Microsoft::WRL::ComPtr<ID3D12Resource> upload;
        HRESULT hr = createUpload(device, needed, upload);
        if (FAILED(hr))
            return hr;
        const D3D12_RANGE noRead{ 0, 0 };
        void* mapped = nullptr;
        hr = upload->Map(0, &noRead, &mapped);
        if (FAILED(hr) || mapped == nullptr)
            return FAILED(hr) ? hr : E_FAIL;
        const D3D12_GPU_VIRTUAL_ADDRESS gpu =
            upload->GetGPUVirtualAddress();
        if (gpu == 0)
        {
            upload->Unmap(0, nullptr);
            return E_FAIL;
        }
        if (target.upload_ && target.uploadCpu_ != nullptr)
            target.upload_->Unmap(0, nullptr);
        target.upload_ = std::move(upload);
        target.uploadCpu_ = mapped;
        target.uploadGpu_ = gpu;
        target.uploadSize_ = needed;
        target.device_ = device;
        return S_OK;
    }

    static void appendU32(std::vector<std::uint32_t>& out,
        std::uint32_t value)
    {
        out.push_back(value); // may throw; caller maps to E_OUTOFMEMORY
    }

    static void appendU64(std::vector<std::uint32_t>& out, std::uint64_t value)
    {
        out.push_back(static_cast<std::uint32_t>(value & 0xFFFFFFFFull));
        out.push_back(static_cast<std::uint32_t>((value >> 32) & 0xFFFFFFFFull));
    }

    // Borrows one ModelCache image and validates the resident 2D texture.
    static HRESULT borrowImage(const ModelCache& models,
        const std::shared_ptr<const level_model_surface::Image>& image,
        StagedImage& out)
    {
        out = StagedImage{};
        if (!image)
            return E_INVALIDARG;
        ID3D12Resource* resource = nullptr;
        HRESULT hr = models.borrow(image.get(), &resource);
        if (FAILED(hr))
            return hr;
        if (resource == nullptr)
            return R5_UNEXPECTED;
        const D3D12_RESOURCE_DESC desc = resource->GetDesc();
        if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
            desc.DepthOrArraySize != 1 || desc.MipLevels == 0 ||
            desc.Format == DXGI_FORMAT_UNKNOWN ||
            (desc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
        {
            return R5_UNEXPECTED;
        }
        out.resource = resource;
        out.desc = desc;
        return S_OK;
    }

    static void writeImage2d(ID3D12Device* device, const StagedImage& image,
        D3D12_CPU_DESCRIPTOR_HANDLE dst)
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = image.desc.Format;
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping =
            D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MostDetailedMip = 0;
        view.Texture2D.MipLevels = image.desc.MipLevels;
        view.Texture2D.PlaneSlice = 0;
        view.Texture2D.ResourceMinLODClamp = 0.0f;
        device->CreateShaderResourceView(image.resource, &view, dst);
    }

    HRESULT stage(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        Target& target, const level_view::View& view, const ModelCache& models,
        const D3D12_CPU_DESCRIPTOR_HANDLE* rtvs, D3D12_CPU_DESCRIPTOR_HANDLE dsv,
        bool sampled)
    {
        if (device == nullptr || list == nullptr || rtvs == nullptr)
            return E_POINTER;
        target.invalidate();
        const level_meadow::Stream& meadow = view.meadow;
        if (!meadow.active)
            return E_INVALIDARG;
        if (!level_meadow::validate(meadow, false))
            return E_INVALIDARG;
        if (view.width == 0 || view.height == 0 ||
            view.width > level_view::kMaxRenderWidth ||
            view.height > level_view::kMaxRenderHeight)
        {
            return E_INVALIDARG;
        }
        if (dsv.ptr == 0 || rtvs[0].ptr == 0 || rtvs[1].ptr == 0 ||
            rtvs[2].ptr == 0)
        {
            return E_INVALIDARG;
        }
        if (!finite16(view.viewProjection) ||
            !finite16(view.lighting.view) ||
            !finite16(view.lighting.projection))
        {
            return E_INVALIDARG;
        }
        const level_shadow::Wind& wind = view.shadows.wind;
        if (!std::isfinite(wind.direction) ||
            !std::isfinite(wind.velocity) ||
            !finite4(wind.setup) || !finite3(wind.anim))
        {
            return E_INVALIDARG;
        }
        if (pinned_)
        {
            if (device_ != device || generation_ != meadow.generation)
                return R5_UNEXPECTED;
        }
        else
        {
            device_ = device;
            generation_ = meadow.generation;
            pinned_ = true;
        }
        const std::size_t lodDraws = meadow.lods.size();
        const std::size_t grassDraws = meadow.batches.size();
        const std::size_t draws = lodDraws + grassDraws;
        if (draws == 0)
            return S_OK; // active empty: no heap, no commands

        HRESULT hr = pipeline_.prepare(device);
        if (FAILED(hr))
            return hr;
        if (pipeline_.root() == nullptr)
            return R5_UNEXPECTED;

        // Preflight: register every grass mesh before any heap write or
        // command. Failures keep every owner alive.
        for (const level_meadow::Grass& batch : meadow.batches)
        {
            hr = registerMesh(device, batch.mesh);
            if (FAILED(hr))
                return hr;
        }
        for (const level_meadow::Grass& batch : meadow.batches)
        {
            if (findMesh(batch.mesh.get()) == nullptr)
                return R5_UNEXPECTED;
        }

        // Borrow every base/hemi image up front, like water.
        std::vector<StagedImage> lodBase;
        std::vector<StagedImage> lodHemi;
        std::vector<StagedImage> grassBase;
        lodBase.reserve(lodDraws);
        lodHemi.reserve(lodDraws);
        grassBase.reserve(grassDraws);
        for (const level_meadow::Lod& lod : meadow.lods)
        {
            StagedImage base{};
            hr = borrowImage(models, lod.base, base);
            if (FAILED(hr))
                return hr;
            StagedImage hemi{};
            hr = borrowImage(models, lod.hemi, hemi);
            if (FAILED(hr))
                return hr;
            lodBase.push_back(base);
            lodHemi.push_back(hemi);
        }
        for (const level_meadow::Grass& batch : meadow.batches)
        {
            StagedImage base{};
            hr = borrowImage(models, batch.base, base);
            if (FAILED(hr))
                return hr;
            grassBase.push_back(base);
        }

        // Wind waves image: the looked-up SRV is already PIXEL|NON_PIXEL.
        ID3D12Resource* windResource = nullptr;
        D3D12_SHADER_RESOURCE_VIEW_DESC windDesc{};
        D3D12_CPU_DESCRIPTOR_HANDLE windCpu{};
        D3D12_GPU_DESCRIPTOR_HANDLE windGpu{};
        // LOD quads never sample the waves; grass does, so grass with no
        // waves image fails here. The LOD-only table stays valid.
        if (wind.none && grassDraws != 0)
            return R5_UNEXPECTED;
        hr = textureLookup(wind.none ? 0u : wind.image, &windResource, &windDesc, &windCpu,
            &windGpu);
        if (FAILED(hr))
            return hr;
        if (windResource == nullptr || windCpu.ptr == 0 ||
            windDesc.Format == DXGI_FORMAT_UNKNOWN ||
            windDesc.ViewDimension != D3D12_SRV_DIMENSION_TEXTURE2D)
        {
            return R5_UNEXPECTED;
        }
        {
            const D3D12_RESOURCE_DESC windRd = windResource->GetDesc();
            if (windRd.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
                windRd.DepthOrArraySize != 1 || windRd.MipLevels == 0 ||
                windRd.Format != windDesc.Format ||
                (windRd.Flags &
                    D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) ||
                windDesc.Texture2D.MipLevels == 0 ||
                windDesc.Texture2D.MostDetailedMip >= windRd.MipLevels ||
                static_cast<UINT64>(windDesc.Texture2D.MostDetailedMip) +
                    windDesc.Texture2D.MipLevels > windRd.MipLevels)
            {
                return R5_UNEXPECTED;
            }
        }

        // Level sampler table, like Forward.
        ID3D12DescriptorHeap* srvHeap = nullptr;
        ID3D12DescriptorHeap* samplerHeap = nullptr;
        hr = textureTables(&srvHeap, &samplerHeap);
        if (FAILED(hr))
            return hr;
        if (samplerHeap == nullptr ||
            samplerHeap->GetDesc().Type !=
                D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER ||
            samplerHeap->GetDesc().NumDescriptors == 0 ||
            !(samplerHeap->GetDesc().Flags &
                D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE))
        {
            return R5_UNEXPECTED;
        }
        const D3D12_GPU_DESCRIPTOR_HANDLE samplerTable =
            samplerHeap->GetGPUDescriptorHandleForHeapStart();
        if (samplerTable.ptr == 0)
            return R5_UNEXPECTED;

        if (draws > (std::numeric_limits<UINT>::max)())
            return E_INVALIDARG;
        const UINT drawCount = static_cast<UINT>(draws);
        const UINT64 heapNeeded =
            static_cast<UINT64>(drawCount) * 2u + 1u;
        if (heapNeeded > (std::numeric_limits<UINT>::max)())
            return E_INVALIDARG;
        hr = ensureHeap(device, target, static_cast<UINT>(heapNeeded));
        if (FAILED(hr))
            return hr;

        // Upload layout: constants, then the LodVertex stream, then the
        // Instance stream, each starting at a 1024 multiple.
        UINT64 lodVerts = 0;
        for (const level_meadow::Lod& lod : meadow.lods)
            lodVerts += lod.vertices.size();
        UINT64 instances = 0;
        for (const level_meadow::Grass& batch : meadow.batches)
            instances += batch.instances.size();
        const UINT64 lodOff = kUploadAlign;
        const UINT64 lodBytes = lodVerts * sizeof(level_meadow::LodVertex);
        const UINT64 instOff = alignUp(lodOff + lodBytes, kUploadAlign);
        const UINT64 instBytes = instances * sizeof(level_meadow::Instance);
        const UINT64 uploadNeeded = instOff + instBytes;
        hr = ensureUpload(device, target, uploadNeeded);
        if (FAILED(hr))
            return hr;
        hr = ensureQuadIb(device);
        if (FAILED(hr))
            return hr;

        BYTE* bytes = static_cast<BYTE*>(target.uploadCpu_);
        level_meadow_shader::Constants constants{};
        static_assert(sizeof(constants.vp) == 64, "vp words");
        std::memcpy(constants.vp, view.viewProjection, sizeof(constants.vp));
        std::memcpy(constants.view, view.lighting.view,
            sizeof(constants.view));
        std::memcpy(constants.projection, view.lighting.projection,
            sizeof(constants.projection));
        std::memcpy(constants.grass, meadow.grass, sizeof(constants.grass));
        std::memcpy(constants.setup, meadow.setup, sizeof(constants.setup));
        constants.params[0] = meadow.alphaRef;
        constants.params[1] = meadow.gloss;
        constants.params[2] = meadow.align;
        constants.params[3] = 0.0f;
        constants.wind[0] = wind.direction;
        constants.wind[1] = wind.velocity;
        constants.wind[2] = wind.setup[3];
        constants.wind[3] = 0.0f;
        constants.anim[0] = wind.anim[0];
        constants.anim[1] = wind.anim[1];
        constants.anim[2] = wind.anim[2];
        constants.anim[3] = 0.0f;
        constants.screen[0] = static_cast<float>(view.width);
        constants.screen[1] = static_cast<float>(view.height);
        constants.screen[2] = 0.0f;
        constants.screen[3] = 0.0f;
        std::memcpy(constants.benders, meadow.benders,
            sizeof(constants.benders));
        std::memcpy(bytes, &constants, sizeof(constants));

        BYTE* lodDst = bytes + lodOff;
        for (const level_meadow::Lod& lod : meadow.lods)
        {
            const std::size_t span = lod.vertices.size() *
                sizeof(level_meadow::LodVertex);
            if (span != 0)
            {
                std::memcpy(lodDst, lod.vertices.data(), span);
                lodDst += span;
            }
        }
        BYTE* instDst = bytes + instOff;
        for (const level_meadow::Grass& batch : meadow.batches)
        {
            const std::size_t span = batch.instances.size() *
                sizeof(level_meadow::Instance);
            if (span != 0)
            {
                std::memcpy(instDst, batch.instances.data(), span);
                instDst += span;
            }
        }

        // SRV heap: two entries per draw (base, hemi or base fallback)
        // plus the trailing wind entry. All writes land before any draw.
        const D3D12_CPU_DESCRIPTOR_HANDLE heapCpu =
            target.heap_->GetCPUDescriptorHandleForHeapStart();
        for (std::size_t i = 0; i < lodDraws; ++i)
        {
            D3D12_CPU_DESCRIPTOR_HANDLE dst = heapCpu;
            dst.ptr += static_cast<SIZE_T>(target.heapStride_) *
                static_cast<SIZE_T>(i * 2u);
            writeImage2d(device, lodBase[i], dst);
            dst.ptr += static_cast<SIZE_T>(target.heapStride_);
            writeImage2d(device, lodHemi[i], dst);
        }
        for (std::size_t i = 0; i < grassDraws; ++i)
        {
            D3D12_CPU_DESCRIPTOR_HANDLE dst = heapCpu;
            dst.ptr += static_cast<SIZE_T>(target.heapStride_) *
                static_cast<SIZE_T>((lodDraws + i) * 2u);
            writeImage2d(device, grassBase[i], dst);
            dst.ptr += static_cast<SIZE_T>(target.heapStride_);
            writeImage2d(device, grassBase[i], dst); // valid t1 fallback
        }
        {
            D3D12_CPU_DESCRIPTOR_HANDLE dst = heapCpu;
            dst.ptr += static_cast<SIZE_T>(target.heapStride_) *
                static_cast<SIZE_T>(drawCount * 2u);
            device->CreateShaderResourceView(windResource, &windDesc, dst);
        }

        if (sampled)
            target.issued_.reserve(draws * kReceiptWords); // may throw

        D3D12_CPU_DESCRIPTOR_HANDLE rtvsLocal[3]{ rtvs[0], rtvs[1], rtvs[2] };
        const D3D12_VIEWPORT viewport{ 0.0f, 0.0f,
            static_cast<float>(view.width), static_cast<float>(view.height),
            0.0f, 1.0f };
        // N8 M1 round 5: PiP grass rasterizes only inside the
        // published sampling bounds (validity already enforced by
        // the view recorder before this pass runs).
        D3D12_RECT scissor{ 0, 0, static_cast<LONG>(view.width),
            static_cast<LONG>(view.height) };
        if (view.pip && view.pipSampling.active)
        {
            scissor.left = view.pipSampling.bounds.x;
            scissor.top = view.pipSampling.bounds.y;
            scissor.right = view.pipSampling.bounds.x +
                view.pipSampling.bounds.width;
            scissor.bottom = view.pipSampling.bounds.y +
                view.pipSampling.bounds.height;
        }
        const D3D12_GPU_DESCRIPTOR_HANDLE heapGpu =
            target.heap_->GetGPUDescriptorHandleForHeapStart();
        const D3D12_GPU_VIRTUAL_ADDRESS constGpu = target.uploadGpu_;
        D3D12_GPU_DESCRIPTOR_HANDLE windAdvance = heapGpu;
        windAdvance.ptr += static_cast<UINT64>(target.heapStride_) *
            static_cast<UINT64>(drawCount * 2u);

        ID3D12DescriptorHeap* heaps[2]{ target.heap_.Get(), samplerHeap };
        list->SetDescriptorHeaps(2, heaps);
        list->SetGraphicsRootSignature(pipeline_.root());
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->OMSetRenderTargets(3, rtvsLocal, FALSE, &dsv);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->SetGraphicsRootConstantBufferView(0, constGpu);
        list->SetGraphicsRootDescriptorTable(4, windAdvance);
        list->SetGraphicsRootDescriptorTable(5, samplerTable);

        // LOD quads first, one draw per group.
        list->SetPipelineState(pipeline_.pso(false));
        {
            D3D12_VERTEX_BUFFER_VIEW lodVb{};
            lodVb.BufferLocation = target.uploadGpu_ + lodOff;
            lodVb.SizeInBytes =
                static_cast<UINT>(lodBytes > UINT_MAX ? UINT_MAX : lodBytes);
            lodVb.StrideInBytes = sizeof(level_meadow::LodVertex);
            D3D12_INDEX_BUFFER_VIEW quadIb{};
            quadIb.BufferLocation = quadIb_->GetGPUVirtualAddress();
            quadIb.SizeInBytes = static_cast<UINT>(
                static_cast<UINT64>(level_meadow::kMaxLodQuads) * 6u *
                sizeof(std::uint16_t));
            quadIb.Format = DXGI_FORMAT_R16_UINT;
            list->IASetVertexBuffers(0, 1, &lodVb);
            list->IASetIndexBuffer(&quadIb);
            UINT64 vertexCursor = 0;
            for (std::size_t i = 0; i < lodDraws; ++i)
            {
                const level_meadow::Lod& lod = meadow.lods[i];
                const UINT64 quads = static_cast<UINT64>(lod.vertices.size()) /
                    4u;
                const std::uint32_t drawId = kLodDrawId |
                    static_cast<std::uint32_t>(i);
                D3D12_GPU_DESCRIPTOR_HANDLE table = heapGpu;
                table.ptr += static_cast<UINT64>(target.heapStride_) *
                    static_cast<UINT64>(i * 2u);
                list->SetGraphicsRootDescriptorTable(2, table);
                table.ptr += static_cast<UINT64>(target.heapStride_);
                list->SetGraphicsRootDescriptorTable(3, table);
                list->SetGraphicsRoot32BitConstant(1, drawId, 0);
                list->DrawIndexedInstanced(static_cast<UINT>(quads * 6u), 1,
                    0, static_cast<INT>(vertexCursor), 0);
                if (sampled)
                {
                    appendU32(target.issued_, drawId);
                    appendU32(target.issued_,
                        (std::numeric_limits<std::uint32_t>::max)());
                    appendU32(target.issued_,
                        static_cast<std::uint32_t>(lod.vertices.size()));
                    appendU32(target.issued_,
                        static_cast<std::uint32_t>(quads * 6u));
                    appendU32(target.issued_, 1u);
                    appendU32(target.issued_, 0u);
                    appendU64(target.issued_,
                        hashLod(lod.vertices.data(), lod.vertices.size()));
                    appendU64(target.issued_, 0u);
                    appendU64(target.issued_, lod.base->hash);
                }
                vertexCursor += lod.vertices.size();
            }
        }

        // Grass batches, one instanced draw per batch.
        list->SetPipelineState(pipeline_.pso(true));
        {
            UINT64 instCursor = 0;
            for (std::size_t i = 0; i < grassDraws; ++i)
            {
                const level_meadow::Grass& batch = meadow.batches[i];
                const MeshEntry* entry = findMesh(batch.mesh.get());
                if (entry == nullptr || !entry->vb || !entry->ib)
                    return R5_UNEXPECTED;
                const UINT instancesInBatch =
                    static_cast<UINT>(batch.instances.size());
                const std::uint32_t drawId = kGrassDrawId |
                    static_cast<std::uint32_t>(i);
                D3D12_VERTEX_BUFFER_VIEW vbs[2]{};
                vbs[0].BufferLocation = entry->vb->GetGPUVirtualAddress();
                vbs[0].SizeInBytes = entry->vertices *
                    static_cast<UINT>(sizeof(level_meadow::Vertex));
                vbs[0].StrideInBytes = sizeof(level_meadow::Vertex);
                vbs[1].BufferLocation = target.uploadGpu_ + instOff +
                    instCursor * sizeof(level_meadow::Instance);
                vbs[1].SizeInBytes = instancesInBatch *
                    static_cast<UINT>(sizeof(level_meadow::Instance));
                vbs[1].StrideInBytes = sizeof(level_meadow::Instance);
                D3D12_INDEX_BUFFER_VIEW ib{};
                ib.BufferLocation = entry->ib->GetGPUVirtualAddress();
                ib.SizeInBytes = entry->indices * static_cast<UINT>(
                    sizeof(std::uint16_t));
                ib.Format = DXGI_FORMAT_R16_UINT;
                list->IASetVertexBuffers(0, 2, vbs);
                list->IASetIndexBuffer(&ib);
                D3D12_GPU_DESCRIPTOR_HANDLE table = heapGpu;
                table.ptr += static_cast<UINT64>(target.heapStride_) *
                    static_cast<UINT64>((lodDraws + i) * 2u);
                list->SetGraphicsRootDescriptorTable(2, table);
                table.ptr += static_cast<UINT64>(target.heapStride_);
                list->SetGraphicsRootDescriptorTable(3, table);
                list->SetGraphicsRoot32BitConstant(1, drawId, 0);
                list->DrawIndexedInstanced(entry->indices, instancesInBatch,
                    0, 0, 0);
                if (sampled)
                {
                    appendU32(target.issued_, drawId);
                    appendU32(target.issued_, batch.object);
                    appendU32(target.issued_, entry->vertices);
                    appendU32(target.issued_, entry->indices);
                    appendU32(target.issued_, instancesInBatch);
                    appendU32(target.issued_, 0u);
                    appendU64(target.issued_,
                        hashInstances(batch.instances.data(),
                            batch.instances.size()));
                    appendU64(target.issued_, batch.mesh->hash);
                    appendU64(target.issued_, batch.base->hash);
                }
                instCursor += batch.instances.size();
            }
        }
        return S_OK;
    }

    MeadowPipeline pipeline_;
    Microsoft::WRL::ComPtr<ID3D12Resource> quadIb_;
    std::vector<MeshEntry> meshes_;
    UINT64 meshBytes_ = 0;
    ID3D12Device* device_ = nullptr; // pinned device; non-owned
    std::uint32_t generation_ = 0; // pinned meadow generation
    bool pinned_ = false;
};

} // namespace r5::native
