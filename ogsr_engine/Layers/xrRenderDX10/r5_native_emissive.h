#pragma once

// r5_native_emissive.h — N7 M4 native emissive / lamp deferred pass recorder.
//
// Standalone header-only unit. Only the Windows SDK, the level_emissive
// contract, the landed EmissivePipeline, the frame arena, the resident
// ModelCache, the shared ShadowModels mesh cache and the level texture
// tables are used. C++20, NOMINMAX, namespace r5::native. CPU-recorded
// D3D12 work only: no submits, no waits, no D3D11, no readbacks; no
// exceptions escape; no global state; no View dependency.
//
// One EmissivePass owns one EmissivePipeline, prepared lazily on the first
// record() and released by reset() while the queue is idle. It owns no
// targets and no mesh or image resources: meshes come from the caller's
// ShadowModels (same device and stream.generation pin, no cache copy), base
// images from the ModelCache.
//
// record() draws the validated stream in stream order into the caller's
// accumulation target. Unless pip, it then clears the bloom target to black
// (even for an empty stream) and replays every draw there in the same order.
// Accumulation is never cleared here. Per draw:
//  * the 34 b0 DWORDs are world (16), vp (16), mode and affects bits;
//  * skinned draws (one bone) upload one 6144-byte zero-padded palette from
//    the arena (256 aligned) once, and both passes reuse its GPU address;
//    rigid draws never bind b1;
//  * the base image SRV is the ModelCache entry; the sampler is the first
//    handle of the level sampler heap, bound like r5_native_model_bind.h;
//  * one DrawIndexedInstanced(count, 1, first, 0, 0) per draw;
//  * Detector3 draws also bind the numbers SRV (t1) and one arena upload of
//    stream.detector (b2) shared by the stream (Claude Sonnet 5.6).
// Preflight (mesh views, base images, palettes) runs before any command is
// recorded, so a preflight failure records nothing.
//
// Sampled only: after each real draw, exactly 17 words are appended:
// pass (0 accum, 1 bloom), ordinal, mode, influences, type, child, first,
// count, vertices, mesh VB size, mesh IB size, lod bits, meshHash lo/hi,
// baseHash lo/hi, affects bits. issued is cleared on entry and on every
// failure, and reserved once before any work.
//
// Caller contract: viewport and scissor set; the RTVs in RENDER_TARGET and
// the camera depth in DEPTH_WRITE; bloomRtv.ptr == 0 if and only if pip.
//
// Failure model: null pointers, a missing accum or dsv RTV, or a bloomRtv
// that disagrees with pip report E_POINTER / E_INVALIDARG; an inactive
// stream reports E_UNEXPECTED; a stream failing level_emissive::validate
// (inspect false) reports E_INVALIDARG; a meshViews failure propagates; a
// missing base image, heap or PSO reports E_UNEXPECTED; a pipeline on
// another device reports E_UNEXPECTED; arena and reserve exhaustion report
// E_OUTOFMEMORY or propagate.
//
// Author: Claude Haiku 5.5 (Anthropic, T3 Code)

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>

#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <vector>

#include "../../Include/level_emissive.h"
#include "../../Include/level_skin.h"
#include "r5_native_arena.h"
#include "r5_native_emissive_pipeline.h"
#include "r5_native_models.h"
#include "r5_native_shadow_models.h"
#include "r5_native_textures.h"

#include "r5_native_fail.h"

namespace r5::native
{

class EmissivePass
{
public:
    // Appended words per sampled draw; see the file contract above.
    static constexpr std::uint32_t kReceiptWords = 17;

    EmissivePass() = default;
    EmissivePass(const EmissivePass&) = delete;
    EmissivePass& operator=(const EmissivePass&) = delete;
    EmissivePass(EmissivePass&&) noexcept = default;
    EmissivePass& operator=(EmissivePass&&) noexcept = default;
    ~EmissivePass() = default;

    // Releases the owned pipeline. Call only while the queue is idle for
    // this instance. Idempotent.
    void reset() noexcept
    {
        pipeline_.reset();
    }

    // Records one emissive/lamp stream; see the file contract above.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        FrameArena* arena, ShadowModels& meshes, const ModelCache& models,
        const level_emissive::Stream& stream, const float* vp, bool pip,
        D3D12_CPU_DESCRIPTOR_HANDLE accumRtv, D3D12_CPU_DESCRIPTOR_HANDLE bloomRtv,
        D3D12_CPU_DESCRIPTOR_HANDLE dsv, bool sampled,
        std::vector<std::uint32_t>& issued, const D3D12_VIEWPORT& viewport) noexcept
    {
        issued.clear();
        HRESULT hr = E_FAIL;
        try
        {
            hr = recordPasses(device, list, arena, meshes, models, stream, vp,
                pip, accumRtv, bloomRtv, dsv, sampled, issued, viewport);
        }
        catch (const std::bad_alloc&)
        {
            hr = E_OUTOFMEMORY;
        }
        catch (...)
        {
            hr = E_FAIL;
        }
        if (FAILED(hr))
            issued.clear();
        return hr;
    }

private:
    struct Prepared
    {
        D3D12_VERTEX_BUFFER_VIEW vbv{};
        D3D12_INDEX_BUFFER_VIEW ibv{};
        D3D12_GPU_DESCRIPTOR_HANDLE albedo{};
        D3D12_GPU_VIRTUAL_ADDRESS palette = 0;
        D3D12_GPU_DESCRIPTOR_HANDLE numbers{};
    };

