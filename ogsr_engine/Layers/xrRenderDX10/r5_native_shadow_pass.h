#pragma once

// r5_native_shadow_pass.h — N7 M2 A static + tree sun-shadow depth recorder.
//
// Standalone header-only unit. No PCH, no engine includes beyond the
// level_shadow contract and the landed Shadow/ShadowTree pipeline, targets,
// arena and level/texture lookup declarations — only the Windows SDK, WRL
// and the C++ standard library. C++20, NOMINMAX, namespace r5::native.
// CPU-recorded D3D12 work only: no submits, no waits, no D3D11, no target
// ownership; no exceptions escape; no global state.
//
// One ShadowPass owns its ShadowPipeline (statics) and ShadowTreePipeline
// (trees) and draws the validated static + tree stream into the
// caller-owned ShadowTargets (one depth map per cascade). The caller
// validates the stream just before record(), owns the targets, their
// ensure()/fence discipline, the retired frame arena and the
// viewport/heap rebind afterwards. Per cascade the pass sets
// viewport/scissor from the target edge, clears the single DSV to 1.0
// (no RTVs), then walks statics and tree batches in one ordinal merge
// followed by every model draw of the cascade in stream order: each
// static/tree draw binds its own depth-only PSO and root signature,
// pushes the 17 root DWORDs (row-major cascade transform plus the
// draw's alphaRef word) and issues one indexed draw per static or one
// instanced indexed draw per tree batch. Cutout/branch draws sample the
// real stage-0 image through pixel t0; opaque draws reuse the first
// resolvable cutout image as a valid fallback t0 when one exists (their
// depth VS never reads it). Tree batches stage their 64-byte instance
// rows into the caller-owned retired frame arena (upload size/16, one
// 64 B memcpy per row from the validated source, never a WC read-back)
// and bind that staging as per-instance TEXCOORD1..4 at stride 64; the
// wind table (VS t1) and the 12 wind DWORDs (direction, velocity, 0, 0,
// anim.xyz, 0, setup.xyzw, built as independent float words) come from
// the stream wind. Every root/PSO switch rebinds the new root plus its
// own constants, descriptor tables, DSV state and vertex/index views, so
// back-and-forth static/tree interleaves draw correctly. Only when
// sampled does the pass append receipts — 16 words per static draw and,
// per tree batch, the same 16 words plus kind and instanceCount plus 16
// bitcast words per staged instance row — computed from the payload
// actually copied — and per model draw 65 words plus 12 per palette row
// through ShadowModels, which binds the camera ModelCache heap itself;
// afterwards the pass restores the static level-texture heap and drops
// every cached static/tree root binding, so no stale heap, root, PSO
// or DSV state survives into the next cascade — then captures once
// after all 3 cascades. The model mesh cache is shared across cascades,
// frames and views and released only on reset(), never on a record
// failure path.
//
// Author — Muse Spark 1.3 (T3 Code harness).
// N7 M2 models (L) by Muse Spark 1.3 (T3 Code harness).
// N7 M4 modelCache() accessor by Claude Haiku 5.5 (Anthropic, T3 Code).

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

#include "../../Include/level_shadow.h"
#include "r5_native_arena.h"
#include "r5_native_level.h"
#include "r5_native_models.h"
#if defined(OGSR_N7_SHADOW_CONTROLS)
#include "r5_native_shadow_control.h"
#endif
#include "../../Include/level_local.h"
#include "r5_native_shadow_models.h"
#include "r5_native_shadow_pipeline.h"
#include "r5_native_shadow_targets.h"
#include "r5_native_shadow_tree_pipeline.h"
#include "r5_native_textures.h"

#include "r5_native_fail.h"

namespace r5::native
{

class ShadowPass
{
public:
    ShadowPass() = default;
    ShadowPass(const ShadowPass&) = delete;
    ShadowPass& operator=(const ShadowPass&) = delete;
    ShadowPass(ShadowPass&&) noexcept = default;
    ShadowPass& operator=(ShadowPass&&) noexcept = default;
    ~ShadowPass() = default;

    // Releases all owned pipelines including the model mesh cache. Call
    // only while the queue is idle.
    void reset() noexcept
    {
        pipeline_.reset();
        treePipeline_.reset();
        models_.reset();
    }

    // Owned model mesh/buffer count, released only on reset().
    UINT64 modelCount() const noexcept { return models_.count(); }

