// Native engine wallmarks: R4's effects_wallmark and effects_wallmark_blood,
// blended into the G-buffer albedo against the scene depth.
// Author: Claude Sonnet 5.6 (Claude Code).
#pragma once

#include "../../Include/level_dynamic_wallmark.h"

#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstring>
#include <map>
#include <tuple>
#include "../../Include/r5_shader.h"

namespace r5::native
{
inline constexpr char kDynamicWallmarkShader[] = R"(
cbuffer C : register(b0) { row_major float4x4 vp; float4 blood; };
Texture2D base : register(t0);
SamplerState rtLinear : register(s0);
SamplerState baseSampler : register(s1);
struct A { float3 pos : POSITION; float4 color : COLOR; float2 uv : TEXCOORD; };
struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; float4 color : COLOR; };
V VSMain(A a)
{
    V o;
    o.pos = mul(float4(a.pos, 1.0f), vp);
    o.uv = a.uv;
    o.color = a.color;
    return o;
}
float4 PSMain(V i) : SV_Target
{
    float4 res = base.Sample(rtLinear, i.uv);
    res.a *= 1.0f - i.color.a;
    res.rgb = lerp(i.color.rgb, res.rgb, res.a);
    clip(res.a - 0.0000001f);
    return res;
}
float4 PSBlood(V i) : SV_Target
{
    float4 res = base.Sample(baseSampler, i.uv);
    res.rgb *= blood.x;
    res.a = saturate(res.a * 1.7f - 0.7f) * blood.y;
    res.a *= 1.0f - i.color.a;
    return res;
}
)";

class DynamicWallmarkPass
{
public:
    // textures: one per batch, in PIXEL_SHADER_RESOURCE. Changes the root
    // signature, heaps, render targets and topology; the caller restores them.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list, unsigned slot,
        const level_dynamic_wallmark::Stream& stream, ID3D12Resource* const* textures,
        D3D12_CPU_DESCRIPTOR_HANDLE albedo, D3D12_CPU_DESCRIPTOR_HANDLE dsv,
        const D3D12_VIEWPORT& viewport, const D3D12_RECT& scissor, UINT anisotropy, float mipBias) noexcept
    {
        if (!device || !list || !textures || slot >= kSlots || !level_dynamic_wallmark::validate(stream))
            return E_INVALIDARG;
        HRESULT hr = ensure(device, anisotropy, mipBias);
        if (FAILED(hr))
            return hr;
        const unsigned lane = slot * 2 + (stream.pip ? 1u : 0u);

        const UINT64 bytes = stream.vertices.size() * sizeof(level_dynamic_wallmark::Vertex);
        auto& buffer = vertices_[lane];
        if (!buffer || buffer->GetDesc().Width < bytes)
        {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_UPLOAD;
            D3D12_RESOURCE_DESC d{};
            d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            d.Width = (bytes + 0xffffu) & ~UINT64(0xffffu);
            d.Height = d.DepthOrArraySize = d.MipLevels = 1;
            d.SampleDesc.Count = 1;
            d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d,
                D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(buffer.ReleaseAndGetAddressOf()));
            if (FAILED(hr))
                return hr;
        }
        const D3D12_RANGE noRead{0, 0};
        void* mapped = nullptr;
        hr = buffer->Map(0, &noRead, &mapped);
        if (FAILED(hr))
            return hr;
        std::memcpy(mapped, stream.vertices.data(), static_cast<size_t>(bytes));
        buffer->Unmap(0, nullptr);

        auto cpu = srvHeap_->GetCPUDescriptorHandleForHeapStart();
        cpu.ptr += SIZE_T(lane) * level_dynamic_wallmark::kMaxBatches * srvStride_;
        for (std::size_t i = 0; i < stream.batches.size(); ++i)
        {
            if (!textures[i])
            {
                cpu.ptr += srvStride_;
                continue;
            }
            const auto source = textures[i]->GetDesc();
            D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
            srv.Format = source.Format;
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srv.Texture2D.MipLevels = source.MipLevels;
            device->CreateShaderResourceView(textures[i], &srv, cpu);
            cpu.ptr += srvStride_;
        }

        float constants[20]{};
        std::memcpy(constants, stream.viewProjection, 16 * sizeof(float));
        std::memcpy(constants + 16, stream.bloodScale, 2 * sizeof(float));
        ID3D12DescriptorHeap* heaps[] = {srvHeap_.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(root_.Get());
        list->SetGraphicsRoot32BitConstants(0, 20, constants, 0);
        list->OMSetRenderTargets(1, &albedo, FALSE, &dsv);
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        const D3D12_VERTEX_BUFFER_VIEW vb{buffer->GetGPUVirtualAddress(), static_cast<UINT>(bytes),
            static_cast<UINT>(sizeof(level_dynamic_wallmark::Vertex))};
        list->IASetVertexBuffers(0, 1, &vb);
        auto table = srvHeap_->GetGPUDescriptorHandleForHeapStart();
        table.ptr += UINT64(lane) * level_dynamic_wallmark::kMaxBatches * srvStride_;
        for (std::size_t i = 0; i < stream.batches.size(); ++i)
        {
            const level_dynamic_wallmark::Batch& batch = stream.batches[i];
            if (!textures[i]) // missing or unsupported image, named by the caller
            {
                table.ptr += srvStride_;
                continue;
            }
            ID3D12PipelineState* pso = nullptr;
            hr = pipeline(device, batch, pso);
            if (FAILED(hr))
                return hr;
            list->SetPipelineState(pso);
            list->SetGraphicsRootDescriptorTable(1, table);
            list->DrawInstanced(batch.count, 1, batch.first, 0);
            table.ptr += srvStride_;
        }
        return S_OK;
    }

    void reset() noexcept { *this = DynamicWallmarkPass{}; }

