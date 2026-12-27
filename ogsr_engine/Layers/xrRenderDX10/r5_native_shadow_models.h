#pragma once

// r5_native_shadow_models.h — N7 M2 A model sun-shadow depth recorder.
//
// Standalone header-only unit. No PCH, no engine includes beyond the
// level_shadow contract, the landed ShadowModelPipeline, the frame arena
// and the resident ModelCache — only the Windows SDK, WRL and the C++
// standard library. C++20, NOMINMAX, namespace r5::native. CPU-recorded
// D3D12 work only: no submits, no waits, no D3D11, no CPU or GPU
// readbacks; no exceptions escape; no global state.
//
// One ShadowModels owns its ShadowModelPipeline plus one persistent
// device/generation-pinned cache of immutable shadow meshes: at most
// 4096 meshes and 256 MiB of VB+IB bytes. Each mesh stores its whole VB
// (stride 44) and whole IB (uint16) once in persistently owned
// UPLOAD/GENERIC_READ buffers filled once via Map({0,0})/memcpy/Unmap
// with no barriers, keyed by the strongly owned immutable shared_ptr
// (identity by live pointer) with the full mesh rehash running once at
// first registration. Mesh bytes never stage through the shared frame
// arena. Per-draw palettes ride
// 6144-byte zero-padded arena constant uploads; rigid draws never
// reserve palette memory. The caller keeps depth and viewport bound;
// record() binds the ModelCache heap (a null heap on a nonempty cascade
// fails), sets its own
// root and PSO per draw, pushes the 17 b0 DWORDs (the real wvp words
// plus the exact alphaRef), binds b1 only on skinned draws and t0 only
// on cutout draws (the resident stage-0 image looked up in the
// ModelCache; opaque draws bind no t0), then issues one indexed draw per
// model draw in stream order. Only sampled appends receipts — exactly
// 65 + 12*paletteCount words per draw, bitcast from the payload actually
// issued (the WC staging slices are never read back) — after the real
// draw call.
//
// Cache entries live until reset(), so the UPLOAD buffers are never
// reused while a submission is in flight; reset() runs only while the
// caller has verified the queue is idle. A record on a different device
// or generation reports E_UNEXPECTED until reset().
//
// Failure model: null pointers report E_POINTER, generation 0 reports
// E_INVALIDARG, a models/dynamic size mismatch, a submitted count above
// 65536, an out-of-sequence ordinal, a draw failing validateDraw (or its
// mesh failing the first-registration rehash) reports E_INVALIDARG, a
// null ModelCache heap on a nonempty cascade, a missing resident image
// or a missing PSO reports E_UNEXPECTED, exhausted arena/host/budget
// reports E_OUTOFMEMORY/E_FAIL, pipeline failures propagate. issued is
// cleared before any work; an empty cascade records nothing and reports
// S_OK.
//
// Author: Muse Spark 1.3 (Meta, T3 Code).
// N7 M4 meshViews() by Claude Haiku 5.5 (Anthropic, T3 Code).

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

#if defined(OGSR_N7_SHADOW_CONTROLS)
#include "r5_native_shadow_control.h"
#endif

#include "../../Include/level_shadow.h"
#include "r5_native_arena.h"
#include "r5_native_models.h"
#include "r5_native_shadow_model_pipeline.h"

#include "r5_native_fail.h"

namespace r5::native
{

class ShadowModels
{
public:
    // One resident mesh costs two buffers (VB plus IB); the logical
    // byte budget covers VB+IB payload bytes only.
    static constexpr std::uint64_t kMaxMeshes = 4096;
    static constexpr std::uint64_t kMaxBytes = 268435456ULL;
    // Skinned palette upload: 128 bones times 48 bytes, 256-aligned.
    static constexpr std::uint64_t kPaletteBytes = 6144;
    static constexpr std::uint32_t kBaseReceiptWords = 65;
    static constexpr std::uint32_t kPaletteReceiptWords = 12;

    ShadowModels() = default;
    ShadowModels(const ShadowModels&) = delete;
    ShadowModels& operator=(const ShadowModels&) = delete;
    ShadowModels(ShadowModels&&) noexcept = default;
    ShadowModels& operator=(ShadowModels&&) noexcept = default;
    ~ShadowModels() = default;

    // Owned VB plus IB buffers (two per resident mesh).
    UINT64 count() const noexcept
    {
        return static_cast<UINT64>(entries_.size()) * 2ULL;
    }

