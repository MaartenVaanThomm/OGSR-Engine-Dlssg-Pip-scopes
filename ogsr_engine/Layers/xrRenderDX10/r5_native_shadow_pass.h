#pragma once

// r5_native_shadow_pass.h — N7 M2 A static sun-shadow depth recorder.
//
// Standalone header-only unit. No PCH, no engine includes beyond the
// level_shadow contract and the landed ShadowPipeline/ShadowTargets units
// plus the level/texture lookup declarations — only the Windows SDK, WRL
// and the C++ standard library. C++20, NOMINMAX, namespace r5::native.
// CPU-recorded D3D12 work only: no submits, no waits, no D3D11, no target
// ownership; no exceptions escape; no global state.
//
// One ShadowPass owns its ShadowPipeline and draws the validated static
// stream into the caller-owned ShadowTargets (one depth map per cascade).
// The caller validates the stream just before record(), owns the targets,
// their ensure()/fence discipline and the viewport/heap rebind afterwards.
// Per cascade the pass sets viewport/scissor from the target edge, clears
// the single DSV to 1.0 (no RTVs), binds the depth-only PSO matching
// draw.uvOffset, pushes the 17 root DWORDs (row-major cascade transform
// plus the draw's alphaRef word) and issues one indexed draw per static in
// stream order. Cutout draws sample the real stage-0 image through pixel
// t0; opaque draws reuse the first resolvable cutout image as a valid
// fallback t0 when one exists (their depth VS never reads it). Only when
// sampled does the pass append the 16-word receipt per draw — ordinal,
// visual, material, vb, ib, stride, baseVertex, vertexCount, firstIndex,
// indexCount, lod bits, alternate, mode, image, alphaRef bits, uvOffset —
// from the values actually bound/issued, then captures once after all 3.
//
// Author — Muse Spark 1.3 (T3 Code harness).

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstring>
#include <vector>

#include "../../Include/level_shadow.h"
#include "r5_native_level.h"
#include "r5_native_shadow_pipeline.h"
#include "r5_native_shadow_targets.h"
#include "r5_native_textures.h"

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

    // Releases the owned pipeline. Call only while the queue is idle.
    void reset() noexcept
    {
        pipeline_.reset();
    }

    // Records all three cascades in order; see the file contract above.
    // Clears issued[3] first; only sampled appends receipts and captures.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        const level_shadow::Stream& stream, ShadowTargets& targets,
        bool sampled, std::vector<std::uint32_t>(&issued)[3]) noexcept
    {
        for (unsigned i = 0; i < 3; ++i)
            issued[i].clear();
        if (device == nullptr || list == nullptr)
            return E_INVALIDARG;
        if (!stream.active)
            return sampled ? E_UNEXPECTED : S_OK;

        HRESULT hr = pipeline_.prepare(device);
        if (FAILED(hr))
            return hr;
        ID3D12RootSignature* root = pipeline_.root();
        if (root == nullptr)
            return E_UNEXPECTED;

        ID3D12DescriptorHeap* srvHeap = nullptr;
        ID3D12DescriptorHeap* samplerHeap = nullptr;
        hr = textureTables(&srvHeap, &samplerHeap);
        if (FAILED(hr) || srvHeap == nullptr)
            return FAILED(hr) ? hr : E_UNEXPECTED;
        const D3D12_DESCRIPTOR_HEAP_DESC heapDesc = srvHeap->GetDesc();
        if (heapDesc.Type != D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV ||
            !(heapDesc.Flags & D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE))
            return E_UNEXPECTED;

        list->SetDescriptorHeaps(1, &srvHeap);
        list->SetGraphicsRootSignature(root);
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
                return E_UNEXPECTED;
            }
        }

        for (unsigned c = 0; c < 3; ++c)
        {
            const level_shadow::Cascade& cascade = stream.cascades[c];
            const UINT edge = ShadowTargets::edge(c);
            ID3D12Resource* depth = targets.texture(c);
            const D3D12_CPU_DESCRIPTOR_HANDLE dsv = targets.dsv(c);
            if (edge == 0 || depth == nullptr || dsv.ptr == 0)
                return E_UNEXPECTED;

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

            for (const level_shadow::Static& draw : cascade.statics)
            {
                ID3D12PipelineState* pso = pipeline_.pso(draw.uvOffset);
                if (pso == nullptr)
                    return E_UNEXPECTED;
                list->SetPipelineState(pso);

                const bool cutout =
                    draw.mode == level_shadow::Mode::Cutout;
                if (!cutout && draw.mode != level_shadow::Mode::Opaque)
                    return E_UNEXPECTED;
                if (cutout &&
                    (draw.uvOffset != 24u && draw.uvOffset != 28u))
                    return E_UNEXPECTED;
                if (!cutout && draw.uvOffset != 0u)
                    return E_UNEXPECTED;

                const float alphaRef =
                    cutout ? draw.alphaRef : 0.0f;
                std::uint32_t constants[17]{};
                std::memcpy(constants, cascade.transform, 64);
                std::memcpy(constants + 16, &alphaRef, 4);
                list->SetGraphicsRoot32BitConstants(0, 17, constants, 0);

                D3D12_GPU_DESCRIPTOR_HANDLE t0 = fallback;
                if (cutout)
                {
                    t0 = D3D12_GPU_DESCRIPTOR_HANDLE{};
                    if (!resolveT0(draw.image, nullptr, &t0))
                        return E_UNEXPECTED;
                }
                if (t0.ptr != 0)
                    list->SetGraphicsRootDescriptorTable(1, t0);
                else if (cutout)
                    return E_UNEXPECTED;

                ID3D12Resource* vertex = nullptr;
                ID3D12Resource* indexBuffer = nullptr;
                UINT64 vertexBytes = 0;
                UINT64 indexBytes = 0;
                hr = levelLookup(draw.alternate, false, draw.vb,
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
                list->DrawIndexedInstanced(draw.indexCount, 1,
                    draw.firstIndex, static_cast<INT>(draw.baseVertex), 0);

                if (sampled)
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
                    try
                    {
                        issued[c].insert(issued[c].end(), words, words + 16);
                    }
                    catch (...)
                    {
                        return E_OUTOFMEMORY;
                    }
                }
            }
        }

        if (sampled)
            return targets.capture(list);
        return S_OK;
    }

private:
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
};

} // namespace r5::native
