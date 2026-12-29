#pragma once

// r5_native_particles.h - N7 M4 native particle pass.
//
// Header-only D3D12 pass over the frozen level_particles stream. One shared
// ParticlePass owns the root signature, compiled shaders, blend PSOs and the
// immutable baked quad index buffer. Per retired Target state owns its own
// upload-heap vertex buffer and issued receipt rows; nothing is shared with
// the frame arena or reused while in flight. All phases are staged into one
// up-front map with disjoint immutable vertex ranges: Phase 1/2 issue into
// the Scene plane, Phase 3 issues into the distortion mask later from the
// same pending ranges. Reset only while the queue is idle for this instance.
//
// Author - DeepSeek V4.1 Flash (OpenCode, T3 Code).

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "r5_native_sampler.h"
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "../../Include/level_particle_shader.h"
#include "../../Include/level_particles.h"
#include "../../Include/level_texture.h"
#include "r5_native_arena.h"
#include "r5_native_models.h"
#include "r5_native_transparent.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

class ParticlePass
{
public:
    static constexpr UINT kMaxQuadsPerDraw = 16384u;
    static constexpr UINT kMaxQuadsTotal = 65536u;
    static constexpr UINT kIndicesPerQuad = 6u;
    static constexpr UINT kQuadIndexCount =
        kMaxQuadsPerDraw * kIndicesPerQuad;
    static constexpr UINT64 kQuadIndexBytes =
        static_cast<UINT64>(kQuadIndexCount) * sizeof(std::uint16_t);
    static constexpr UINT64 kMaxVertexBytes =
        static_cast<UINT64>(kMaxQuadsTotal) * 4u *
        sizeof(level_particles::Vertex);
    static constexpr UINT kReceiptRowBytes = 8u * sizeof(std::uint32_t);
    static_assert(kReceiptRowBytes == 32,
        "particle receipt rows must stay 32 bytes");