    // Releases every owned buffer and unpins. Call only while the caller
    // has verified the queue is idle for this instance.
    void reset() noexcept
    {
        pipeline_.reset();
        entries_.clear();
        device_ = nullptr;
        generation_ = 0;
        totalBytes_ = 0;
        ready_ = false;
    }

private:
    struct Entry
    {
        const level_shadow_model::Mesh* key = nullptr;
        std::shared_ptr<const level_shadow_model::Mesh> owner;
        Microsoft::WRL::ComPtr<ID3D12Resource> vb;
        Microsoft::WRL::ComPtr<ID3D12Resource> ib;
        D3D12_VERTEX_BUFFER_VIEW vbv{};
        D3D12_INDEX_BUFFER_VIEW ibv{};
        std::uint32_t influences = 0;
    };

public:
    // Records every draw of one cascade in stream order; see the file
    // contract above. arena stages per-draw palette constants only and
    // must outlive the submission.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        FrameArena* arena, const ModelCache& models, std::uint32_t generation,
        const level_shadow::Cascade& cascade, bool sampled,
        std::vector<std::uint32_t>& issued
#if defined(OGSR_N7_SHADOW_CONTROLS)
        , ShadowControl* control
#endif
        ) noexcept
    {
        try
        {
            issued.clear();
            if (device == nullptr || list == nullptr || arena == nullptr)
                return E_POINTER;
            if (generation == 0)
                return E_INVALIDARG;
            const std::vector<level_shadow_model::Draw>& draws = cascade.models;
            // Cascade sequence gate: the stored models must be exactly the
            // pending dynamic tail, ordinals continuing over
            // [statics + trees, submitted) with the widened 65536 cap.
            const std::uint64_t staticCount =
                static_cast<std::uint64_t>(cascade.statics.size());
            const std::uint64_t treeCount =
                static_cast<std::uint64_t>(cascade.treeBatches);
            const std::uint64_t dynamicCount =
                static_cast<std::uint64_t>(cascade.dynamic);
            if (static_cast<std::uint64_t>(draws.size()) != dynamicCount)
                return E_INVALIDARG;
            if (staticCount + treeCount + dynamicCount >
                static_cast<std::uint64_t>(level_shadow::kMaxDrawsPerCascade))
                return E_INVALIDARG;
            if (draws.empty())
                return S_OK;
            if (models.heap() == nullptr)
                return R5_UNEXPECTED;
            if (ready_ && (device_ != device || generation_ != generation))
                return R5_UNEXPECTED;
            HRESULT hr = pipeline_.prepare(device);
            if (FAILED(hr))
                return hr;
            ID3D12RootSignature* root = pipeline_.root();
            if (root == nullptr)
                return R5_UNEXPECTED;

            // Fail-closed validation plus the exact sampled receipt budget
            // up front, so one reserve covers every later append and no
            // per-draw growth can turn quadratic.
            std::uint64_t words = 0;
            for (std::size_t i = 0; i < draws.size(); ++i)
            {
                const level_shadow_model::Draw& draw = draws[i];
                if (static_cast<std::uint64_t>(draw.ordinal) != staticCount + treeCount + i)
                    return E_INVALIDARG;
                if (!level_shadow_model::validateDraw(draw, cascade.transform, false))
                    return E_INVALIDARG;
                const std::uint64_t need = static_cast<std::uint64_t>(kBaseReceiptWords) +
                    static_cast<std::uint64_t>(kPaletteReceiptWords) *
                        static_cast<std::uint64_t>(draw.palette.size());
                if (need > (std::numeric_limits<std::uint64_t>::max)() - words)
                    return E_INVALIDARG;
                words += need;
            }
            if (sampled)
            {
                if (words > static_cast<std::uint64_t>((std::numeric_limits<std::size_t>::max)()))
                    return E_INVALIDARG;
                try
                {
                    issued.reserve(static_cast<std::size_t>(words));
                }
                catch (...)
                {
                    return E_OUTOFMEMORY;
                }
            }

            device_ = device;
            generation_ = generation;
            ready_ = true;

            ID3D12DescriptorHeap* heap = models.heap();
            if (heap != nullptr)
            {
                ID3D12DescriptorHeap* heaps[1] = { heap };
                list->SetDescriptorHeaps(1, heaps);
            }
            list->SetGraphicsRootSignature(root);
            list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

            for (const level_shadow_model::Draw& draw : draws)
            {
                std::size_t slot = 0;
                hr = ensure(device, draw.mesh, slot);
                if (FAILED(hr))
                    return hr;
                const Entry& entry = entries_[slot];
                const bool cutout = (draw.alpha != nullptr);
                ID3D12PipelineState* pso = pipeline_.pso(entry.influences, cutout);
                if (pso == nullptr)
                    return R5_UNEXPECTED;
                list->SetPipelineState(pso);

                std::uint32_t b0[17]{};
                std::memcpy(b0, draw.wvp, 64);
                std::memcpy(b0 + 16, &draw.alphaRef, 4);
                list->SetGraphicsRoot32BitConstants(
                    ShadowModelPipeline::kRootWvp, 17, b0, 0);

                // Skinned draws only: the full 6144-byte zero-padded
                // palette upload. Rigid draws bind no b1 at all.
                if (entry.influences != 0)
                {
                    const std::uint64_t palBytes =
                        static_cast<std::uint64_t>(draw.palette.size()) * 48ULL;
                    UploadSlice staged{};
                    hr = arena->upload(kPaletteBytes, 256, staged);
                    if (FAILED(hr))
                        return hr;
                    if (staged.cpu == nullptr)
                        return R5_UNEXPECTED;
                    std::memcpy(staged.cpu, draw.palette.data(),
                        static_cast<std::size_t>(palBytes));
                    std::memset(staged.cpu + static_cast<std::size_t>(palBytes), 0,
                        static_cast<std::size_t>(kPaletteBytes - palBytes));
                    list->SetGraphicsRootConstantBufferView(
                        ShadowModelPipeline::kRootPalette, staged.gpu);
                }

                // Cutout draws only: the resident stage-0 image. Opaque
                // draws bind no t0; a cutout draw without one fails.
                if (cutout)
                {
                    D3D12_GPU_DESCRIPTOR_HANDLE t0{};
                    hr = models.lookup(draw.alpha.get(), t0);
                    if (FAILED(hr) || t0.ptr == 0)
                        return R5_UNEXPECTED;
                    list->SetGraphicsRootDescriptorTable(
                        ShadowModelPipeline::kTableAlbedo, t0);
                }

                list->IASetVertexBuffers(0, 1, &entry.vbv);
                list->IASetIndexBuffer(&entry.ibv);
#if defined(OGSR_N7_SHADOW_CONTROLS)
                if (control && entry.influences > 0 &&
                    control->omit(ShadowControl::Kind::Model, draw.ordinal,
                        kBaseReceiptWords + static_cast<std::uint64_t>(kPaletteReceiptWords) *
                            draw.palette.size()))
                    continue;
#endif
                list->DrawIndexedInstanced(draw.count, 1, draw.first, 0, 0);

                // Receipts only after the real draw, bitcast from the
                // payload just issued — never from a WC staging slice.
                if (sampled)
                {
                    hr = appendReceipt(draw, issued);
                    if (FAILED(hr))
                        return hr;
                }
            }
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

    // N7 M4 public mesh-view lookup for the emissive pass. Returns the
    // resident VBV/IBV pair of one immutable mesh (uploaded on first
    // registration, validated then and never again) by the same
    // device/generation pin as record(): a different device or generation
    // reports E_UNEXPECTED until reset(). The first call pins the pair even
    // when no model exists yet. Null device/mesh report E_POINTER/E_INVALIDARG,
    // generation 0 reports E_INVALIDARG; the outputs are zeroed first and only
    // written on success. Copies two view structs out, never the cache.
    HRESULT meshViews(ID3D12Device* device, std::uint32_t generation,
        const std::shared_ptr<const level_shadow_model::Mesh>& mesh,
        D3D12_VERTEX_BUFFER_VIEW& vbv, D3D12_INDEX_BUFFER_VIEW& ibv) noexcept
    {
        vbv = D3D12_VERTEX_BUFFER_VIEW{};
        ibv = D3D12_INDEX_BUFFER_VIEW{};
        try
        {
            if (device == nullptr)
                return E_POINTER;
            if (generation == 0)
                return E_INVALIDARG;
            if (!mesh)
                return E_INVALIDARG;
            if (ready_ && (device_ != device || generation_ != generation))
                return R5_UNEXPECTED;
            std::size_t slot = 0;
            HRESULT hr = ensure(device, mesh, slot);
            if (FAILED(hr))
                return hr;
            device_ = device;
            generation_ = generation;
            ready_ = true;
            vbv = entries_[slot].vbv;
            ibv = entries_[slot].ibv;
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

private:
    // Returns the resident slot for one immutable mesh, uploading its
    // whole VB and IB on first registration. Runs inside record's guard;
    // allocation failures propagate to its catch clauses.
    HRESULT ensure(ID3D12Device* device,
        const std::shared_ptr<const level_shadow_model::Mesh>& mesh, std::size_t& slot)
    {
        for (std::size_t i = 0; i < entries_.size(); ++i)
        {
            if (entries_[i].key == mesh.get())
            {
                slot = i;
                return S_OK;
            }
        }
        // First registration: the entire mesh rehashes here, never again.
        if (!level_shadow_model::validateMesh(*mesh))
            return E_INVALIDARG;
        const std::uint64_t vbBytes =
            static_cast<std::uint64_t>(mesh->vb.size()) * 44ULL;
        const std::uint64_t ibBytes =
            static_cast<std::uint64_t>(mesh->ib.size()) * 2ULL;
        if (entries_.size() >= static_cast<std::size_t>(kMaxMeshes) ||
            vbBytes + ibBytes > kMaxBytes - totalBytes_)
            return E_FAIL;
        reserveOne(entries_, static_cast<std::size_t>(kMaxMeshes));

        // Persistently owned UPLOAD buffers: Map({0,0})/memcpy/Unmap
        // once, no barriers, never through the shared frame arena.
        Microsoft::WRL::ComPtr<ID3D12Resource> vb;
        Microsoft::WRL::ComPtr<ID3D12Resource> ib;
        HRESULT hr = createUpload(device, vbBytes, &vb);
        if (FAILED(hr))
            return hr;
        hr = createUpload(device, ibBytes, &ib);
        if (FAILED(hr))
            return hr;
        hr = fillOnce(vb.Get(), mesh->vb.data(), vbBytes);
        if (FAILED(hr))
            return hr;
        hr = fillOnce(ib.Get(), mesh->ib.data(), ibBytes);
        if (FAILED(hr))
            return hr;

        D3D12_VERTEX_BUFFER_VIEW vbv{};
        vbv.BufferLocation = vb->GetGPUVirtualAddress();
        vbv.SizeInBytes = static_cast<UINT>(vbBytes);
        vbv.StrideInBytes = 44;
        D3D12_INDEX_BUFFER_VIEW ibv{};
        ibv.BufferLocation = ib->GetGPUVirtualAddress();
        ibv.SizeInBytes = static_cast<UINT>(ibBytes);
        ibv.Format = DXGI_FORMAT_R16_UINT;

        // No-fail publish: capacity is reserved above and every move here
        // is noexcept (ComPtr/shared_ptr ref traffic plus plain views),
        // so recording can never strand a mesh buffer.
        Entry entry;
        entry.key = mesh.get();
        entry.owner = mesh;
        entry.vb = vb;
        entry.ib = ib;
        entry.vbv = vbv;
        entry.ibv = ibv;
        entry.influences = mesh->influences;
        entries_.push_back(std::move(entry));
        totalBytes_ += vbBytes + ibBytes;
        slot = entries_.size() - 1;
        return S_OK;
    }

    // One persistently owned UPLOAD buffer in GENERIC_READ state: the
    // VB/IB views read it directly, so no barrier ever applies.
    static HRESULT createUpload(ID3D12Device* device, std::uint64_t bytes,
        Microsoft::WRL::ComPtr<ID3D12Resource>* out)
    {
        if (device == nullptr || out == nullptr)
            return E_INVALIDARG;
        if (bytes == 0 ||
            bytes > static_cast<std::uint64_t>((std::numeric_limits<UINT64>::max)()))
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
        ID3D12Resource* raw = nullptr;
        const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
            &desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&raw));
        if (FAILED(hr) || raw == nullptr)
            return FAILED(hr) ? hr : E_FAIL;
        out->Attach(raw);
        return S_OK;
    }

    // Fills one UPLOAD buffer once from ordinary CPU memory. The mapped
    // WC pointer is written once via memcpy and never read back.
    static HRESULT fillOnce(ID3D12Resource* target, const void* source, std::uint64_t bytes)
    {
        if (target == nullptr || source == nullptr)
            return E_INVALIDARG;
        if (bytes == 0 ||
            bytes > static_cast<std::uint64_t>((std::numeric_limits<SIZE_T>::max)()))
            return E_INVALIDARG;
        const D3D12_RANGE noRead{ 0, 0 };
        void* cpu = nullptr;
        HRESULT hr = target->Map(0, &noRead, &cpu);
        if (FAILED(hr) || cpu == nullptr)
            return FAILED(hr) ? hr : E_FAIL;
        std::memcpy(cpu, source, static_cast<std::size_t>(bytes));
        target->Unmap(0, nullptr);
        return S_OK;
    }

    // Exactly 65 + 12*paletteCount words in frozen order: ordinal, type,
    // object, child, model lo/hi, lod, first, count, vertices, influences,
    // meshHash lo/hi, alphaHash lo/hi (0 when no cutout image), alphaRef,
    // paletteCount, 16 objectWorld, 16 world, 16 WVP, then 12 words per
    // bone row triple. Runs inside record's guard.
    static HRESULT appendReceipt(const level_shadow_model::Draw& draw,
        std::vector<std::uint32_t>& issued) noexcept
    {
        try
        {
            const std::uint64_t model = draw.model;
            const std::uint64_t meshHash = draw.mesh->hash;
            const std::uint64_t alphaHash = draw.alpha ? draw.alpha->hash : 0ULL;
            std::uint32_t lodBits = 0;
            std::uint32_t alphaBits = 0;
            std::memcpy(&lodBits, &draw.lod, sizeof(lodBits));
            std::memcpy(&alphaBits, &draw.alphaRef, sizeof(alphaBits));
            const std::uint32_t head[17] = {
                draw.ordinal,
                draw.type,
                draw.object,
                draw.child,
                static_cast<std::uint32_t>(model),
                static_cast<std::uint32_t>(model >> 32),
                lodBits,
                draw.first,
                draw.count,
                draw.vertices,
                draw.mesh->influences,
                static_cast<std::uint32_t>(meshHash),
                static_cast<std::uint32_t>(meshHash >> 32),
                static_cast<std::uint32_t>(alphaHash),
                static_cast<std::uint32_t>(alphaHash >> 32),
                alphaBits,
                static_cast<std::uint32_t>(draw.palette.size()),
            };
            issued.insert(issued.end(), head, head + 17);
            for (std::uint32_t i = 0; i < 16; ++i)
            {
                std::uint32_t word = 0;
                std::memcpy(&word, &draw.objectWorld[i], sizeof(word));
                issued.push_back(word);
            }
            for (std::uint32_t i = 0; i < 16; ++i)
            {
                std::uint32_t word = 0;
                std::memcpy(&word, &draw.world[i], sizeof(word));
                issued.push_back(word);
            }
            for (std::uint32_t i = 0; i < 16; ++i)
            {
                std::uint32_t word = 0;
                std::memcpy(&word, &draw.wvp[i], sizeof(word));
                issued.push_back(word);
            }
            for (const level_skin::Bone& bone : draw.palette)
            {
                for (std::uint32_t i = 0; i < 12; ++i)
                {
                    std::uint32_t word = 0;
                    std::memcpy(&word, &bone.rows[i], sizeof(word));
                    issued.push_back(word);
                }
            }
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        return S_OK;
    }

    // Geometric bounded pre-reservation: when the vector is full, grows
    // by ~1.5x clamped to the caller's hard limit, so the post-record
    // push_back cannot allocate and therefore cannot fail. Throws
    // std::bad_alloc only; callers invoke it before recording anything.
    template <typename T>
    static void reserveOne(std::vector<T>& vec, std::size_t limit)
    {
        if (vec.size() == vec.capacity())
        {
            std::size_t want = vec.size() + vec.size() / 2 + 1;
            if (want <= vec.size())
                want = vec.size() + 1;
            if (want > limit)
                want = limit;
            vec.reserve(want);
        }
    }

    ShadowModelPipeline pipeline_;
    std::vector<Entry> entries_;
    ID3D12Device* device_ = nullptr; // creating device; non-owned
    std::uint32_t generation_ = 0;
    std::uint64_t totalBytes_ = 0;
    bool ready_ = false;
};

static_assert(sizeof(level_shadow_model::Vertex) == 44,
    "shadow mesh rows must stay 44 bytes for the slot-0 input layout");
static_assert(sizeof(level_skin::Bone) == 48,
    "palette bones must stay three float4 rows for the b1 upload");
static_assert(128ULL * 48ULL == ShadowModels::kPaletteBytes,
    "the b1 arena upload must hold the full 128-bone palette");

} // namespace r5::native