    // N7 M4: the owned shadow mesh cache, shared with the emissive pass.
    // Lifetime and reset() stay with this pass.
    ShadowModels& modelCache() noexcept { return models_; }

    // Records all three cascades in order; see the file contract above.
    // Clears issued[3], treeIssued[3] and modelIssued[3] first; only
    // sampled appends receipts and captures. arena stages the tree
    // instance rows and the model palettes and must outlive the
    // submission (the caller passes its retired frame arena). models is
    // the camera ModelCache carrying the staged shadow-model alpha
    // images; the pass never releases it.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        const level_shadow::Stream& stream, ShadowTargets& targets,
        bool sampled, std::vector<std::uint32_t>(&issued)[3],
        FrameArena* arena, std::vector<std::uint32_t>(&treeIssued)[3],
        const ModelCache& models,
        std::vector<std::uint32_t>(&modelIssued)[3]
#if defined(OGSR_N7_SHADOW_CONTROLS)
        , ShadowControl& control
#endif
        ) noexcept
    {
        for (unsigned i = 0; i < 3; ++i)
        {
            issued[i].clear();
            treeIssued[i].clear();
            modelIssued[i].clear();
        }
        if (device == nullptr || list == nullptr)
            return E_INVALIDARG;
        if (!stream.active)
            return sampled ? R5_UNEXPECTED : S_OK;
        if (arena == nullptr)
            return E_INVALIDARG;

        HRESULT hr = pipeline_.prepare(device);
        if (FAILED(hr))
            return hr;
        hr = treePipeline_.prepare(device);
        if (FAILED(hr))
            return hr;
        ID3D12RootSignature* staticRoot = pipeline_.root();
        ID3D12RootSignature* treeRoot = treePipeline_.root();
        if (staticRoot == nullptr || treeRoot == nullptr)
            return R5_UNEXPECTED;

        ID3D12DescriptorHeap* srvHeap = nullptr;
        ID3D12DescriptorHeap* samplerHeap = nullptr;
        hr = textureTables(&srvHeap, &samplerHeap);
        if (FAILED(hr) || srvHeap == nullptr)
            return FAILED(hr) ? hr : R5_UNEXPECTED;
        const D3D12_DESCRIPTOR_HEAP_DESC heapDesc = srvHeap->GetDesc();
        if (heapDesc.Type != D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV ||
            !(heapDesc.Flags & D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE))
            return R5_UNEXPECTED;

        list->SetDescriptorHeaps(1, &srvHeap);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        // Fallback t0 for opaque draws: first resolvable cutout image in
        // the stream. Absent only when no static texture resolves, in
        // which case opaque draws (whose VS never reads t0) bind none.
        D3D12_GPU_DESCRIPTOR_HANDLE fallback{};
        for (unsigned c = 0; c < 3 && fallback.ptr == 0; ++c)
        {
            for (const level_shadow::Static& draw : stream.cascades[c].statics)
            {
                if (draw.mode != level_shadow::Mode::Cutout)
                    continue;
                if (resolveT0(draw.image, nullptr, &fallback))
                    break;
                return R5_UNEXPECTED;
            }
        }

        // Wind state shared by every tree batch: resolved once, bound per
        // tree draw. Only needed when at least one cascade carries trees.
        bool anyTrees = false;
        for (unsigned c = 0; c < 3; ++c)
        {
            if (!stream.cascades[c].trees.empty())
            {
                anyTrees = true;
                break;
            }
        }
        D3D12_GPU_DESCRIPTOR_HANDLE windTable{};
        std::uint32_t windWords[12]{};
        if (anyTrees)
        {
            if (!resolveT0(windTableImage(stream.wind), nullptr, &windTable))
                return R5_UNEXPECTED;
            // Raw root b1 layout: (direction, velocity, 0, 0),
            // (anim.xyz, 0), (setup.xyzw); independent float words, not
            // tied to any shader-side constant struct name.
            const float packed[12] = {
                stream.wind.direction, stream.wind.velocity, 0.0f, 0.0f,
                stream.wind.anim[0], stream.wind.anim[1],
                stream.wind.anim[2], 0.0f,
                stream.wind.setup[0], stream.wind.setup[1],
                stream.wind.setup[2], stream.wind.setup[3],
            };
            static_assert(sizeof(packed) == sizeof(windWords),
                "wind root words must hold exactly three float4s");
            std::memcpy(windWords, packed, sizeof(packed));
        }

        ID3D12RootSignature* bound = nullptr;
        for (unsigned c = 0; c < 3; ++c)
        {
            const level_shadow::Cascade& cascade = stream.cascades[c];
            const UINT edge = targets.mapEdge(c);
            if (edge != stream.sizes.edge(c))
                return E_INVALIDARG;
#if defined(OGSR_N7_SHADOW_CONTROLS)
            ShadowControl* selected = sampled && control.cascade == c &&
                control.kind != ShadowControl::Kind::None ? &control : nullptr;
#endif
            ID3D12Resource* depth = targets.texture(c);
            const D3D12_CPU_DESCRIPTOR_HANDLE dsv = targets.dsv(c);
            if (edge == 0 || depth == nullptr || dsv.ptr == 0)
                return R5_UNEXPECTED;

            D3D12_VIEWPORT viewport{};
            viewport.Width = static_cast<float>(edge);
            viewport.Height = static_cast<float>(edge);
            viewport.MaxDepth = 1.0f;
            D3D12_RECT scissor{};
            scissor.right = static_cast<LONG>(edge);
            scissor.bottom = static_cast<LONG>(edge);
            list->RSSetViewports(1, &viewport);
            list->RSSetScissorRects(1, &scissor);
            list->OMSetRenderTargets(0, nullptr, FALSE, &dsv);
            list->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0,
                0, nullptr);

            // One cascade of depth draws plus its model tail; shared with
            // the local-light path (recordLocal) through recordCascade.
            // Sun draws are never local (false): opaque stays unculled.
            hr = recordCascade(list, device, cascade, fallback, windTable,
                windWords, arena, staticRoot, treeRoot, bound, srvHeap,
                sampled, issued[c], treeIssued[c], models,
                stream.generation, modelIssued[c], false
#if defined(OGSR_N7_SHADOW_CONTROLS)
                , selected, edge
#endif
                );
            if (FAILED(hr))
                return hr;
        }

#if defined(OGSR_N7_SHADOW_CONTROLS)
        if (control.kind != ShadowControl::Kind::None && !control.applied)
            return E_INVALIDARG;
#endif
        if (sampled)
            return targets.capture(list);
        return S_OK;
    }

    // Records one independent local-light depth map into the caller's
    // dedicated DSV slice: same static/tree ordinal merge, model tail,
    // pipelines and sampled receipt semantics as one sun cascade, but
    // with the caller-owned viewport edge (validated against the bound local array) and DSV.
    // No barriers, capture, target ownership, submission, reset or
    // release. The caller validates the draw graph with
    // level_shadow::validateDraws, stages every image and passes the
    // real sun wind; receipts are cleared even on failure. Local
    // controls never apply (nullptr even with
    // OGSR_N7_SHADOW_CONTROLS). Unused until other worker integration.
    HRESULT recordLocal(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        std::uint32_t generation, const level_shadow::Wind& wind,
        const level_shadow::Cascade& cascade, UINT edge,
        D3D12_CPU_DESCRIPTOR_HANDLE dsv, bool sampled,
        std::vector<std::uint32_t>& issued, FrameArena* arena,
        std::vector<std::uint32_t>& treeIssued, const ModelCache& models,
        std::vector<std::uint32_t>& modelIssued) noexcept
    {
        issued.clear();
        treeIssued.clear();
        modelIssued.clear();
        if (device == nullptr || list == nullptr || arena == nullptr)
            return E_INVALIDARG;
        if (generation == 0)
            return E_INVALIDARG;
        if (edge < level_local::kPreviewMinEdge || edge > level_local::kPreviewMaxEdge)
            return E_INVALIDARG;
        if (dsv.ptr == 0)
            return E_INVALIDARG;

        HRESULT hr = pipeline_.prepare(device);
        if (FAILED(hr))
            return hr;
        // Local opaque needs its own BACK-culled PSO; created lazily here
        // only, after the common prepare() succeeded, so sun-only paths
        // never pay for it. A failure here keeps the shared PSOs alive.
        hr = pipeline_.prepareLocal(device);
        if (FAILED(hr))
            return hr;
        hr = treePipeline_.prepare(device);
        if (FAILED(hr))
            return hr;
        ID3D12RootSignature* staticRoot = pipeline_.root();
        ID3D12RootSignature* treeRoot = treePipeline_.root();
        if (staticRoot == nullptr || treeRoot == nullptr)
            return R5_UNEXPECTED;

        ID3D12DescriptorHeap* srvHeap = nullptr;
        ID3D12DescriptorHeap* samplerHeap = nullptr;
        hr = textureTables(&srvHeap, &samplerHeap);
        if (FAILED(hr) || srvHeap == nullptr)
            return FAILED(hr) ? hr : R5_UNEXPECTED;
        const D3D12_DESCRIPTOR_HEAP_DESC heapDesc = srvHeap->GetDesc();
        if (heapDesc.Type != D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV ||
            !(heapDesc.Flags & D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE))
            return R5_UNEXPECTED;

        list->SetDescriptorHeaps(1, &srvHeap);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        // Fallback t0 for opaque draws: first resolvable cutout image in
        // this cascade. Absent only when no static texture resolves, in
        // which case opaque draws (whose VS never reads t0) bind none.
        D3D12_GPU_DESCRIPTOR_HANDLE fallback{};
        for (const level_shadow::Static& draw : cascade.statics)
        {
            if (draw.mode != level_shadow::Mode::Cutout)
                continue;
            if (resolveT0(draw.image, nullptr, &fallback))
                break;
            return R5_UNEXPECTED;
        }

        // Wind state for every tree batch: resolved only when this
        // cascade carries trees, from the caller-passed real sun wind.
        D3D12_GPU_DESCRIPTOR_HANDLE windTable{};
        std::uint32_t windWords[12]{};
        if (!cascade.trees.empty())
        {
            if (!resolveT0(windTableImage(wind), nullptr, &windTable))
                return R5_UNEXPECTED;
            // Raw root b1 layout: (direction, velocity, 0, 0),
            // (anim.xyz, 0), (setup.xyzw); independent float words, not
            // tied to any shader-side constant struct name.
            const float packed[12] = {
                wind.direction, wind.velocity, 0.0f, 0.0f,
                wind.anim[0], wind.anim[1],
                wind.anim[2], 0.0f,
                wind.setup[0], wind.setup[1],
                wind.setup[2], wind.setup[3],
            };
            static_assert(sizeof(packed) == sizeof(windWords),
                "wind root words must hold exactly three float4s");
            std::memcpy(windWords, packed, sizeof(packed));
        }

        D3D12_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(edge);
        viewport.Height = static_cast<float>(edge);
        viewport.MaxDepth = 1.0f;
        D3D12_RECT scissor{};
        scissor.right = static_cast<LONG>(edge);
        scissor.bottom = static_cast<LONG>(edge);
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->OMSetRenderTargets(0, nullptr, FALSE, &dsv);
        list->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0,
            0, nullptr);

        ID3D12RootSignature* bound = nullptr;
        hr = recordCascade(list, device, cascade, fallback, windTable,
            windWords, arena, staticRoot, treeRoot, bound, srvHeap,
            sampled, issued, treeIssued, models, generation, modelIssued,
            true
#if defined(OGSR_N7_SHADOW_CONTROLS)
            , nullptr, edge
#endif
            );
        if (FAILED(hr))
            return hr;
        return S_OK;
    }

