// Native sun gradient: additive textured quad on the pre-postprocess scene,
// clipped against view depth like effects_flare.ps. Author: Claude Sonnet 5.6.
// -level_flare_omit drops the draw: the 2F omitted-draw negative.
#pragma once
#include "../../Include/r5_diag_gate.h"

#include "r5_native_sampler.h"
#include "../../Include/level_flare.h"

#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstring>
#include <cwchar>

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{
inline constexpr char kFlareShader[] = R"(
cbuffer C : register(b0) { row_major float4x4 vp; float4 corners[4]; float4 color; };
Texture2D gradient : register(t0);
Texture2D position : register(t1);
SamplerState linearWrap : register(s0);
struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
V VSMain(uint id : SV_VertexID)
{
    V o;
    o.pos = mul(corners[id], vp);
    o.uv = float2(id >> 1, id & 1);
    return o;
}
float4 PSMain(V i) : SV_Target
{
    float depth = position.Load(int3(i.pos.xy, 0)).z;
    if (depth < 0.01f)
        depth = 100000.0f;
    clip(depth - 1.7f);
    return gradient.Sample(linearWrap, i.uv) * color;
}
// Sun disc (effects_sun.ps). It is drawn into the sky layer, which geometry
// covers later, so R4's depth test and HUD clip have nothing to remove.
float4 PSSun(V i) : SV_Target
{
    return gradient.Sample(linearWrap, i.uv) * color;
}
)";

inline bool flareOmitted()
{
    static const bool omit = r5_diag_gate::has("-level_flare_omit");
    return omit;
}

enum class FlareMode { Gradient, SunAdditive, SunOpaque };

class FlarePass
{
public:
    FlarePass() = default;
    explicit FlarePass(FlareMode mode) : mode_(mode) {}

    // texture and position must be in PIXEL_SHADER_RESOURCE, target in
    // RENDER_TARGET. S_FALSE means the draw was deliberately omitted.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list, unsigned slot,
        ID3D12Resource* target, ID3D12Resource* texture, ID3D12Resource* position,
        const float viewProjection[16], const level_flare::Quad& quad)
    {
        if (!target || !texture || !position || slot >= kSlots)
            return R5_UNEXPECTED;
        if (mode_ == FlareMode::Gradient && flareOmitted())
            return S_FALSE;
        const auto desc = target->GetDesc();
        HRESULT hr = ensure(device, desc.Format);
        if (FAILED(hr))
            return hr;

        auto srvHandle = srvHeap_->GetCPUDescriptorHandleForHeapStart();
        srvHandle.ptr += SIZE_T(slot * 2) * srvStride_;
        for (ID3D12Resource* resource : {texture, position})
        {
            const auto source = resource->GetDesc();
            D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
            srv.Format = source.Format;
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srv.Texture2D.MipLevels = source.MipLevels;
            device->CreateShaderResourceView(resource, &srv, srvHandle);
            srvHandle.ptr += srvStride_;
        }
        auto rtv = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr += SIZE_T(slot) * rtvStride_;
        device->CreateRenderTargetView(target, nullptr, rtv);

        float constants[36];
        std::memcpy(constants, viewProjection, 16 * sizeof(float));
        std::memcpy(constants + 16, quad.corners, 16 * sizeof(float));
        std::memcpy(constants + 32, quad.color, 4 * sizeof(float));
        ID3D12DescriptorHeap* heaps[] = {srvHeap_.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(root_.Get());
        list->SetPipelineState(pso_.Get());
        list->SetGraphicsRoot32BitConstants(0, 36, constants, 0);
        auto table = srvHeap_->GetGPUDescriptorHandleForHeapStart();
        table.ptr += UINT64(slot * 2) * srvStride_;
        list->SetGraphicsRootDescriptorTable(1, table);
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        const D3D12_VIEWPORT viewport{0.f, 0.f, static_cast<float>(desc.Width), static_cast<float>(desc.Height), 0.f, 1.f};
        const D3D12_RECT scissor{0, 0, static_cast<LONG>(desc.Width), static_cast<LONG>(desc.Height)};
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        list->DrawInstanced(4, 1, 0, 0);
        return S_OK;
    }

    void reset() { *this = FlarePass{mode_}; }

private:
    static constexpr unsigned kSlots = 8;

    HRESULT ensure(ID3D12Device* device, DXGI_FORMAT format)
    {
        if (pso_)
            return format == psoFormat_ ? S_OK : E_INVALIDARG;
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3 |
            D3DCOMPILE_WARNINGS_ARE_ERRORS;
        Microsoft::WRL::ComPtr<ID3DBlob> vs, ps, blob;
        HRESULT hr = r5_shader::compile(kFlareShader, sizeof(kFlareShader) - 1, "r5_native_flare.h", nullptr, nullptr,
            "VSMain", "vs_5_0", flags, 0, &vs, nullptr);
        if (FAILED(hr))
            return hr;
        hr = r5_shader::compile(kFlareShader, sizeof(kFlareShader) - 1, "r5_native_flare.h", nullptr, nullptr,
            mode_ == FlareMode::Gradient ? "PSMain" : "PSSun", "ps_5_0", flags, 0, &ps, nullptr);
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0};
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.Num32BitValues = 36;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable = {1, &range};
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        sampler.MipLODBias = r5_sampler::mainMipBias();
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        const D3D12_ROOT_SIGNATURE_DESC root{2, params, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        hr = D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr);
        if (FAILED(hr))
            return hr;
        hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
            IID_PPV_ARGS(root_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;

        D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline{};
        pipeline.pRootSignature = root_.Get();
        pipeline.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        pipeline.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        auto& blend = pipeline.BlendState.RenderTarget[0];
        blend.BlendEnable = mode_ == FlareMode::SunOpaque ? FALSE : TRUE;
        blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        blend.DestBlend = D3D12_BLEND_ONE;
        blend.BlendOp = D3D12_BLEND_OP_ADD;
        blend.SrcBlendAlpha = D3D12_BLEND_SRC_ALPHA;
        blend.DestBlendAlpha = D3D12_BLEND_ONE;
        blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        pipeline.SampleMask = UINT_MAX;
        pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        pipeline.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        pipeline.RasterizerState.DepthClipEnable = TRUE;
        pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pipeline.NumRenderTargets = 1;
        pipeline.RTVFormats[0] = format;
        pipeline.SampleDesc.Count = 1;
        hr = r5_shader::graphicsPipeline(device, &pipeline, IID_PPV_ARGS(pso_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kSlots * 2,
            D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(srvHeap_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;
        heap = {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, kSlots, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(rtvHeap_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;
        srvStride_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        rtvStride_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        psoFormat_ = format;
        return S_OK;
    }

    FlareMode mode_ = FlareMode::Gradient;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvHeap_, rtvHeap_;
    UINT srvStride_ = 0, rtvStride_ = 0;
    DXGI_FORMAT psoFormat_ = DXGI_FORMAT_UNKNOWN;
};
} // namespace r5::native
