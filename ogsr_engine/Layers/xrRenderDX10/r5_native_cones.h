#pragma once

// Light cones of shadowed lamps (r2_volumetric_lights): R4's accum_volumetric in native. DeferredPass calls
// ConePass::record after each lamp batch, while the shadow slices still hold that batch, so every cone reads
// its own light's slice. The cones are summed in one target per view; adding it to the image is the
// combine's job (R4 phase_combine_volumetric).
//
// Author: Claude Opus 5.6 (T3 Code).

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <utility>
#include <vector>

#include "../../Include/level_cone.h"
#include "../../Include/level_local.h"
#include "../../Include/r5_shader.h"
#include "r5_native_arena.h"
#include "r5_native_fail.h"

namespace r5::native
{
// The sum of one view's cones (R4 generic3), in RENDER_TARGET between passes. Owned per frame slot and view;
// begin() and reset() only when that slot has retired.
class ConeTarget
{
public:
    static constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

    // Every frame while the option is on, so the target exists before the first cone.
    HRESULT begin(ID3D12Device* device, UINT width, UINT height)
    {
        drawn_ = 0;
        if (!device || !width || !height)
            return E_INVALIDARG;
        if (texture_ && width_ == width && height_ == height)
            return S_OK;
        reset();
        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heapDesc.NumDescriptors = 1;
        HRESULT hr = device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&heap_));
        if (FAILED(hr))
            return hr;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = kFormat;
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_CLEAR_VALUE clear{};
        clear.Format = kFormat;
        hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_RENDER_TARGET, &clear, IID_PPV_ARGS(&texture_));
        if (FAILED(hr))
        {
            reset();
            return hr;
        }
        device->CreateRenderTargetView(texture_.Get(), nullptr, rtv());
        width_ = width;
        height_ = height;
        return S_OK;
    }

    void reset() noexcept
    {
        texture_.Reset();
        heap_.Reset();
        width_ = height_ = 0;
        drawn_ = 0;
    }

    ID3D12Resource* texture() const noexcept { return texture_.Get(); }
    D3D12_CPU_DESCRIPTOR_HANDLE rtv() const { return heap_->GetCPUDescriptorHandleForHeapStart(); }
    // Cones of this frame. The texture holds this frame's light only when this is not zero.
    std::uint32_t drawn() const noexcept { return drawn_; }
    unsigned count() const noexcept { return texture_ ? 1u : 0u; }

private:
    friend class ConePass;
    Microsoft::WRL::ComPtr<ID3D12Resource> texture_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
    UINT width_ = 0, height_ = 0;
    std::uint32_t drawn_ = 0;
    UploadSlice mesh_{}; // this frame's copy, valid while drawn_ is not zero
};