private:
    static constexpr unsigned kSlots = 8;
    using Key = std::tuple<bool, bool, UINT, UINT, UINT, UINT, UINT>;

    HRESULT ensure(ID3D12Device* device, UINT anisotropy, float mipBias) noexcept
    {
        if (root_)
            return anisotropy == anisotropy_ && mipBias == mipBias_ ? S_OK : E_INVALIDARG;
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3 |
            D3DCOMPILE_WARNINGS_ARE_ERRORS;
        const auto compile = [](const char* entry, const char* target, Microsoft::WRL::ComPtr<ID3DBlob>& out) {
            return r5_shader::compile(kDynamicWallmarkShader, sizeof(kDynamicWallmarkShader) - 1,
                "r5_native_dynamic_wallmark.h", nullptr, nullptr, entry, target, flags, 0, &out, nullptr);
        };
        HRESULT hr = compile("VSMain", "vs_5_0", vs_);
        if (SUCCEEDED(hr))
            hr = compile("PSMain", "ps_5_0", ps_);
        if (SUCCEEDED(hr))
            hr = compile("PSBlood", "ps_5_0", blood_);
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
            UINT(kSlots * 2 * level_dynamic_wallmark::kMaxBatches), D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(srvHeap_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;
        srvStride_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.Num32BitValues = 20;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable = {1, &range};
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        // smp_rtlinear (clamp, linear, no mip filter) and smp_base (aniso wrap).
        D3D12_STATIC_SAMPLER_DESC samplers[2]{};
        for (auto& s : samplers)
        {
            s.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
            s.MaxLOD = D3D12_FLOAT32_MAX;
            s.MipLODBias = mipBias;
            s.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        }
        samplers[0].Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        samplers[0].AddressU = samplers[0].AddressV = samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        samplers[1].Filter = D3D12_FILTER_ANISOTROPIC;
        samplers[1].MaxAnisotropy = anisotropy < 1 ? 1 : anisotropy > 16 ? 16 : anisotropy;
        samplers[1].AddressU = samplers[1].AddressV = samplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplers[1].ShaderRegister = 1;
        const D3D12_ROOT_SIGNATURE_DESC root{2, params, 2, samplers,
            D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
        Microsoft::WRL::ComPtr<ID3DBlob> blob;
        hr = D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr);
        if (FAILED(hr))
            return hr;
        hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
            IID_PPV_ARGS(root_.ReleaseAndGetAddressOf()));
        anisotropy_ = anisotropy;
        mipBias_ = mipBias;
        return hr;
    }

    HRESULT pipeline(ID3D12Device* device, const level_dynamic_wallmark::Batch& batch,
        ID3D12PipelineState*& out) noexcept
    {
        const Key key{batch.blood, batch.cullNone, batch.srcBlend, batch.destBlend, batch.srcAlpha,
            batch.destAlpha, batch.writeMask};
        const auto found = psos_.find(key);
        if (found != psos_.end())
        {
            out = found->second.Get();
            return S_OK;
        }
        const D3D12_INPUT_ELEMENT_DESC layout[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root_.Get();
        desc.VS = {vs_->GetBufferPointer(), vs_->GetBufferSize()};
        ID3DBlob* ps = batch.blood ? blood_.Get() : ps_.Get();
        desc.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        desc.InputLayout = {layout, 3};
        auto& blend = desc.BlendState.RenderTarget[0];
        blend.BlendEnable = TRUE;
        blend.SrcBlend = static_cast<D3D12_BLEND>(batch.srcBlend);
        blend.DestBlend = static_cast<D3D12_BLEND>(batch.destBlend);
        blend.SrcBlendAlpha = static_cast<D3D12_BLEND>(batch.srcAlpha);
        blend.DestBlendAlpha = static_cast<D3D12_BLEND>(batch.destAlpha);
        blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        blend.RenderTargetWriteMask = static_cast<UINT8>(batch.writeMask);
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = batch.cullNone ? D3D12_CULL_MODE_NONE : D3D12_CULL_MODE_BACK;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = TRUE;
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> pso;
        const HRESULT hr = r5_shader::graphicsPipeline(device, &desc, IID_PPV_ARGS(&pso));
        if (FAILED(hr))
            return hr;
        out = pso.Get();
        psos_[key] = std::move(pso);
        return S_OK;
    }

    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3DBlob> vs_, ps_, blood_;
    std::map<Key, Microsoft::WRL::ComPtr<ID3D12PipelineState>> psos_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvHeap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> vertices_[kSlots * 2];
    UINT srvStride_ = 0;
    UINT anisotropy_ = 0;
    float mipBias_ = 0.f;
};
} // namespace r5::native