    HRESULT recordPasses(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        FrameArena* arena, ShadowModels& meshes, const ModelCache& models,
        const level_emissive::Stream& stream, const float* vp, bool pip,
        D3D12_CPU_DESCRIPTOR_HANDLE accumRtv, D3D12_CPU_DESCRIPTOR_HANDLE bloomRtv,
        D3D12_CPU_DESCRIPTOR_HANDLE dsv, bool sampled,
        std::vector<std::uint32_t>& issued, const D3D12_VIEWPORT& viewport)
    {
        if (device == nullptr || list == nullptr || arena == nullptr || vp == nullptr)
            return E_POINTER;
        if (accumRtv.ptr == 0 || dsv.ptr == 0)
            return E_POINTER;
        if (pip ? bloomRtv.ptr != 0 : bloomRtv.ptr == 0)
            return E_INVALIDARG;
        if (!stream.active)
            return R5_UNEXPECTED;
        if (!level_emissive::validate(stream, vp, false))
            return E_INVALIDARG;

        HRESULT hr = pipeline_.prepare(device);
        if (FAILED(hr))
            return hr;
        ID3D12RootSignature* root = pipeline_.root();
        if (root == nullptr)
            return R5_UNEXPECTED;

        // Same tables as r5_native_model_bind.h: the model SRV heap first,
        // then the level sampler heap whose first handle is the s0 table.
        ID3D12DescriptorHeap* textures = nullptr;
        ID3D12DescriptorHeap* samplers = nullptr;
        hr = textureTables(&textures, &samplers);
        if (FAILED(hr))
            return hr;
        if (samplers == nullptr)
            return E_FAIL;
        ID3D12DescriptorHeap* modelHeap = models.heap();
        if (modelHeap == nullptr)
            return R5_UNEXPECTED;

        const std::size_t draws = stream.draws.size();
        const std::uint32_t passes = pip ? 1u : 2u;
        if (sampled)
        {
            const std::uint64_t words = static_cast<std::uint64_t>(passes) *
                static_cast<std::uint64_t>(draws) *
                static_cast<std::uint64_t>(kReceiptWords);
            if (words > static_cast<std::uint64_t>((std::numeric_limits<std::size_t>::max)()))
                return E_INVALIDARG;
            try
            {
                issued.reserve(static_cast<std::size_t>(words));
            }
            catch (const std::bad_alloc&)
            {
                return E_OUTOFMEMORY;
            }
        }

        // Preflight: resident views, base images and per-draw palettes
        // before the first command is recorded.
        std::vector<Prepared> prepared;
        prepared.reserve(draws);
        D3D12_GPU_VIRTUAL_ADDRESS detector = 0;
        for (std::size_t i = 0; i < draws; ++i)
        {
            const level_emissive::Draw& d = stream.draws[i];
            const level_shadow_model::Draw& g = d.geometry;
            Prepared p{};
            hr = meshes.meshViews(device, stream.generation, g.mesh, p.vbv, p.ibv);
            if (FAILED(hr))
                return hr;
            hr = models.lookup(d.base.get(), p.albedo);
            if (FAILED(hr) || p.albedo.ptr == 0)
                return R5_UNEXPECTED;
            if (d.mode == level_emissive::Mode::Detector3)
            {
                hr = models.lookup(d.numbers.get(), p.numbers);
                if (FAILED(hr) || p.numbers.ptr == 0)
                    return R5_UNEXPECTED;
                if (detector == 0)
                {
                    UploadSlice staged{};
                    hr = arena->upload(sizeof(level_emissive::Detector), 256, staged);
                    if (FAILED(hr))
                        return hr;
                    if (staged.cpu == nullptr)
                        return R5_UNEXPECTED;
                    std::memcpy(staged.cpu, &stream.detector, sizeof(level_emissive::Detector));
                    detector = staged.gpu;
                }
            }
            if (g.mesh->influences != 0u)
            {
                hr = uploadPalette(arena, g.palette, p.palette);
                if (FAILED(hr))
                    return hr;
            }
            prepared.push_back(p);
        }

        ID3D12DescriptorHeap* heaps[2] = {modelHeap, samplers};
        list->SetDescriptorHeaps(2, heaps);
        list->SetGraphicsRootSignature(root);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->SetGraphicsRootDescriptorTable(EmissivePipeline::kTableSampler,
            samplers->GetGPUDescriptorHandleForHeapStart());

        for (std::uint32_t pass = 0; pass < passes; ++pass)
        {
            const bool bloom = (pass == 1u);
            if (bloom)
            {
                // Bloom is cleared even when the stream is empty.
                const FLOAT black[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                list->ClearRenderTargetView(bloomRtv, black, 0, nullptr);
            }
            const D3D12_CPU_DESCRIPTOR_HANDLE rtv = bloom ? bloomRtv : accumRtv;
            list->OMSetRenderTargets(1, &rtv, FALSE, &dsv);

            for (std::size_t i = 0; i < draws; ++i)
            {
                const level_emissive::Draw& d = stream.draws[i];
                const level_shadow_model::Draw& g = d.geometry;
                const Prepared& p = prepared[i];
                const std::uint32_t influences = g.mesh->influences;

                ID3D12PipelineState* pso = pipeline_.pso(influences, bloom,
                    d.mode == level_emissive::Mode::Red, d.mode == level_emissive::Mode::Detector3);
                if (pso == nullptr)
                    return R5_UNEXPECTED;
                list->SetPipelineState(pso);

                // b0: world, vp, mode, affects bits (34 DWORDs).
                std::uint32_t b0[EmissivePipeline::kConstantDwords]{};
                std::memcpy(b0, g.world, 64);
                std::memcpy(b0 + 16, d.hud ? stream.hudViewProjection : vp, 64);
                D3D12_VIEWPORT range = viewport;
                if (d.hud)
                    range.MaxDepth = level_emissive::kHudMaxDepth;
                list->RSSetViewports(1, &range);
                b0[32] = static_cast<std::uint32_t>(d.mode);
                b0[33] = bitsOf(stream.affects);
                list->SetGraphicsRoot32BitConstants(EmissivePipeline::kRootConstants,
                    EmissivePipeline::kConstantDwords, b0, 0);

                if (influences != 0u)
                    list->SetGraphicsRootConstantBufferView(EmissivePipeline::kRootPalette,
                        p.palette);
                list->SetGraphicsRootDescriptorTable(EmissivePipeline::kTableAlbedo,
                    p.albedo);
                if (d.mode == level_emissive::Mode::Detector3)
                {
                    list->SetGraphicsRootConstantBufferView(EmissivePipeline::kRootDetector,
                        detector);
                    list->SetGraphicsRootDescriptorTable(EmissivePipeline::kTableNumbers,
                        p.numbers);
                }

                list->IASetVertexBuffers(0, 1, &p.vbv);
                list->IASetIndexBuffer(&p.ibv);
                list->DrawIndexedInstanced(g.count, 1, g.first, 0, 0);

                if (sampled)
                    appendReceipt(pass, d, stream.affects, issued);
            }
        }
        return S_OK;
    }

    // One zero-padded 6144-byte palette per skinned draw, 256 aligned, from
    // the frame arena. Rigid draws never call this.
    static HRESULT uploadPalette(FrameArena* arena,
        const std::vector<level_skin::Bone>& palette, D3D12_GPU_VIRTUAL_ADDRESS& gpu)
    {
        gpu = 0;
        if (arena == nullptr)
            return E_POINTER;
        if (palette.size() > EmissivePipeline::kPaletteBones)
            return E_INVALIDARG;
        const std::uint64_t palBytes = static_cast<std::uint64_t>(palette.size()) * 48ULL;
        UploadSlice staged{};
        HRESULT hr = arena->upload(ShadowModels::kPaletteBytes, 256, staged);
        if (FAILED(hr))
            return hr;
        if (staged.cpu == nullptr)
            return R5_UNEXPECTED;
        if (palBytes != 0)
            std::memcpy(staged.cpu, palette.data(), static_cast<std::size_t>(palBytes));
        std::memset(staged.cpu + static_cast<std::size_t>(palBytes), 0,
            static_cast<std::size_t>(ShadowModels::kPaletteBytes - palBytes));
        gpu = staged.gpu;
        return S_OK;
    }

    // Exactly kReceiptWords words, bitcast from the values just issued.
    static void appendReceipt(std::uint32_t pass, const level_emissive::Draw& d,
        float affects, std::vector<std::uint32_t>& issued)
    {
        const level_shadow_model::Draw& g = d.geometry;
        const std::uint64_t meshHash = g.mesh->hash;
        const std::uint64_t baseHash = static_cast<std::uint64_t>(d.base->hash);
        const std::uint32_t head[kReceiptWords] = {
            pass,
            g.ordinal,
            static_cast<std::uint32_t>(d.mode),
            g.mesh->influences,
            g.type,
            g.child,
            g.first,
            g.count,
            g.vertices,
            static_cast<std::uint32_t>(g.mesh->vb.size()),
            static_cast<std::uint32_t>(g.mesh->ib.size()),
            bitsOf(g.lod),
            static_cast<std::uint32_t>(meshHash),
            static_cast<std::uint32_t>(meshHash >> 32),
            static_cast<std::uint32_t>(baseHash),
            static_cast<std::uint32_t>(baseHash >> 32),
            bitsOf(affects),
        };
        issued.insert(issued.end(), head, head + kReceiptWords);
    }

    static std::uint32_t bitsOf(float v) noexcept
    {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &v, sizeof(bits));
        return bits;
    }

    EmissivePipeline pipeline_;
};

} // namespace r5::native