    struct IssuedDraw
    {
        std::uint32_t phase = 0;
        std::uint32_t ordinal = 0;
        std::uint32_t blend = 0;
        std::uint32_t quads = 0;
        std::uint64_t imageHash = 0;
        std::uint64_t vertexHash = 0;
    };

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
                upload_ = std::move(other.upload_);
                scratch_ = std::move(other.scratch_);
                original_ = std::move(other.original_);
                scratchHeap_ = std::move(other.scratchHeap_);
                device_ = other.device_;
                issued_ = std::move(other.issued_);
                phase12_ = std::move(other.phase12_);
                distortion_ = std::move(other.distortion_);
                pendingConstants_ = other.pendingConstants_;
                pendingHudConstants_ = other.pendingHudConstants_;
                pendingVertexBytes_ = other.pendingVertexBytes_;
                other.upload_.Reset();
                other.scratch_.Reset();
                other.original_.Reset();
                other.scratchHeap_.Reset();
                other.device_ = nullptr;
                other.issued_.clear();
                other.phase12_.clear();
                other.distortion_.clear();
                other.pendingConstants_ = 0;
                other.pendingHudConstants_ = 0;
                other.pendingVertexBytes_ = 0;
            }
            return *this;
        }
        ~Target() = default;

        void reset() noexcept
        {
            upload_.Reset();
            scratch_.Reset();
            original_.Reset();
            scratchHeap_.Reset();
            device_ = nullptr;
            issued_.clear();
            phase12_.clear();
            distortion_.clear();
            pendingConstants_ = 0;
            pendingHudConstants_ = 0;
            pendingVertexBytes_ = 0;
        }

        UINT64 count() const noexcept
        {
            return (upload_ ? 1u : 0u) + (scratch_ ? 1u : 0u) + (original_ ? 1u : 0u);
        }

        std::vector<IssuedDraw>& issued() noexcept
        {
            return issued_;
        }

        const std::vector<IssuedDraw>& issued() const noexcept
        {
            return issued_;
        }

        void clearIssued() noexcept
        {
            issued_.clear();
        }

    private:
        friend class ParticlePass;

        struct StagedDraw
        {
            level_particles::Phase phase = level_particles::Phase::Additive;
            UINT byteOffset = 0;
            UINT quads = 0;
            UINT cull = 0; // level_particles::Cull, the PSO index
            bool hud = false;
            D3D12_GPU_DESCRIPTOR_HANDLE image{};
            IssuedDraw row{};
        };

        HRESULT ensureUpload(ID3D12Device* device) noexcept
        {
            if (device == nullptr)
                return E_INVALIDARG;
            if (upload_)
            {
                if (device_ != device)
                    return R5_UNEXPECTED;
                return S_OK;
            }
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_UPLOAD;
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width = kMaxVertexBytes;
            desc.Height = 1;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.Format = DXGI_FORMAT_UNKNOWN;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            Microsoft::WRL::ComPtr<ID3D12Resource> fresh;
            const HRESULT hr = device->CreateCommittedResource(
                &heap, D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                IID_PPV_ARGS(&fresh));
            if (FAILED(hr) || !fresh)
                return FAILED(hr) ? hr : E_FAIL;
            upload_ = std::move(fresh);
            device_ = device;
            return S_OK;
        }

        // Same-size copy of the Scene plane for the gamma round trip.
        HRESULT ensureScratch(ID3D12Device* device, ID3D12Resource* scene) noexcept
        {
            const D3D12_RESOURCE_DESC desc = scene->GetDesc();
            if (desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT)
                return E_INVALIDARG;
            if (scratch_)
            {
                const D3D12_RESOURCE_DESC held = scratch_->GetDesc();
                return held.Width == desc.Width && held.Height == desc.Height
                    ? S_OK : R5_UNEXPECTED;
            }
            D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
            heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
            heapDesc.NumDescriptors = 2; // 0: original, 1: composited
            heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
            HRESULT hr = device->CreateDescriptorHeap(&heapDesc,
                IID_PPV_ARGS(&scratchHeap_));
            if (FAILED(hr))
                return hr;
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            D3D12_RESOURCE_DESC copy = desc;
            copy.Flags = D3D12_RESOURCE_FLAG_NONE;
            Microsoft::WRL::ComPtr<ID3D12Resource> fresh;
            hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
                &copy, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr,
                IID_PPV_ARGS(&fresh));
            if (FAILED(hr) || !fresh)
                return FAILED(hr) ? hr : E_FAIL;
            Microsoft::WRL::ComPtr<ID3D12Resource> linear;
            hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
                &copy, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr,
                IID_PPV_ARGS(&linear));
            if (FAILED(hr) || !linear)
                return FAILED(hr) ? hr : E_FAIL;
            D3D12_CPU_DESCRIPTOR_HANDLE slot =
                scratchHeap_->GetCPUDescriptorHandleForHeapStart();
            device->CreateShaderResourceView(linear.Get(), nullptr, slot);
            slot.ptr += device->GetDescriptorHandleIncrementSize(
                D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            device->CreateShaderResourceView(fresh.Get(), nullptr, slot);
            original_ = std::move(linear);
            scratch_ = std::move(fresh);
            return S_OK;
        }

        Microsoft::WRL::ComPtr<ID3D12Resource> upload_;
        Microsoft::WRL::ComPtr<ID3D12Resource> scratch_;
        Microsoft::WRL::ComPtr<ID3D12Resource> original_;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> scratchHeap_;
        ID3D12Device* device_ = nullptr;
        std::vector<IssuedDraw> issued_;
        // Staged per-draw metadata for one view's single up-front upload.
        // Phase 1/2 rows issue in record(); Phase 3 rows stay pending for
        // recordDistortion(), all pointing at disjoint immutable ranges.
        std::vector<StagedDraw> phase12_;
        std::vector<StagedDraw> distortion_;
        D3D12_GPU_VIRTUAL_ADDRESS pendingConstants_ = 0;
        D3D12_GPU_VIRTUAL_ADDRESS pendingHudConstants_ = 0;
        UINT64 pendingVertexBytes_ = 0;
    };

    ParticlePass() = default;
    ParticlePass(const ParticlePass&) = delete;
    ParticlePass& operator=(const ParticlePass&) = delete;
    ~ParticlePass() = default;

    // Pins the device and sampler parameters. A changed sampler after a
    // successful prepare is rejected until reset().
    HRESULT prepare(ID3D12Device* device)
    {
        if (device == nullptr)
            return E_INVALIDARG;
        const level_texture::Catalog& catalog = level_texture::instance();
        if (!catalog.ready)
            return E_INVALIDARG;
        const UINT anisotropy = catalog.sampler.anisotropy;
        const float bias = catalog.sampler.mipBias;
        if (anisotropy < 1u || anisotropy > 16u ||
            !std::isfinite(bias) ||
            bias < D3D12_MIP_LOD_BIAS_MIN ||
            bias > D3D12_MIP_LOD_BIAS_MAX)
        {
            return E_INVALIDARG;
        }
        if (root_)
        {
            if (device_ != device)
                return R5_UNEXPECTED;
            if (samplerCached_ && cachedAnisotropy_ == anisotropy &&
                cachedMipBias_ == bias)
            {
                return S_OK;
            }
            return E_INVALIDARG;
        }
        cachedAnisotropy_ = anisotropy;
        cachedMipBias_ = bias;
        samplerCached_ = true;

        Microsoft::WRL::ComPtr<ID3DBlob> vs;
        Microsoft::WRL::ComPtr<ID3DBlob> ps;
        Microsoft::WRL::ComPtr<ID3DBlob> psDistort;
        HRESULT hr = compileStage("VSMain", "vs_5_0", vs);
        if (FAILED(hr))
            return fail(hr);
        hr = compileStage("PSMain", "ps_5_0", ps);
        if (FAILED(hr))
            return fail(hr);
        hr = compileStage("PSDistort", "ps_5_0", psDistort);
        if (FAILED(hr))
            return fail(hr);
        Microsoft::WRL::ComPtr<ID3DBlob> vsFull;
        Microsoft::WRL::ComPtr<ID3DBlob> psEncode;
        Microsoft::WRL::ComPtr<ID3DBlob> psDecode;
        hr = compileStage("VSFull", "vs_5_0", vsFull);
        if (FAILED(hr))
            return fail(hr);
        hr = compileStage("PSEncode", "ps_5_0", psEncode);
        if (FAILED(hr))
            return fail(hr);
        hr = compileStage("PSDecode", "ps_5_0", psDecode);
        if (FAILED(hr))
            return fail(hr);
        hr = reflectVertex(vs.Get());
        if (FAILED(hr))
            return fail(hr);
        hr = reflectPixelMain(ps.Get());
        if (FAILED(hr))
            return fail(hr);
        hr = reflectPixelDistort(psDistort.Get());
        if (FAILED(hr))
            return fail(hr);
        hr = createRoot(device);
        if (FAILED(hr))
            return fail(hr);
        // Indexed by level_particles::Cull.
        constexpr D3D12_CULL_MODE cullModes[3] = {
            D3D12_CULL_MODE_NONE, D3D12_CULL_MODE_BACK, D3D12_CULL_MODE_FRONT };
        for (UINT cull = 0; cull < 3; ++cull)
        {
            hr = createPso(device, vs.Get(), ps.Get(),
                D3D12_BLEND_ONE, D3D12_BLEND_ONE, cullModes[cull], psos_[0][cull]);
            if (FAILED(hr))
                return fail(hr);
            hr = createPso(device, vs.Get(), ps.Get(),
                D3D12_BLEND_SRC_ALPHA, D3D12_BLEND_ONE, cullModes[cull], psos_[1][cull]);
            if (FAILED(hr))
                return fail(hr);
            hr = createPso(device, vs.Get(), ps.Get(),
                D3D12_BLEND_SRC_ALPHA, D3D12_BLEND_INV_SRC_ALPHA, cullModes[cull], psos_[2][cull]);
            if (FAILED(hr))
                return fail(hr);
            hr = createDistortionPso(device, vs.Get(), psDistort.Get(),
                cullModes[cull], psoDistort_[cull]);
            if (FAILED(hr))
                return fail(hr);
        }
        hr = createConvertPso(device, vsFull.Get(), psEncode.Get(), psoEncode_);
        if (FAILED(hr))
            return fail(hr);
        hr = createConvertPso(device, vsFull.Get(), psDecode.Get(), psoDecode_);
        if (FAILED(hr))
            return fail(hr);
        hr = createQuadIndices(device);
        if (FAILED(hr))
            return fail(hr);

        vs_ = std::move(vs);
        ps_ = std::move(ps);
        psDistort_ = std::move(psDistort);
        device_ = device;
        return S_OK;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE thermalRtv{};
    HRESULT prepareHeat() {
        if (hot_[2][2]) return S_OK;
        Microsoft::WRL::ComPtr<ID3DBlob> ps;
        HRESULT hr = compileStage("PSHeat", "ps_5_0", ps);
        if (FAILED(hr)) return hr;
        const D3D12_CULL_MODE modes[] = {D3D12_CULL_MODE_NONE,D3D12_CULL_MODE_BACK,D3D12_CULL_MODE_FRONT};
        for (UINT b=0;b<3;++b)
            for (UINT c=0;c<3;++c) {
                if (hot_[b][c]) continue;
                hr = createPso(device_,vs_.Get(),ps.Get(),b ? D3D12_BLEND_SRC_ALPHA : D3D12_BLEND_ONE,
                    b==2 ? D3D12_BLEND_INV_SRC_ALPHA : D3D12_BLEND_ONE,modes[c],hot_[b][c],true);
                if (FAILED(hr)) return hr;
            }
        return S_OK;
    }

    // Stages ALL stream phases into one up-front map with disjoint immutable
    // vertex ranges, then issues Phase 1 (Additive) unchanged and Phase 2
    // (Sorted) draws in stream order into Scene. Phase 3 metadata stays
    // pending in target for recordDistortion(); nothing is remapped or
    // overwritten while in flight. The caller must pass the Scene RTV,
    // camera depth DSV, Position SRV and ModelCache heap; all resources are
    // already in their required states.
    // When transparent/meshes are both present, each Phase 2 draw is preceded
    // by exactly one TransparentPass::issueBefore() for the meshes below its
    // ordinal, plus one UINT_MAX flush after all draws (including the empty
    // fast paths); both absent keeps the particle-only path. Any other
    // combination is E_INVALIDARG. Mesh failures propagate and abort.
    HRESULT record(ID3D12GraphicsCommandList* list, FrameArena* arena,
        const level_particles::Stream& stream,
        const float viewProjection[16], const ModelCache& models,
        D3D12_GPU_DESCRIPTOR_HANDLE positionData, Target& target,
        D3D12_CPU_DESCRIPTOR_HANDLE sceneRtv,
        D3D12_CPU_DESCRIPTOR_HANDLE cameraDsv,
        const D3D12_VIEWPORT& viewport, const D3D12_RECT& scissor,
        ID3D12Resource* scene,
        TransparentPass* transparent = nullptr,
        TransparentPass::Target* meshes = nullptr,
        bool sceneEncoded = false) noexcept
    {
        target.clearIssued();
        target.phase12_.clear();
        target.distortion_.clear();
        target.pendingConstants_ = 0;
        target.pendingHudConstants_ = 0;
        target.pendingVertexBytes_ = 0;
        if (list == nullptr || arena == nullptr ||
            viewProjection == nullptr)
        {
            return E_INVALIDARG;
        }
        if ((transparent == nullptr) != (meshes == nullptr))
        {
            return E_INVALIDARG;
        }
        if (!stream.active ||
            !level_particles::validate(stream, false))
        {
            return E_INVALIDARG;
        }
        // psoDistort_[2] is the last pipeline prepare() creates.
        if (!root_ || !psoDistort_[2] || !quadIb_)
        {
            return R5_UNEXPECTED;
        }
        if (sceneRtv.ptr == 0 || cameraDsv.ptr == 0 ||
            positionData.ptr == 0 || models.heap() == nullptr)
        {
            return R5_UNEXPECTED;
        }
        if (viewport.Width <= 0.0f || viewport.Height <= 0.0f ||
            scissor.right <= scissor.left ||
            scissor.bottom <= scissor.top)
        {
            return E_INVALIDARG;
        }

        try
        {
            std::size_t phase3Count = 0;
            UINT64 totalVertexBytes = 0;
            for (const level_particles::Draw& draw : stream.draws)
            {
                if (draw.phase != level_particles::Phase::Additive &&
                    draw.phase != level_particles::Phase::Sorted &&
                    draw.phase != level_particles::Phase::Distortion)
                {
                    return E_INVALIDARG;
                }
                if (draw.phase == level_particles::Phase::Distortion)
                    ++phase3Count;
                const UINT64 bytes =
                    static_cast<UINT64>(draw.vertices.size()) *
                    sizeof(level_particles::Vertex);
                if (bytes == 0 ||
                    bytes > kMaxVertexBytes - totalVertexBytes)
                {
                    return E_INVALIDARG;
                }
                totalVertexBytes += bytes;
            }
            target.issued_.reserve(stream.draws.size());
            target.phase12_.reserve(stream.draws.size() - phase3Count);
            target.distortion_.reserve(phase3Count);
            if (scene == nullptr)
                return R5_UNEXPECTED;
            // Encoded only when something composites over the scene.
            bool composites = transparent != nullptr;
            for (const level_particles::Draw& draw : stream.draws)
                composites |= draw.phase != level_particles::Phase::Distortion;
            GammaScope gamma{};
            if (composites && !sceneEncoded)
            {
                const HRESULT gammaHr = gamma.begin(*this, list, target, scene,
                    sceneRtv, viewport, scissor);
                if (FAILED(gammaHr))
                    return gammaHr;
            }
            if (stream.draws.empty())
            {
                if (transparent != nullptr)
                {
                    const HRESULT meshHr = transparent->issueBefore(list,
                        *meshes, 2u, UINT_MAX, sceneRtv, cameraDsv,
                        viewport, scissor);
                    if (FAILED(meshHr))
                        return meshHr;
                }
                return S_OK;
            }

            // Validate every draw and resolve descriptors before touching the
            // upload buffer or GPU state.
            UINT64 byteOffset = 0;
            for (const level_particles::Draw& draw : stream.draws)
            {
                const UINT quads =
                    static_cast<UINT>(draw.vertices.size() / 4u);
                const UINT64 drawBytes =
                    static_cast<UINT64>(draw.vertices.size()) *
                    sizeof(level_particles::Vertex);
                if (quads == 0 || quads > kMaxQuadsPerDraw ||
                    drawBytes > kMaxVertexBytes - byteOffset)
                {
                    return E_INVALIDARG;
                }
                const UINT blend = static_cast<UINT>(draw.blend);
                if (draw.phase == level_particles::Phase::Additive)
                {
                    if (blend != static_cast<UINT>(
                            level_particles::Blend::Add) &&
                        blend != static_cast<UINT>(
                            level_particles::Blend::AlphaAdd))
                    {
                        return E_INVALIDARG;
                    }
                }
                else if (draw.phase == level_particles::Phase::Sorted ||
                    draw.phase == level_particles::Phase::Distortion)
                {
                    if (blend != static_cast<UINT>(
                            level_particles::Blend::Alpha))
                    {
                        return E_INVALIDARG;
                    }
                }
                else
                {
                    return E_INVALIDARG;
                }
                if (!draw.image)
                    return E_INVALIDARG;
                D3D12_GPU_DESCRIPTOR_HANDLE image{};
                const HRESULT lookupHr =
                    models.lookup(draw.image.get(), image);
                if (FAILED(lookupHr) || image.ptr == 0)
                    return FAILED(lookupHr) ? lookupHr : R5_UNEXPECTED;

                Target::StagedDraw staged{};
                staged.phase = draw.phase;
                staged.byteOffset = static_cast<UINT>(byteOffset);
                staged.quads = quads;
                staged.cull = static_cast<UINT>(draw.cull);
                staged.hud = draw.hud;
                staged.image = image;
                staged.row.phase = static_cast<std::uint32_t>(draw.phase);
                staged.row.ordinal = draw.ordinal;
                staged.row.blend = static_cast<std::uint32_t>(draw.blend);
                staged.row.quads = quads;
                staged.row.imageHash = draw.image->hash;
                staged.row.vertexHash =
                    level_particles::hashVertices(draw.vertices);
                if (draw.phase == level_particles::Phase::Distortion)
                    target.distortion_.push_back(staged);
                else
                    target.phase12_.push_back(staged);
                byteOffset += drawBytes;
            }
            if (byteOffset != totalVertexBytes)
                return R5_UNEXPECTED;

            HRESULT hr = target.ensureUpload(device_);
            if (FAILED(hr))
                return hr;

            level_particle_shader::Constants constants{};
            std::memcpy(constants.viewProjection, viewProjection,
                sizeof constants.viewProjection);
            std::memcpy(constants.fogPlane, stream.fogPlane,
                sizeof constants.fogPlane);
            UploadSlice constantUpload{};
            hr = arena->constants(
                &constants, sizeof constants, constantUpload);
            if (FAILED(hr))
                return hr;
            target.pendingConstants_ = constantUpload.gpu;
            target.pendingVertexBytes_ = totalVertexBytes;
            if (level_particles::hasHud(stream))
            {
                std::memcpy(constants.viewProjection, stream.hudViewProjection,
                    sizeof constants.viewProjection);
                UploadSlice hudUpload{};
                hr = arena->constants(
                    &constants, sizeof constants, hudUpload);
                if (FAILED(hr))
                    return hr;
                target.pendingHudConstants_ = hudUpload.gpu;
            }

            // One map for all phases: copy every draw into its disjoint,
            // immutable range before any draw is issued.
            const D3D12_RANGE noRead{ 0, 0 };
            void* mapped = nullptr;
            hr = target.upload_->Map(0, &noRead, &mapped);
            if (FAILED(hr) || mapped == nullptr)
                return FAILED(hr) ? hr : E_FAIL;
            BYTE* cpu = static_cast<BYTE*>(mapped);
            UINT64 writeOffset = 0;
            for (const level_particles::Draw& draw : stream.draws)
            {
                const UINT64 drawBytes =
                    static_cast<UINT64>(draw.vertices.size()) *
                    sizeof(level_particles::Vertex);
                std::memcpy(cpu + static_cast<std::size_t>(writeOffset),
                    draw.vertices.data(),
                    static_cast<std::size_t>(drawBytes));
                writeOffset += drawBytes;
            }
            target.upload_->Unmap(0, nullptr);
            if (writeOffset != totalVertexBytes)
                return R5_UNEXPECTED;

            if (target.phase12_.empty())
            {
                if (transparent != nullptr)
                {
                    const HRESULT meshHr = transparent->issueBefore(list,
                        *meshes, 2u, UINT_MAX, sceneRtv, cameraDsv,
                        viewport, scissor);
                    if (FAILED(meshHr))
                        return meshHr;
                }
                return S_OK;
            }

            ID3D12DescriptorHeap* heap = models.heap();
            D3D12_VERTEX_BUFFER_VIEW vb{};
            vb.BufferLocation = target.upload_->GetGPUVirtualAddress();
            vb.SizeInBytes = static_cast<UINT>(totalVertexBytes);
            vb.StrideInBytes =
                static_cast<UINT>(sizeof(level_particles::Vertex));
            D3D12_INDEX_BUFFER_VIEW ib{};
            ib.BufferLocation = quadIb_->GetGPUVirtualAddress();
            ib.SizeInBytes = static_cast<UINT>(kQuadIndexBytes);
            ib.Format = DXGI_FORMAT_R16_UINT;
            if (thermalRtv.ptr) {
                hr = prepareHeat();
                if (FAILED(hr)) return hr;
            }
            auto& scenePsos = thermalRtv.ptr ? hot_ : psos_;
            bindSceneState(list, heap, constantUpload.gpu, positionData,
                vb, ib, sceneRtv, cameraDsv, viewport, scissor, nullptr);

            bool hudBound = false;
            for (const Target::StagedDraw& staged : target.phase12_)
            {
                ID3D12PipelineState* pso = nullptr;
                if (staged.phase == level_particles::Phase::Additive)
                {
                    if (staged.row.blend == static_cast<std::uint32_t>(
                            level_particles::Blend::Add))
                        pso = scenePsos[0][staged.cull].Get();
                    else if (staged.row.blend == static_cast<std::uint32_t>(
                            level_particles::Blend::AlphaAdd))
                        pso = scenePsos[1][staged.cull].Get();
                }
                else if (staged.phase == level_particles::Phase::Sorted)
                {
                    if (staged.row.blend == static_cast<std::uint32_t>(
                            level_particles::Blend::Alpha))
                        pso = scenePsos[2][staged.cull].Get();
                }
                if (pso == nullptr)
                    return R5_UNEXPECTED;
                if (transparent != nullptr &&
                    staged.phase == level_particles::Phase::Sorted)
                {
                    const HRESULT meshHr = transparent->issueBefore(list,
                        *meshes, 2u, staged.row.ordinal, sceneRtv,
                        cameraDsv, viewport, scissor);
                    if (FAILED(meshHr))
                        return meshHr;
                    bindSceneState(list, heap, constantUpload.gpu,
                        positionData, vb, ib, sceneRtv, cameraDsv,
                        viewport, scissor, pso);
                    hudBound = false;
                }
                else if (transparent != nullptr &&
                    staged.phase == level_particles::Phase::Additive)
                {
                    // M3 S9: priority-1 meshes below this sprite's ordinal.
                    const HRESULT meshHr = transparent->issueBefore(list,
                        *meshes, TransparentPass::kPhasePriority,
                        staged.row.ordinal, sceneRtv, cameraDsv, viewport,
                        scissor);
                    if (FAILED(meshHr))
                        return meshHr;
                    bindSceneState(list, heap, constantUpload.gpu,
                        positionData, vb, ib, sceneRtv, cameraDsv,
                        viewport, scissor, pso);
                    hudBound = false;
                }
                else
                {
                    list->SetPipelineState(pso);
                }
                if (staged.hud != hudBound)
                {
                    bindHud(list, target, staged.hud, viewport);
                    hudBound = staged.hud;
                }
                list->SetGraphicsRootDescriptorTable(1, staged.image);
                const UINT baseVertex = staged.byteOffset /
                    static_cast<UINT>(sizeof(level_particles::Vertex));
                list->DrawIndexedInstanced(staged.quads * kIndicesPerQuad,
                    1, 0, static_cast<INT>(baseVertex), 0);
                target.issued_.push_back(staged.row);
            }
            if (transparent != nullptr)
            {
                const HRESULT meshHr = transparent->issueBefore(list,
                    *meshes, 2u, UINT_MAX, sceneRtv, cameraDsv,
                    viewport, scissor);
                if (FAILED(meshHr))
                    return meshHr;
            }
            if (target.issued_.size() != target.phase12_.size())
                return R5_UNEXPECTED;
            target.phase12_.clear();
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

    // Issues the pending Phase 3 (Distortion) draws into the caller's mask RTV
    // using PSDistort, from the same per-view upload ranges staged by record().
    // Uses camera depth (LESS_EQUAL, no write), no cull and sampler s1 linear
    // wrap; restores nothing (the caller restores deferred state).
    // When transparent/meshes are both present, each Phase 3 sprite is
    // preceded by exactly one TransparentPass::issueBefore() for the glass
    // meshes below its ordinal, plus one UINT_MAX flush after all sprites
    // (including the empty fast path). issuedCount counts sprites only;
    // the sibling combines glass receipts separately.
    HRESULT recordDistortion(ID3D12GraphicsCommandList* list, Target& target,
        D3D12_CPU_DESCRIPTOR_HANDLE distortionRtv,
        D3D12_CPU_DESCRIPTOR_HANDLE cameraDsv,
        const ModelCache& models,
        D3D12_GPU_DESCRIPTOR_HANDLE positionData,
        const D3D12_VIEWPORT& viewport, const D3D12_RECT& scissor,
        UINT& issuedCount, TransparentPass* transparent = nullptr,
        TransparentPass::Target* meshes = nullptr) noexcept
    {
        issuedCount = 0;
        if (list == nullptr)
            return E_INVALIDARG;
        if ((transparent == nullptr) != (meshes == nullptr))
            return E_INVALIDARG;
        if (!root_ || !psoDistort_[2] || !quadIb_)
            return R5_UNEXPECTED;
        if (distortionRtv.ptr == 0 || cameraDsv.ptr == 0 ||
            positionData.ptr == 0 || models.heap() == nullptr)
        {
            return R5_UNEXPECTED;
        }
        if (viewport.Width <= 0.0f || viewport.Height <= 0.0f ||
            scissor.right <= scissor.left ||
            scissor.bottom <= scissor.top)
        {
            return E_INVALIDARG;
        }
        if (target.distortion_.empty())
        {
            if (transparent != nullptr)
            {
                const HRESULT meshHr = transparent->issueBefore(list,
                    *meshes, 3u, UINT_MAX, distortionRtv, cameraDsv,
                    viewport, scissor);
                if (FAILED(meshHr))
                    return meshHr;
            }
            return S_OK;
        }
        if (!target.upload_ || target.device_ != device_ ||
            target.pendingConstants_ == 0 ||
            target.pendingVertexBytes_ == 0 ||
            target.pendingVertexBytes_ > kMaxVertexBytes ||
            target.pendingVertexBytes_ > UINT_MAX)
        {
            return R5_UNEXPECTED;
        }
        try
        {
            ID3D12DescriptorHeap* heap = models.heap();
            D3D12_VERTEX_BUFFER_VIEW vb{};
            vb.BufferLocation = target.upload_->GetGPUVirtualAddress();
            vb.SizeInBytes = static_cast<UINT>(target.pendingVertexBytes_);
            vb.StrideInBytes =
                static_cast<UINT>(sizeof(level_particles::Vertex));
            D3D12_INDEX_BUFFER_VIEW ib{};
            ib.BufferLocation = quadIb_->GetGPUVirtualAddress();
            ib.SizeInBytes = static_cast<UINT>(kQuadIndexBytes);
            ib.Format = DXGI_FORMAT_R16_UINT;
            thermalRtv = {}; // distortion writes only the separate mask
            bindSceneState(list, heap, target.pendingConstants_,
                positionData, vb, ib, distortionRtv, cameraDsv, viewport,
                scissor, psoDistort_[0].Get());

            UINT count = 0;
            bool hudBound = false;
            for (const Target::StagedDraw& staged : target.distortion_)
            {
                const UINT64 drawBytes =
                    static_cast<UINT64>(staged.quads) * 4u *
                    sizeof(level_particles::Vertex);
                if (staged.phase != level_particles::Phase::Distortion ||
                    staged.quads == 0 ||
                    staged.quads > kMaxQuadsPerDraw ||
                    staged.image.ptr == 0 ||
                    staged.byteOffset > target.pendingVertexBytes_ ||
                    drawBytes >
                        target.pendingVertexBytes_ - staged.byteOffset)
                {
                    return R5_UNEXPECTED;
                }
                if (transparent != nullptr)
                {
                    const HRESULT meshHr = transparent->issueBefore(list,
                        *meshes, 3u, staged.row.ordinal, distortionRtv,
                        cameraDsv, viewport, scissor);
                    if (FAILED(meshHr))
                        return meshHr;
                    bindSceneState(list, heap, target.pendingConstants_,
                        positionData, vb, ib, distortionRtv, cameraDsv,
                        viewport, scissor, psoDistort_[0].Get());
                    hudBound = false;
                }
                list->SetPipelineState(psoDistort_[staged.cull].Get());
                if (staged.hud != hudBound)
                {
                    if (target.pendingHudConstants_ == 0)
                        return R5_UNEXPECTED;
                    bindHud(list, target, staged.hud, viewport);
                    hudBound = staged.hud;
                }
                list->SetGraphicsRootDescriptorTable(1, staged.image);
                const UINT baseVertex = staged.byteOffset /
                    static_cast<UINT>(sizeof(level_particles::Vertex));
                list->DrawIndexedInstanced(staged.quads * kIndicesPerQuad,
                    1, 0, static_cast<INT>(baseVertex), 0);
                target.issued_.push_back(staged.row);
                ++count;
            }
            if (transparent != nullptr)
            {
                const HRESULT meshHr = transparent->issueBefore(list,
                    *meshes, 3u, UINT_MAX, distortionRtv, cameraDsv,
                    viewport, scissor);
                if (FAILED(meshHr))
                    return meshHr;
            }
            if (count != target.distortion_.size())
                return R5_UNEXPECTED;
            issuedCount = count;
            target.distortion_.clear();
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

    // Receipt gate: issued rows must cover ALL stream phases in exact stream
    // order with matching phase, ordinal, blend, quad count and payload hashes.
    static bool verifyReceipt(const Target& target,
        const level_particles::Stream& stream) noexcept
    {
        if (!stream.active ||
            !level_particles::validate(stream, false))
        {
            return false;
        }
        const std::vector<IssuedDraw>& rows = target.issued();
        if (rows.size() != stream.draws.size())
            return false;
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            const level_particles::Draw& draw = stream.draws[i];
            const IssuedDraw& row = rows[i];
            if (!draw.image)
                return false;
            if (row.phase != static_cast<std::uint32_t>(draw.phase) ||
                row.ordinal != draw.ordinal ||
                row.blend != static_cast<std::uint32_t>(draw.blend) ||
                row.quads !=
                    static_cast<std::uint32_t>(draw.vertices.size() / 4u) ||
                row.imageHash != draw.image->hash ||
                row.vertexHash !=
                    level_particles::hashVertices(draw.vertices))
            {
                return false;
            }
        }
        return true;
    }

    static std::string receipt(const Target& target)
    {
        std::string bytes;
        bytes.reserve(target.issued().size() * kReceiptRowBytes);
        for (const IssuedDraw& row : target.issued())
        {
            appendLe32(bytes, row.phase);
            appendLe32(bytes, row.ordinal);
            appendLe32(bytes, row.blend);
            appendLe32(bytes, row.quads);
            appendLe32(bytes,
                static_cast<std::uint32_t>(row.imageHash & 0xffffffffu));
            appendLe32(bytes,
                static_cast<std::uint32_t>(row.imageHash >> 32));
            appendLe32(bytes,
                static_cast<std::uint32_t>(row.vertexHash & 0xffffffffu));
            appendLe32(bytes,
                static_cast<std::uint32_t>(row.vertexHash >> 32));
        }
        return bytes;
    }

    UINT64 count() const noexcept
    {
        return quadIb_ ? 1u : 0u;
    }

    void reset() noexcept
    {
        thermalRtv = {};
        for (auto& blend : hot_) for (auto& pso : blend) pso.Reset();
        for (auto& blend : psos_)
            for (auto& pso : blend)
                pso.Reset();
        for (auto& pso : psoDistort_)
            pso.Reset();
        psoEncode_.Reset();
        psoDecode_.Reset();
        quadIb_.Reset();
        root_.Reset();
        vs_.Reset();
        ps_.Reset();
        psDistort_.Reset();
        device_ = nullptr;
        cachedAnisotropy_ = 0;
        cachedMipBias_ = 0.0f;
        samplerCached_ = false;
    }

public:
    // Encodes the Scene plane on begin() and decodes it on every exit, so
    // the scene is linear again whatever path record() takes.
    struct GammaScope
    {
        ParticlePass* pass = nullptr;
        ID3D12GraphicsCommandList* list = nullptr;
        Target* target = nullptr;
        ID3D12Resource* scene = nullptr;
        D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
        D3D12_VIEWPORT viewport{};
        D3D12_RECT scissor{};

        HRESULT begin(ParticlePass& owner, ID3D12GraphicsCommandList* commands,
            Target& held, ID3D12Resource* resource,
            D3D12_CPU_DESCRIPTOR_HANDLE view, const D3D12_VIEWPORT& area,
            const D3D12_RECT& clip) noexcept
        {
            if (!owner.device_ || !owner.root_ || !owner.psoEncode_ || !owner.psoDecode_)
                return R5_UNEXPECTED;
            const HRESULT hr = held.ensureScratch(owner.device_, resource);
            if (FAILED(hr))
                return hr;
            pass = &owner;
            list = commands;
            target = &held;
            scene = resource;
            rtv = view;
            viewport = area;
            scissor = clip;
            pass->convert(list, *target, scene, rtv, viewport, scissor,
                pass->psoEncode_.Get(), false);
            return S_OK;
        }

        ~GammaScope()
        {
            if (pass != nullptr)
                pass->convert(list, *target, scene, rtv, viewport, scissor,
                    pass->psoDecode_.Get(), true);
        }
    };

private:
    // Scene enters and leaves in RENDER_TARGET.
    void convert(ID3D12GraphicsCommandList* list, Target& target,
        ID3D12Resource* scene, D3D12_CPU_DESCRIPTOR_HANDLE rtv,
        const D3D12_VIEWPORT& viewport, const D3D12_RECT& scissor,
        ID3D12PipelineState* pso, bool decode) noexcept
    {
        ID3D12Resource* const copy = decode ? target.scratch_.Get() : target.original_.Get();
        D3D12_RESOURCE_BARRIER barriers[2]{};
        for (D3D12_RESOURCE_BARRIER& barrier : barriers)
        {
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        }
        barriers[0].Transition.pResource = scene;
        barriers[0].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        barriers[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
        barriers[1].Transition.pResource = copy;
        barriers[1].Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        barriers[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
        list->ResourceBarrier(2, barriers);
        list->CopyResource(copy, scene);
        for (D3D12_RESOURCE_BARRIER& barrier : barriers)
            std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list->ResourceBarrier(2, barriers);

        ID3D12DescriptorHeap* heaps[1] = { target.scratchHeap_.Get() };
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(root_.Get());
        // Both tables: an unchanged root signature keeps its bindings, and a
        // table left pointing into the caller's heap is invalid here.
        const D3D12_GPU_DESCRIPTOR_HANDLE original =
            target.scratchHeap_->GetGPUDescriptorHandleForHeapStart();
        D3D12_GPU_DESCRIPTOR_HANDLE input = original;
        if (decode)
            input.ptr += device_->GetDescriptorHandleIncrementSize(
                D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        list->SetGraphicsRootDescriptorTable(1, input);
        list->SetGraphicsRootDescriptorTable(2, original);
        list->SetPipelineState(pso);
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        list->DrawInstanced(3, 1, 0, 0);
    }

    HRESULT createConvertPso(ID3D12Device* device, ID3DBlob* vs, ID3DBlob* ps,
        Microsoft::WRL::ComPtr<ID3D12PipelineState>& out)
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root_.Get();
        desc.VS = { vs->GetBufferPointer(), vs->GetBufferSize() };
        desc.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask =
            D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.SampleDesc.Count = 1;
        const HRESULT hr =
            r5_shader::graphicsPipeline(device, &desc, IID_PPV_ARGS(&out));
        return FAILED(hr) || !out ? (FAILED(hr) ? hr : E_FAIL) : S_OK;
    }

    // Switches the constants and depth range between world and HUD sprites.
    static void bindHud(ID3D12GraphicsCommandList* list, const Target& target,
        bool hud, const D3D12_VIEWPORT& viewport) noexcept
    {
        D3D12_VIEWPORT range = viewport;
        if (hud)
        {
            range.MinDepth = 0.0f;
            range.MaxDepth = level_particles::kHudMaxDepth;
        }
        list->SetGraphicsRootConstantBufferView(0,
            hud ? target.pendingHudConstants_ : target.pendingConstants_);
        list->RSSetViewports(1, &range);
    }

    // Rebinds every particle draw binding the transparent pass may have
    // disturbed: descriptor heap, root signature, frame CBV, Position table,
    // viewport, scissor, topology, VB, IB, RTV/DSV and (unless null) the PSO.
    // The caller sets the per-sprite image table after this returns.
    void bindSceneState(ID3D12GraphicsCommandList* list,
        ID3D12DescriptorHeap* heap,
        D3D12_GPU_VIRTUAL_ADDRESS constantGpu,
        D3D12_GPU_DESCRIPTOR_HANDLE positionData,
        const D3D12_VERTEX_BUFFER_VIEW& vb,
        const D3D12_INDEX_BUFFER_VIEW& ib,
        D3D12_CPU_DESCRIPTOR_HANDLE rtv,
        D3D12_CPU_DESCRIPTOR_HANDLE dsv,
        const D3D12_VIEWPORT& viewport, const D3D12_RECT& scissor,
        ID3D12PipelineState* pso) noexcept
    {
        ID3D12DescriptorHeap* heaps[1] = { heap };
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(root_.Get());
        list->SetGraphicsRootConstantBufferView(0, constantGpu);
        list->SetGraphicsRootDescriptorTable(2, positionData);
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(
            D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->IASetVertexBuffers(0, 1, &vb);
        list->IASetIndexBuffer(&ib);
        const D3D12_CPU_DESCRIPTOR_HANDLE targets[] = {rtv,thermalRtv};
        list->OMSetRenderTargets(thermalRtv.ptr ? 2 : 1, targets, FALSE, &dsv);
        if (pso != nullptr)
            list->SetPipelineState(pso);
    }

    HRESULT fail(HRESULT hr) noexcept
    {
        reset();
        return FAILED(hr) ? hr : E_FAIL;
    }

    static void appendLe32(std::string& bytes, std::uint32_t value)
    {
        for (unsigned shift = 0; shift < 32; shift += 8)
            bytes.push_back(static_cast<char>(
                (value >> shift) & 0xffu));
    }

    static HRESULT compileStage(const char* entry, const char* profile,
        Microsoft::WRL::ComPtr<ID3DBlob>& out)
    {
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS |
            D3DCOMPILE_OPTIMIZATION_LEVEL3 |
            D3DCOMPILE_WARNINGS_ARE_ERRORS;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        const HRESULT hr = r5_shader::compile(level_particle_shader::source,
            sizeof(level_particle_shader::source) - 1,
            "level_particle_shader.h", nullptr, nullptr, entry, profile,
            flags, 0, &out, &errors);
        if (FAILED(hr) || !out || out->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    static HRESULT reflectVertex(ID3DBlob* code)
    {
        if (code == nullptr)
            return E_INVALIDARG;
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection> reflection;
        HRESULT hr = D3DReflect(code->GetBufferPointer(),
            code->GetBufferSize(), IID_PPV_ARGS(&reflection));
        if (FAILED(hr) || !reflection)
            return FAILED(hr) ? hr : E_FAIL;
        D3D12_SHADER_DESC shader{};
        hr = reflection->GetDesc(&shader);
        if (FAILED(hr) || shader.ConstantBuffers != 1 ||
            shader.BoundResources != 1)
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        D3D12_SHADER_INPUT_BIND_DESC bind{};
        hr = reflection->GetResourceBindingDesc(0, &bind);
        if (FAILED(hr) || bind.Type != D3D_SIT_CBUFFER ||
            bind.BindPoint != 0 || bind.BindCount != 1 ||
            bind.Space != 0 || bind.Name == nullptr ||
            std::strcmp(bind.Name, "ParticleConstants") != 0)
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        ID3D12ShaderReflectionConstantBuffer* buffer =
            reflection->GetConstantBufferByIndex(0);
        if (buffer == nullptr)
            return R5_UNEXPECTED;
        D3D12_SHADER_BUFFER_DESC bufferDesc{};
        hr = buffer->GetDesc(&bufferDesc);
        if (FAILED(hr))
            return hr;
        if (bufferDesc.Size !=
                sizeof(level_particle_shader::Constants) ||
            bufferDesc.Variables != 2)
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        const char* names[2] = { "viewProjection", "fogPlane" };
        const UINT offsets[2] = { 0, 64 };
        const UINT sizes[2] = { 64, 16 };
        for (UINT i = 0; i < 2; ++i)
        {
            ID3D12ShaderReflectionVariable* variable =
                buffer->GetVariableByName(names[i]);
            if (variable == nullptr)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            D3D12_SHADER_VARIABLE_DESC variableDesc{};
            hr = variable->GetDesc(&variableDesc);
            if (FAILED(hr))
                return hr;
            if (variableDesc.StartOffset != offsets[i] ||
                variableDesc.Size != sizes[i])
            {
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            }
        }
        return S_OK;
    }

    static HRESULT reflectPixelMain(ID3DBlob* code)
    {
        if (code == nullptr)
            return E_INVALIDARG;
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection> reflection;
        HRESULT hr = D3DReflect(code->GetBufferPointer(),
            code->GetBufferSize(), IID_PPV_ARGS(&reflection));
        if (FAILED(hr) || !reflection)
            return FAILED(hr) ? hr : E_FAIL;
        D3D12_SHADER_DESC shader{};
        hr = reflection->GetDesc(&shader);
        if (FAILED(hr) || shader.ConstantBuffers != 0 ||
            shader.BoundResources != 3)
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        bool sprite = false;
        bool position = false;
        bool sampler = false;
        for (UINT i = 0; i < shader.BoundResources; ++i)
        {
            D3D12_SHADER_INPUT_BIND_DESC bind{};
            hr = reflection->GetResourceBindingDesc(i, &bind);
            if (FAILED(hr) || bind.BindCount != 1 || bind.Space != 0)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            if (bind.Type == D3D_SIT_TEXTURE && bind.BindPoint == 0 &&
                bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D)
                sprite = true;
            else if (bind.Type == D3D_SIT_TEXTURE && bind.BindPoint == 1 &&
                bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D)
                position = true;
            else if (bind.Type == D3D_SIT_SAMPLER && bind.BindPoint == 0)
                sampler = true;
            else
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        return sprite && position && sampler
            ? S_OK : HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    }

    static HRESULT reflectPixelDistort(ID3DBlob* code)
    {
        if (code == nullptr)
            return E_INVALIDARG;
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection> reflection;
        HRESULT hr = D3DReflect(code->GetBufferPointer(),
            code->GetBufferSize(), IID_PPV_ARGS(&reflection));
        if (FAILED(hr) || !reflection)
            return FAILED(hr) ? hr : E_FAIL;
        D3D12_SHADER_DESC shader{};
        hr = reflection->GetDesc(&shader);
        if (FAILED(hr) || shader.ConstantBuffers != 0 ||
            shader.BoundResources != 2)
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        bool sprite = false;
        bool sampler = false;
        for (UINT i = 0; i < shader.BoundResources; ++i)
        {
            D3D12_SHADER_INPUT_BIND_DESC bind{};
            hr = reflection->GetResourceBindingDesc(i, &bind);
            if (FAILED(hr) || bind.BindCount != 1 || bind.Space != 0)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            if (bind.Type == D3D_SIT_TEXTURE && bind.BindPoint == 0 &&
                bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D)
                sprite = true;
            else if (bind.Type == D3D_SIT_SAMPLER && bind.BindPoint == 1)
                sampler = true;
            else
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        return sprite && sampler
            ? S_OK : HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    }

    HRESULT createRoot(ID3D12Device* device)
    {
        D3D12_DESCRIPTOR_RANGE range0{};
        range0.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        range0.NumDescriptors = 1;
        range0.BaseShaderRegister = 0;
        range0.RegisterSpace = 0;
        range0.OffsetInDescriptorsFromTableStart = 0;
        D3D12_DESCRIPTOR_RANGE range1{};
        range1.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        range1.NumDescriptors = 1;
        range1.BaseShaderRegister = 1;
        range1.RegisterSpace = 0;
        range1.OffsetInDescriptorsFromTableStart = 0;

        D3D12_ROOT_PARAMETER params[3]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[0].Descriptor.ShaderRegister = 0;
        params[0].Descriptor.RegisterSpace = 0;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        params[1].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable.NumDescriptorRanges = 1;
        params[1].DescriptorTable.pDescriptorRanges = &range0;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[2].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[2].DescriptorTable.NumDescriptorRanges = 1;
        params[2].DescriptorTable.pDescriptorRanges = &range1;
        params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_STATIC_SAMPLER_DESC samplers[2]{};
        samplers[0].Filter = D3D12_FILTER_ANISOTROPIC;
        samplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplers[0].MipLODBias = cachedMipBias_;
        samplers[0].MaxAnisotropy = cachedAnisotropy_;
        samplers[0].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        samplers[0].BorderColor =
            D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK;
        samplers[0].MinLOD = 0.0f;
        samplers[0].MaxLOD = D3D12_FLOAT32_MAX;
        samplers[0].ShaderRegister = 0;
        samplers[0].RegisterSpace = 0;
        samplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        samplers[1].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        samplers[1].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplers[1].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplers[1].MipLODBias = r5_sampler::mainMipBias();
        samplers[1].MaxAnisotropy = 1;
        samplers[1].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        samplers[1].BorderColor =
            D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK;
        samplers[1].MinLOD = 0.0f;
        samplers[1].MaxLOD = D3D12_FLOAT32_MAX;
        samplers[1].ShaderRegister = 1;
        samplers[1].RegisterSpace = 0;
        samplers[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_ROOT_SIGNATURE_DESC rootDesc{};
        rootDesc.NumParameters = 3;
        rootDesc.pParameters = params;
        rootDesc.NumStaticSamplers = 2;
        rootDesc.pStaticSamplers = samplers;
        rootDesc.Flags =
            D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;
        Microsoft::WRL::ComPtr<ID3DBlob> blob;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = D3D12SerializeRootSignature(
            &rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors);
        if (FAILED(hr) || !blob || blob->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        hr = device->CreateRootSignature(0, blob->GetBufferPointer(),
            blob->GetBufferSize(), IID_PPV_ARGS(&root_));
        return FAILED(hr) || !root_
            ? (FAILED(hr) ? hr : E_FAIL) : S_OK;
    }

    HRESULT createQuadIndices(ID3D12Device* device)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_UPLOAD;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = kQuadIndexBytes;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        Microsoft::WRL::ComPtr<ID3D12Resource> indices;
        HRESULT hr = device->CreateCommittedResource(&heap,
            D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
            IID_PPV_ARGS(&indices));
        if (FAILED(hr) || !indices)
            return FAILED(hr) ? hr : E_FAIL;
        const D3D12_RANGE noRead{ 0, 0 };
        void* mapped = nullptr;
        hr = indices->Map(0, &noRead, &mapped);
        if (FAILED(hr) || mapped == nullptr)
            return FAILED(hr) ? hr : E_FAIL;
        std::uint16_t* out = static_cast<std::uint16_t*>(mapped);
        std::size_t cursor = 0;
        for (UINT quad = 0; quad < kMaxQuadsPerDraw; ++quad)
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

    HRESULT createPso(ID3D12Device* device, ID3DBlob* vs, ID3DBlob* ps,
        D3D12_BLEND srcBlend, D3D12_BLEND destBlend, D3D12_CULL_MODE cull,
        Microsoft::WRL::ComPtr<ID3D12PipelineState>& out, bool thermal = false)
    {
        static const D3D12_INPUT_ELEMENT_DESC input[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 16,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root_.Get();
        desc.VS.pShaderBytecode = vs->GetBufferPointer();
        desc.VS.BytecodeLength = vs->GetBufferSize();
        desc.PS.pShaderBytecode = ps->GetBufferPointer();
        desc.PS.BytecodeLength = ps->GetBufferSize();
        desc.InputLayout.pInputElementDescs = input;
        desc.InputLayout.NumElements =
            static_cast<UINT>(sizeof(input) / sizeof(input[0]));
        desc.BlendState.IndependentBlendEnable = FALSE;
        D3D12_RENDER_TARGET_BLEND_DESC& blend =
            desc.BlendState.RenderTarget[0];
        blend.BlendEnable = TRUE;
        blend.SrcBlend = srcBlend;
        blend.DestBlend = destBlend;
        blend.BlendOp = D3D12_BLEND_OP_ADD;
        blend.SrcBlendAlpha = srcBlend;
        blend.DestBlendAlpha = destBlend;
        blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        blend.LogicOpEnable = FALSE;
        blend.LogicOp = D3D12_LOGIC_OP_NOOP;
        blend.RenderTargetWriteMask =
            D3D12_COLOR_WRITE_ENABLE_RED |
            D3D12_COLOR_WRITE_ENABLE_GREEN |
            D3D12_COLOR_WRITE_ENABLE_BLUE;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = cull;
        desc.RasterizerState.FrontCounterClockwise = FALSE;
        desc.RasterizerState.DepthBias = 0;
        desc.RasterizerState.DepthBiasClamp = 0.0f;
        desc.RasterizerState.SlopeScaledDepthBias = 0.0f;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.RasterizerState.MultisampleEnable = FALSE;
        desc.RasterizerState.AntialiasedLineEnable = FALSE;
        desc.RasterizerState.ForcedSampleCount = 0;
        desc.RasterizerState.ConservativeRaster =
            D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
        desc.DepthStencilState.DepthEnable = TRUE;
        desc.DepthStencilState.DepthWriteMask =
            D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.DepthStencilState.DepthFunc =
            D3D12_COMPARISON_FUNC_LESS_EQUAL;
        desc.DepthStencilState.StencilEnable = FALSE;
        desc.IBStripCutValue =
            D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
        desc.PrimitiveTopologyType =
            D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = thermal ? 2 : 1;
        if (thermal) desc.RTVFormats[1] = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        const HRESULT hr = r5_shader::graphicsPipeline(device,
            &desc, IID_PPV_ARGS(&out));
        return FAILED(hr) || !out
            ? (FAILED(hr) ? hr : E_FAIL) : S_OK;
    }

    // Phase 3 distortion mask PSO: PSDistort into RGBA8_UNORM, camera depth
    // LESS_EQUAL with writes disabled, the draw's cull mode and SRC_ALPHA / INV_SRC_ALPHA
    // ADD on RGB and A (write mask all channels). Sampler s1 stays linear wrap.
    HRESULT createDistortionPso(ID3D12Device* device, ID3DBlob* vs, ID3DBlob* ps,
        D3D12_CULL_MODE cull, Microsoft::WRL::ComPtr<ID3D12PipelineState>& out)
    {
        static const D3D12_INPUT_ELEMENT_DESC input[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 16,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root_.Get();
        desc.VS.pShaderBytecode = vs->GetBufferPointer();
        desc.VS.BytecodeLength = vs->GetBufferSize();
        desc.PS.pShaderBytecode = ps->GetBufferPointer();
        desc.PS.BytecodeLength = ps->GetBufferSize();
        desc.InputLayout.pInputElementDescs = input;
        desc.InputLayout.NumElements =
            static_cast<UINT>(sizeof(input) / sizeof(input[0]));
        desc.BlendState.IndependentBlendEnable = FALSE;
        D3D12_RENDER_TARGET_BLEND_DESC& blend =
            desc.BlendState.RenderTarget[0];
        blend.BlendEnable = TRUE;
        blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        blend.BlendOp = D3D12_BLEND_OP_ADD;
        blend.SrcBlendAlpha = D3D12_BLEND_SRC_ALPHA;
        blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        blend.LogicOpEnable = FALSE;
        blend.LogicOp = D3D12_LOGIC_OP_NOOP;
        blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = cull;
        desc.RasterizerState.FrontCounterClockwise = FALSE;
        desc.RasterizerState.DepthBias = 0;
        desc.RasterizerState.DepthBiasClamp = 0.0f;
        desc.RasterizerState.SlopeScaledDepthBias = 0.0f;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.RasterizerState.MultisampleEnable = FALSE;
        desc.RasterizerState.AntialiasedLineEnable = FALSE;
        desc.RasterizerState.ForcedSampleCount = 0;
        desc.RasterizerState.ConservativeRaster =
            D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
        desc.DepthStencilState.DepthEnable = TRUE;
        desc.DepthStencilState.DepthWriteMask =
            D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.DepthStencilState.DepthFunc =
            D3D12_COMPARISON_FUNC_LESS_EQUAL;
        desc.DepthStencilState.StencilEnable = FALSE;
        desc.IBStripCutValue =
            D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
        desc.PrimitiveTopologyType =
            D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        const HRESULT hr = r5_shader::graphicsPipeline(device,
            &desc, IID_PPV_ARGS(&out));
        return FAILED(hr) || !out
            ? (FAILED(hr) ? hr : E_FAIL) : S_OK;
    }

    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> hot_[3][3];
    Microsoft::WRL::ComPtr<ID3D12PipelineState> psos_[3][3]; // [blend][cull]
    Microsoft::WRL::ComPtr<ID3D12PipelineState> psoDistort_[3]; // [cull]
    Microsoft::WRL::ComPtr<ID3D12PipelineState> psoEncode_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> psoDecode_;
    Microsoft::WRL::ComPtr<ID3D12Resource> quadIb_;
    Microsoft::WRL::ComPtr<ID3DBlob> vs_;
    Microsoft::WRL::ComPtr<ID3DBlob> ps_;
    Microsoft::WRL::ComPtr<ID3DBlob> psDistort_;
    ID3D12Device* device_ = nullptr;
    UINT cachedAnisotropy_ = 0;
    float cachedMipBias_ = 0.0f;
    bool samplerCached_ = false;
};

} // namespace r5::native