private:
    // One cascade of static/tree/model depth draws, shared by the sun
    // record() and the local-light recordLocal(): the ordinal merge over
    // the cascade draws followed by every model draw of the cascade in
    // stream order, then the static level-texture heap restore with all
    // cached static/tree root bindings dropped. Takes the already
    // resolved fallback t0 and wind state; never copies the cascade.
    // local selects the BACK-culled local opaque PSO for static opaque
    // draws (false keeps the unculled sun PSO); cutout, trees and models
    // are identical on both paths.
    HRESULT recordCascade(ID3D12GraphicsCommandList* list,
        ID3D12Device* device, const level_shadow::Cascade& cascade,
        D3D12_GPU_DESCRIPTOR_HANDLE fallback,
        D3D12_GPU_DESCRIPTOR_HANDLE windTable,
        const std::uint32_t windWords[12], FrameArena* arena,
        ID3D12RootSignature* staticRoot, ID3D12RootSignature* treeRoot,
        ID3D12RootSignature*& bound, ID3D12DescriptorHeap* srvHeap,
        bool sampled, std::vector<std::uint32_t>& issued,
        std::vector<std::uint32_t>& treeIssued, const ModelCache& models,
        std::uint32_t generation, std::vector<std::uint32_t>& modelIssued,
        bool local
#if defined(OGSR_N7_SHADOW_CONTROLS)
        , ShadowControl* control, UINT edge
#endif
        ) noexcept
    {
        HRESULT hr = S_OK;
        // Ordinal merge: exactly one side owns each ordinal, in order.
        const std::size_t total =
            cascade.statics.size() + cascade.trees.size();
        std::size_t si = 0;
        std::size_t ti = 0;
        for (std::uint64_t e = 0; e < total; ++e)
        {
            const bool isStatic = si < cascade.statics.size() &&
                cascade.statics[si].ordinal == e;
            const bool isTree = ti < cascade.trees.size() &&
                cascade.trees[ti].draw.ordinal == e;
            if (isStatic == isTree)
                return R5_UNEXPECTED;
            if (isStatic)
            {
                hr = drawStatic(list, cascade.transform,
                    cascade.statics[si], fallback, staticRoot, bound,
                    sampled, issued, local
#if defined(OGSR_N7_SHADOW_CONTROLS)
                    , control, edge
#endif
                    );
                if (FAILED(hr))
                    return hr;
                ++si;
            }
            else
            {
                hr = drawTree(list, cascade.transform,
                    cascade.trees[ti], fallback, windTable, windWords,
                    arena, treeRoot, bound, sampled, treeIssued
#if defined(OGSR_N7_SHADOW_CONTROLS)
                    , control
#endif
                    );
                if (FAILED(hr))
                    return hr;
                ++ti;
            }
        }
        // N7 M2 models (L): every model draw of this cascade after
        // all statics and trees, on the same list and retired arena.
        // ShadowModels binds the camera ModelCache heap itself, so
        // the static level-texture heap is restored afterwards and
        // every cached static/tree root binding is dropped before
        // the next cascade sets its own viewport, DSV and draws.
        hr = models_.record(device, list, arena, models,
            generation, cascade, sampled, modelIssued
#if defined(OGSR_N7_SHADOW_CONTROLS)
            , control
#endif
            );
        if (FAILED(hr))
            return hr;
        list->SetDescriptorHeaps(1, &srvHeap);
        bound = nullptr;
        return S_OK;
    }

    // One ordinary static draw; see the file contract above.
    HRESULT drawStatic(ID3D12GraphicsCommandList* list,
        const float transform[16], const level_shadow::Static& draw,
        D3D12_GPU_DESCRIPTOR_HANDLE fallback, ID3D12RootSignature* root,
        ID3D12RootSignature*& bound, bool sampled,
        std::vector<std::uint32_t>& issued, bool local
#if defined(OGSR_N7_SHADOW_CONTROLS)
        , ShadowControl* control, UINT edge
#endif
        ) noexcept
    {
        ID3D12PipelineState* pso = pipeline_.pso(draw.uvOffset, local);
        if (pso == nullptr)
            return R5_UNEXPECTED;
        list->SetPipelineState(pso);

        const bool cutout =
            draw.mode == level_shadow::Mode::Cutout;
        if (!cutout && draw.mode != level_shadow::Mode::Opaque)
            return R5_UNEXPECTED;
        if (cutout &&
            (draw.uvOffset != 24u && draw.uvOffset != 28u))
            return R5_UNEXPECTED;
        if (!cutout && draw.uvOffset != 0u)
            return R5_UNEXPECTED;

        if (bound != root)
        {
            list->SetGraphicsRootSignature(root);
            bound = root;
        }
        const float alphaRef =
            cutout ? draw.alphaRef : 0.0f;
        std::uint32_t constants[17]{};
        std::memcpy(constants, transform, 64);
        std::memcpy(constants + 16, &alphaRef, 4);
        if (draw.lowered)
        { // world y - 0.1: row vectors, so row 3 takes -0.1 * row 1
            float row[4];
            for (int i = 0; i < 4; ++i)
                row[i] = transform[12 + i] - 0.1f * transform[4 + i];
            std::memcpy(constants + 12, row, sizeof row);
        }
#if defined(OGSR_N7_SHADOW_CONTROLS)
        if (control && control->kind == ShadowControl::Kind::Matrix)
        {
            const float translated = transform[12] + 32.0f / static_cast<float>(edge);
            std::memcpy(constants + 12, &translated, sizeof(translated));
            control->applied = true;
        }
#endif
        list->SetGraphicsRoot32BitConstants(0, 17, constants, 0);

        D3D12_GPU_DESCRIPTOR_HANDLE t0 = fallback;
        if (cutout)
        {
            t0 = D3D12_GPU_DESCRIPTOR_HANDLE{};
            if (!resolveT0(draw.image, nullptr, &t0))
                return R5_UNEXPECTED;
        }
        if (t0.ptr != 0)
            list->SetGraphicsRootDescriptorTable(1, t0);
        else if (cutout)
            return R5_UNEXPECTED;

        ID3D12Resource* vertex = nullptr;
        ID3D12Resource* indexBuffer = nullptr;
        UINT64 vertexBytes = 0;
        UINT64 indexBytes = 0;
        HRESULT hr = levelLookup(draw.alternate, false, draw.vb,
            &vertex, &vertexBytes);
        if (FAILED(hr))
            return hr;
        hr = levelLookup(draw.alternate, true, draw.ib,
            &indexBuffer, &indexBytes);
        if (FAILED(hr))
            return hr;
        const std::uint32_t wantStride =
            draw.alternate ? 12u : 32u;
        if (vertex == nullptr || indexBuffer == nullptr ||
            vertexBytes == 0 || vertexBytes > UINT_MAX ||
            indexBytes == 0 || indexBytes > UINT_MAX ||
            draw.stride != wantStride ||
            draw.vertexCount == 0 || draw.indexCount == 0 ||
            draw.baseVertex > static_cast<std::uint32_t>(INT32_MAX))
            return E_INVALIDARG;
        const UINT64 vertexEnd =
            static_cast<UINT64>(draw.baseVertex) + draw.vertexCount;
        const UINT64 indexEnd =
            static_cast<UINT64>(draw.firstIndex) + draw.indexCount;
        if (vertexEnd > vertexBytes / draw.stride ||
            indexEnd > indexBytes / sizeof(std::uint16_t) ||
            indexEnd * sizeof(std::uint16_t) > indexBytes)
            return E_INVALIDARG;

        D3D12_VERTEX_BUFFER_VIEW vb{};
        vb.BufferLocation = vertex->GetGPUVirtualAddress();
        vb.SizeInBytes = static_cast<UINT>(vertexBytes);
        vb.StrideInBytes = draw.stride;
        D3D12_INDEX_BUFFER_VIEW ib{};
        ib.BufferLocation = indexBuffer->GetGPUVirtualAddress();
        ib.SizeInBytes = static_cast<UINT>(indexBytes);
        ib.Format = DXGI_FORMAT_R16_UINT;
        list->IASetVertexBuffers(0, 1, &vb);
        list->IASetIndexBuffer(&ib);
#if defined(OGSR_N7_SHADOW_CONTROLS)
        if (control && !cutout && draw.alternate &&
            control->omit(ShadowControl::Kind::Static, draw.ordinal, 16))
            return S_OK;
#endif
        list->DrawIndexedInstanced(draw.indexCount, 1,
            draw.firstIndex, static_cast<INT>(draw.baseVertex), 0);

        if (sampled)
            return appendStaticReceipt(draw, issued);
        return S_OK;
    }

    // One tree batch: instanced draw over arena-staged 64-byte rows.
    HRESULT drawTree(ID3D12GraphicsCommandList* list,
        const float transform[16], const level_shadow::Tree& tree,
        D3D12_GPU_DESCRIPTOR_HANDLE fallback,
        D3D12_GPU_DESCRIPTOR_HANDLE windTable,
        const std::uint32_t windWords[12], FrameArena* arena,
        ID3D12RootSignature* root, ID3D12RootSignature*& bound,
        bool sampled, std::vector<std::uint32_t>& treeIssued
#if defined(OGSR_N7_SHADOW_CONTROLS)
        , ShadowControl* control
#endif
        ) noexcept
    {
        const level_shadow::Static& draw = tree.draw;
        if (tree.kind != level_shadow::TreeMode::Trunk &&
            tree.kind != level_shadow::TreeMode::Still &&
            tree.kind != level_shadow::TreeMode::Branch)
            return R5_UNEXPECTED;
        const bool cutout = tree.kind == level_shadow::TreeMode::Branch;
        if (cutout && draw.mode != level_shadow::Mode::Cutout)
            return R5_UNEXPECTED;
        if (!cutout && draw.mode != level_shadow::Mode::Opaque)
            return R5_UNEXPECTED;
        // Trees only carry the regular stride-32 set; branch UVs live at
        // byte 24 (Short4), opaque trees read no UVs.
        if (draw.stride != 32u || draw.alternate)
            return E_INVALIDARG;
        if (cutout && draw.uvOffset != 24u)
            return R5_UNEXPECTED;
        if (!cutout && draw.uvOffset != 0u)
            return R5_UNEXPECTED;

        ID3D12PipelineState* pso = treePipeline_.pso(tree.kind);
        if (pso == nullptr)
            return R5_UNEXPECTED;
        list->SetPipelineState(pso);
        if (bound != root)
        {
            list->SetGraphicsRootSignature(root);
            bound = root;
        }

        const float alphaRef =
            cutout ? draw.alphaRef : 0.0f;
        std::uint32_t constants[17]{};
        std::memcpy(constants, transform, 64);
        std::memcpy(constants + 16, &alphaRef, 4);
        list->SetGraphicsRoot32BitConstants(0, 17, constants, 0);

        D3D12_GPU_DESCRIPTOR_HANDLE t0 = fallback;
        if (cutout)
        {
            t0 = D3D12_GPU_DESCRIPTOR_HANDLE{};
            if (!resolveT0(draw.image, nullptr, &t0))
                return R5_UNEXPECTED;
        }
        if (t0.ptr != 0)
            list->SetGraphicsRootDescriptorTable(1, t0);
        else if (cutout)
            return R5_UNEXPECTED;

        // Wind root words plus the VS wind table; shared heap, own slots.
        if (windTable.ptr == 0)
            return R5_UNEXPECTED;
        list->SetGraphicsRoot32BitConstants(2, 12, windWords, 0);
        list->SetGraphicsRootDescriptorTable(3, windTable);

        ID3D12Resource* vertex = nullptr;
        ID3D12Resource* indexBuffer = nullptr;
        UINT64 vertexBytes = 0;
        UINT64 indexBytes = 0;
        HRESULT hr = levelLookup(false, false, draw.vb, &vertex,
            &vertexBytes);
        if (FAILED(hr))
            return hr;
        hr = levelLookup(false, true, draw.ib, &indexBuffer, &indexBytes);
        if (FAILED(hr))
            return hr;
        if (vertex == nullptr || indexBuffer == nullptr ||
            vertexBytes == 0 || vertexBytes > UINT_MAX ||
            indexBytes == 0 || indexBytes > UINT_MAX ||
            draw.vertexCount == 0 || draw.indexCount == 0 ||
            draw.baseVertex > static_cast<std::uint32_t>(INT32_MAX))
            return E_INVALIDARG;
        const UINT64 vertexEnd =
            static_cast<UINT64>(draw.baseVertex) + draw.vertexCount;
        const UINT64 indexEnd =
            static_cast<UINT64>(draw.firstIndex) + draw.indexCount;
        if (vertexEnd > vertexBytes / draw.stride ||
            indexEnd > indexBytes / sizeof(std::uint16_t) ||
            indexEnd * sizeof(std::uint16_t) > indexBytes)
            return E_INVALIDARG;

        const std::size_t rows = tree.instances.size();
        if (rows == 0 || rows > static_cast<std::size_t>(UINT_MAX))
            return E_INVALIDARG;
        const UINT64 bytes = static_cast<UINT64>(rows) * 64ull;
        if (bytes > static_cast<UINT64>(UINT_MAX))
            return E_INVALIDARG;
        if (arena == nullptr)
            return E_INVALIDARG;
        UploadSlice slice{};
        hr = arena->upload(bytes, 16, slice);
        if (FAILED(hr))
            return hr;
        if (slice.cpu == nullptr)
            return R5_UNEXPECTED;
        for (std::size_t i = 0; i < rows; ++i)
            std::memcpy(slice.cpu + i * 64, tree.instances[i].data, 64);

        D3D12_VERTEX_BUFFER_VIEW vb{};
        vb.BufferLocation = vertex->GetGPUVirtualAddress();
        vb.SizeInBytes = static_cast<UINT>(vertexBytes);
        vb.StrideInBytes = draw.stride;
        D3D12_VERTEX_BUFFER_VIEW instance{};
        instance.BufferLocation = slice.gpu;
        instance.SizeInBytes = static_cast<UINT>(bytes);
        instance.StrideInBytes = 64;
        D3D12_VERTEX_BUFFER_VIEW views[2] = { vb, instance };
        D3D12_INDEX_BUFFER_VIEW ib{};
        ib.BufferLocation = indexBuffer->GetGPUVirtualAddress();
        ib.SizeInBytes = static_cast<UINT>(indexBytes);
        ib.Format = DXGI_FORMAT_R16_UINT;
        list->IASetVertexBuffers(0, 2, views);
        list->IASetIndexBuffer(&ib);
#if defined(OGSR_N7_SHADOW_CONTROLS)
        const bool omitted = control && cutout &&
            control->omit(ShadowControl::Kind::Tree, draw.ordinal, 18ull + 16ull * rows);
        if (!omitted)
#endif
        list->DrawIndexedInstanced(draw.indexCount,
            static_cast<UINT>(rows), draw.firstIndex,
            static_cast<INT>(draw.baseVertex), 0);

        if (sampled)
        {
            // Receipt words come from the source rows just staged above —
            // the WC slice is never read back.
            try
            {
                if (rows > (std::numeric_limits<std::size_t>::max() - 18) / 16)
                    return E_INVALIDARG;
                treeIssued.reserve(treeIssued.size() + 18 + rows * 16);
            }
            catch (...)
            {
                return E_OUTOFMEMORY;
            }
#if defined(OGSR_N7_SHADOW_CONTROLS)
            if (omitted)
                return S_OK;
#endif
            hr = appendStaticReceipt(draw, treeIssued);
            if (FAILED(hr))
                return hr;
            try
            {
                const std::uint32_t head[2] = {
                    static_cast<std::uint32_t>(tree.kind),
                    static_cast<std::uint32_t>(rows),
                };
                treeIssued.insert(treeIssued.end(), head, head + 2);
                for (std::size_t i = 0; i < rows; ++i)
                {
                    std::uint32_t words[16]{};
                    std::memcpy(words, tree.instances[i].data,
                        sizeof(words));
                    treeIssued.insert(treeIssued.end(), words, words + 16);
                }
            }
            catch (...)
            {
                return E_OUTOFMEMORY;
            }
        }
        return S_OK;
    }

    // Shared 16-word static receipt used by both static and tree records.
    static HRESULT appendStaticReceipt(const level_shadow::Static& draw,
        std::vector<std::uint32_t>& issued) noexcept
    {
        try
        {
            std::uint32_t alphaBits = 0;
            std::memcpy(&alphaBits, &draw.alphaRef, 4);
            const std::uint32_t words[16] = {
                draw.ordinal, draw.visual, draw.material,
                draw.vb, draw.ib, draw.stride, draw.baseVertex,
                draw.vertexCount, draw.firstIndex, draw.indexCount,
                static_cast<std::uint32_t>(draw.lod),
                draw.alternate ? 1u : 0u,
                static_cast<std::uint32_t>(draw.mode),
                draw.image, alphaBits, draw.uvOffset,
            };
            issued.insert(issued.end(), words, words + 16);
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        return S_OK;
    }

    // The tree root keeps a valid table on a level with no waves image; the
    // validators admit no branch crown there, and trunks never sample it.
    static std::uint32_t windTableImage(const level_shadow::Wind& wind) noexcept
    {
        return wind.none ? 0u : wind.image;
    }

    // Resolves one image to a valid pixel-t0 table; validates the SRV the
    // same way the surface path does so no invalid handle is ever bound.
    // Returns false when the lookup itself failed; the caller maps that to
    // E_UNEXPECTED except while scanning for the optional fallback.
    static bool resolveT0(std::uint32_t image,
        ID3D12Resource** kept, D3D12_GPU_DESCRIPTOR_HANDLE* gpu) noexcept
    {
        ID3D12Resource* resource = nullptr;
        D3D12_SHADER_RESOURCE_VIEW_DESC descriptor{};
        D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
        D3D12_GPU_DESCRIPTOR_HANDLE table{};
        const HRESULT hr = textureLookup(image, &resource,
            &descriptor, &cpu, &table);
        if (FAILED(hr) || resource == nullptr || cpu.ptr == 0 ||
            table.ptr == 0 ||
            descriptor.Format == DXGI_FORMAT_UNKNOWN ||
            descriptor.ViewDimension != D3D12_SRV_DIMENSION_TEXTURE2D)
            return false;
        const D3D12_RESOURCE_DESC resourceDesc = resource->GetDesc();
        if (resourceDesc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
            resourceDesc.DepthOrArraySize != 1 ||
            resourceDesc.MipLevels == 0 ||
            resourceDesc.Format != descriptor.Format)
            return false;
        if (kept != nullptr)
            *kept = resource;
        if (gpu != nullptr)
            *gpu = table;
        return true;
    }

    ShadowPipeline pipeline_;
    ShadowTreePipeline treePipeline_;
    ShadowModels models_;
};

} // namespace r5::native