class ConePass
{
public:
    // Volumes [first, end) of one lamp batch: volume i lies in slice i - first of the shadow array.
    // position and shadowArray are single SRVs in the bound heap, both readable by the pixel shader.
    // Keeps viewport, scissor, topology and heap; changes root signature, pipeline, buffers and target.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list, FrameArena& arena, ConeTarget& target,
        const level_local::Stream& local, const std::vector<level_lighting::Light>& lights,
        std::uint32_t first, std::uint32_t end, D3D12_GPU_DESCRIPTOR_HANDLE position,
        D3D12_GPU_DESCRIPTOR_HANDLE shadowArray)
    {
        if (!device || !list || !target.texture() || first > end || end > local.volumes.size() ||
            end > lights.size() || end - first > level_local::kMaxVolumes || !position.ptr || !shadowArray.ptr)
            return E_INVALIDARG;
        std::uint32_t cones = 0;
        for (std::uint32_t i = first; i < end; ++i)
            cones += local.volumes[i].cone.active ? 1u : 0u;
        if (cones == 0)
            return S_OK;
        HRESULT hr = ensure(device);
        if (FAILED(hr))
            return hr;
        UploadSlice rows{};
        hr = arena.upload(UINT64{cones} * level_cone::kConstantsStride, level_cone::kConstantsStride, rows);
        if (FAILED(hr))
            return hr;
        const D3D12_CPU_DESCRIPTOR_HANDLE rtv = target.rtv();
        if (target.drawn_ == 0)
        {
            hr = arena.upload(sizeof(Mesh), 16, target.mesh_);
            if (FAILED(hr))
                return hr;
            static constexpr Mesh mesh = makeMesh();
            std::memcpy(target.mesh_.cpu, &mesh, sizeof(mesh));
            const float black[4]{};
            list->ClearRenderTargetView(rtv, black, 0, nullptr);
        }

        list->SetGraphicsRootSignature(root_.Get());
        list->SetPipelineState(pso_.Get());
        list->SetGraphicsRootDescriptorTable(1, position);
        list->SetGraphicsRootDescriptorTable(2, shadowArray);
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        const D3D12_VERTEX_BUFFER_VIEW vertices{target.mesh_.gpu, sizeof(Mesh::vertices), 3 * sizeof(float)};
        const D3D12_INDEX_BUFFER_VIEW indices{
            target.mesh_.gpu + offsetof(Mesh, indices), sizeof(Mesh::indices), DXGI_FORMAT_R16_UINT};
        list->IASetVertexBuffers(0, 1, &vertices);
        list->IASetIndexBuffer(&indices);
        UINT64 offset = 0;
        for (std::uint32_t i = first; i < end; ++i)
        {
            if (!local.volumes[i].cone.active)
                continue;
            const level_cone::Constants row = level_local::coneRow(local, lights[i], i, first);
            std::memcpy(rows.cpu + offset, &row, sizeof(row));
            list->SetGraphicsRootConstantBufferView(0, rows.gpu + offset);
            offset += level_cone::kConstantsStride;
            if (lights[i].kind == level_lighting::Kind::OmniFace)
                list->DrawIndexedInstanced(UINT(std::size(level_cone::kFaceIndices)), 1,
                    UINT(std::size(level_cone::kSpotIndices)), INT(std::size(level_cone::kSpotVertices) / 3), 0);
            else
                list->DrawIndexedInstanced(UINT(std::size(level_cone::kSpotIndices)), 1, 0, 0, 0);
        }
        target.drawn_ += cones;
        return S_OK;
    }

    HRESULT ensure(ID3D12Device* device)
    {
        if (!device)
            return E_INVALIDARG;
        if (pso_)
            return device_ == device ? S_OK : R5_UNEXPECTED;
        Microsoft::WRL::ComPtr<ID3DBlob> vs, ps, signature;
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        HRESULT hr = r5_shader::compile(level_cone::source, sizeof(level_cone::source) - 1, "r5_cones", nullptr, nullptr,
            "VSMain", "vs_5_0", flags, 0, &vs, nullptr);
        if (FAILED(hr))
            return hr;
        hr = r5_shader::compile(level_cone::source, sizeof(level_cone::source) - 1, "r5_cones", nullptr, nullptr,
            "PSMain", "ps_5_0", flags, 0, &ps, nullptr);
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_RANGE ranges[2]{};
        D3D12_ROOT_PARAMETER params[3]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        for (UINT i = 0; i < 2; ++i)
        {
            ranges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            ranges[i].NumDescriptors = 1;
            ranges[i].BaseShaderRegister = i;
            params[1 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            params[1 + i].DescriptorTable = {1, &ranges[i]};
            params[1 + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        }
        // R4 smp_smap.
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC rootDesc{3, params, 1, &sampler,
            D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
        hr = D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, nullptr);
        if (FAILED(hr))
            return hr;
        Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
        hr = device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&root));
        if (FAILED(hr))
            return hr;

        const D3D12_INPUT_ELEMENT_DESC input{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root.Get();
        desc.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        desc.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        desc.InputLayout = {&input, 1};
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        // R4 CULL_CW: the far side of the volume, so a camera inside it still draws.
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_FRONT;
        desc.RasterizerState.DepthClipEnable = TRUE;
        auto& blend = desc.BlendState.RenderTarget[0];
        blend.BlendEnable = TRUE;
        blend.SrcBlend = blend.DestBlend = blend.SrcBlendAlpha = blend.DestBlendAlpha = D3D12_BLEND_ONE;
        blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = ConeTarget::kFormat;
        desc.SampleDesc.Count = 1;
        hr = r5_shader::graphicsPipeline(device, &desc, IID_PPV_ARGS(&pso_));
        if (FAILED(hr))
            return hr;
        root_ = std::move(root);
        device_ = device;
        return S_OK;
    }

    void reset() noexcept
    {
        pso_.Reset();
        root_.Reset();
        device_ = nullptr;
    }

private:
    // Both volume meshes, the spot first.
    struct Mesh
    {
        float vertices[std::size(level_cone::kSpotVertices) + std::size(level_cone::kFaceVertices)];
        std::uint16_t indices[std::size(level_cone::kSpotIndices) + std::size(level_cone::kFaceIndices)];
    };
    static constexpr Mesh makeMesh() noexcept
    {
        Mesh mesh{};
        std::copy(std::begin(level_cone::kFaceVertices), std::end(level_cone::kFaceVertices),
            std::copy(std::begin(level_cone::kSpotVertices), std::end(level_cone::kSpotVertices), mesh.vertices));
        std::copy(std::begin(level_cone::kFaceIndices), std::end(level_cone::kFaceIndices),
            std::copy(std::begin(level_cone::kSpotIndices), std::end(level_cone::kSpotIndices), mesh.indices));
        return mesh;
    }

    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_;
    ID3D12Device* device_ = nullptr; // not owned
};
} // namespace r5::native
