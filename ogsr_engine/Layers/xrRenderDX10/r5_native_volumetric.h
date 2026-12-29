#pragma once

// R4's phase_combine_volumetric: a 4x4 box of the volumetric sun (generic2) and the lamp cones (generic3),
// added to the scene after the forward draws and before distortion. The scene must hold R4's encoded values
// (ParticlePass::GammaScope).
//
// Author: Claude Opus 5.6 (T3 Code).

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <utility>

#include "../../Include/r5_shader.h"
#include "r5_native_arena.h"
#include "r5_native_fail.h"

namespace r5::native
{
// combine_volumetric.ps. The float offset becomes a uint index, so the left and top edges repeat and the
// right and bottom ones read zero, as in R4.
inline constexpr char kVolumetricShader[] = R"(
Texture2D gSun : register(t0);
Texture2D gCones : register(t1);
float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    return float4(id == 1 ? 3.0f : -1.0f, id == 2 ? -3.0f : 1.0f, 0.0f, 1.0f);
}
float4 PSMain(float4 hpos : SV_Position) : SV_Target
{
    float4 color = 0.0f;
    for (int y = -2; y < 2; ++y)
        for (int x = -2; x < 2; ++x)
        {
            float2 at = hpos.xy + int2(x, y);
            color += gSun[at];
            color += gCones[at];
        }
    return color * 0.0625f;
}
)";

class VolumetricCombine
{
public:
    static constexpr DXGI_FORMAT kSceneFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

    // sun and cones (either may be null, reading black) enter and leave in RENDER_TARGET, like the scene.
    // Keeps viewport, scissor and topology; binds the arena's descriptor heap.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list, FrameArena& arena, ID3D12Resource* sun,
        ID3D12Resource* cones, D3D12_CPU_DESCRIPTOR_HANDLE sceneRtv)
    {
        if (!device || !list || !sceneRtv.ptr || (!sun && !cones))
            return E_INVALIDARG;
        HRESULT hr = ensure(device);
        if (FAILED(hr))
            return hr;
        Table table{};
        hr = arena.table(2, table);
        if (FAILED(hr))
            return hr;
        ID3D12Resource* const inputs[2] = {sun, cones};
        D3D12_RESOURCE_BARRIER barriers[2]{};
        UINT used = 0;
        for (UINT i = 0; i < 2; ++i)
        {
            D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
            srv.Format = inputs[i] ? inputs[i]->GetDesc().Format : kSceneFormat;
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srv.Texture2D.MipLevels = 1;
            device->CreateShaderResourceView(inputs[i], &srv, {table.cpu.ptr + SIZE_T(i) * table.stride});
            if (inputs[i])
            {
                barriers[used].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                barriers[used++].Transition = {inputs[i], D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                    D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
            }
        }
        list->ResourceBarrier(used, barriers);
        list->SetDescriptorHeaps(1, &table.heap);
        list->SetGraphicsRootSignature(root_.Get());
        list->SetPipelineState(pso_.Get());
        list->SetGraphicsRootDescriptorTable(0, table.gpu);
        list->OMSetRenderTargets(1, &sceneRtv, FALSE, nullptr);
        list->DrawInstanced(3, 1, 0, 0);
        for (UINT i = 0; i < used; ++i)
            std::swap(barriers[i].Transition.StateBefore, barriers[i].Transition.StateAfter);
        list->ResourceBarrier(used, barriers);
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
        HRESULT hr = r5_shader::compile(kVolumetricShader, sizeof(kVolumetricShader) - 1, "r5_volumetric", nullptr,
            nullptr, "VSMain", "vs_5_0", flags, 0, &vs, nullptr);
        if (FAILED(hr))
            return hr;
        hr = r5_shader::compile(kVolumetricShader, sizeof(kVolumetricShader) - 1, "r5_volumetric", nullptr, nullptr,
            "PSMain", "ps_5_0", flags, 0, &ps, nullptr);
        if (FAILED(hr))
            return hr;
        D3D12_DESCRIPTOR_RANGE range{};
        range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        range.NumDescriptors = 2;
        D3D12_ROOT_PARAMETER param{};
        param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        param.DescriptorTable = {1, &range};
        param.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        const D3D12_ROOT_SIGNATURE_DESC rootDesc{1, &param, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        hr = D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, nullptr);
        if (FAILED(hr))
            return hr;
        Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
        hr = device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&root));
        if (FAILED(hr))
            return hr;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root.Get();
        desc.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        desc.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        auto& blend = desc.BlendState.RenderTarget[0];
        blend.BlendEnable = TRUE;
        blend.SrcBlend = blend.DestBlend = blend.SrcBlendAlpha = blend.DestBlendAlpha = D3D12_BLEND_ONE;
        blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        blend.RenderTargetWriteMask =
            D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE;
        desc.SampleMask = UINT_MAX;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = kSceneFormat;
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
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_;
    ID3D12Device* device_ = nullptr; // not owned
};
} // namespace r5::native
