// Native world-space UI: R4's effects_bullet_tracer. Additive on the finished
// image, no depth buffer; clipped against the G-buffer view depth like the
// R4 pixel shader. Author: Claude Sonnet 5.6 (Claude Code).
#pragma once

#include "r5_native_sampler.h"
#include "../../Include/level_world_ui.h"

#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstring>

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{
inline constexpr char kWorldUiShader[] = R"(
cbuffer C : register(b0) { row_major float4x4 vp; float4 viewZ; };
Texture2D base : register(t0);
Texture2D position : register(t1);
SamplerState baseSampler : register(s0);
struct A { float3 pos : POSITION; float4 color : COLOR; float2 uv : TEXCOORD; };
struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; float depth : TEXCOORD1; float4 color : COLOR; };
V VSMain(A a)
{
    V o;
    const float4 world = float4(a.pos, 1.0f);
    o.pos = mul(world, vp);
    o.uv = a.uv;
    o.depth = dot(world, viewZ);
    o.color = a.color;
    return o;
}
float4 PSMain(V i) : SV_Target
{
    float space = position.Load(int3(i.pos.xy, 0)).z;
    if (space < 0.01f)
        space = 100000.0f; // the sky is not in the position buffer
    clip(space - i.depth - 0.1f);
    return base.Sample(baseSampler, i.uv) * i.color;
}
)";

class WorldUiPass
{
public:
    // texture and position in PIXEL_SHADER_RESOURCE, target in RENDER_TARGET.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list, unsigned slot,
        ID3D12Resource* target, ID3D12Resource* texture, ID3D12Resource* position,
        const level_world_ui::Stream& stream) noexcept
    {
        if (!device || !list || !target || !texture || !position || slot >= kSlots)
            return R5_UNEXPECTED;
        if (!level_world_ui::validate(stream))
            return E_INVALIDARG;
        const auto desc = target->GetDesc();
        HRESULT hr = ensure(device, desc.Format);
        if (FAILED(hr))
            return hr;

        // The slot's previous use has retired, so its vertex buffer is free.
        const UINT64 bytes = stream.vertices.size() * sizeof(level_world_ui::Vertex);
        auto& buffer = vertices_[slot];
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

        float constants[20];
        std::memcpy(constants, stream.viewProjection, 16 * sizeof(float));
        std::memcpy(constants + 16, stream.viewZ, 4 * sizeof(float));
        ID3D12DescriptorHeap* heaps[] = {srvHeap_.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(root_.Get());
        list->SetPipelineState(pso_.Get());
        list->SetGraphicsRoot32BitConstants(0, 20, constants, 0);
        auto table = srvHeap_->GetGPUDescriptorHandleForHeapStart();
        table.ptr += UINT64(slot * 2) * srvStride_;
        list->SetGraphicsRootDescriptorTable(1, table);
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        const D3D12_VIEWPORT viewport{0.f, 0.f, static_cast<float>(desc.Width), static_cast<float>(desc.Height), 0.f, 1.f};
        const D3D12_RECT scissor{0, 0, static_cast<LONG>(desc.Width), static_cast<LONG>(desc.Height)};
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        const D3D12_VERTEX_BUFFER_VIEW vb{buffer->GetGPUVirtualAddress(), static_cast<UINT>(bytes),
            static_cast<UINT>(sizeof(level_world_ui::Vertex))};
        list->IASetVertexBuffers(0, 1, &vb);
        list->DrawInstanced(static_cast<UINT>(stream.vertices.size()), 1, 0, 0);
        return S_OK;
    }

    void reset() noexcept { *this = WorldUiPass{}; }

private:
    static constexpr unsigned kSlots = 8;

    HRESULT ensure(ID3D12Device* device, DXGI_FORMAT format) noexcept
    {
        if (pso_)
            return format == psoFormat_ ? S_OK : E_INVALIDARG;
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3 |
            D3DCOMPILE_WARNINGS_ARE_ERRORS;
        Microsoft::WRL::ComPtr<ID3DBlob> vs, ps, blob;
        HRESULT hr = r5_shader::compile(kWorldUiShader, sizeof(kWorldUiShader) - 1, "r5_native_world_ui.h", nullptr,
            nullptr, "VSMain", "vs_5_0", flags, 0, &vs, nullptr);
        if (FAILED(hr))
            return hr;
        hr = r5_shader::compile(kWorldUiShader, sizeof(kWorldUiShader) - 1, "r5_native_world_ui.h", nullptr,
            nullptr, "PSMain", "ps_5_0", flags, 0, &ps, nullptr);
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0};
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.Num32BitValues = 20;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable = {1, &range};
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_ANISOTROPIC;
        sampler.MaxAnisotropy = 8;
        sampler.MipLODBias = r5_sampler::mainMipBias();
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        const D3D12_ROOT_SIGNATURE_DESC root{2, params, 1, &sampler,
            D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
        hr = D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr);
        if (FAILED(hr))
            return hr;
        hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
            IID_PPV_ARGS(root_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;

        const D3D12_INPUT_ELEMENT_DESC layout[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline{};
        pipeline.pRootSignature = root_.Get();
        pipeline.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        pipeline.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        pipeline.InputLayout = {layout, 3};
        auto& blend = pipeline.BlendState.RenderTarget[0];
        blend.BlendEnable = TRUE;
        blend.SrcBlend = blend.DestBlend = blend.SrcBlendAlpha = blend.DestBlendAlpha = D3D12_BLEND_ONE;
        blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        pipeline.SampleMask = UINT_MAX;
        pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        pipeline.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        pipeline.RasterizerState.DepthClipEnable = TRUE;
        pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pipeline.NumRenderTargets = 1;
        pipeline.RTVFormats[0] = format;
        pipeline.SampleDesc.Count = 1;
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
        return r5_shader::graphicsPipeline(device, &pipeline, IID_PPV_ARGS(pso_.ReleaseAndGetAddressOf()));
    }

    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvHeap_, rtvHeap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> vertices_[kSlots];
    UINT srvStride_ = 0, rtvStride_ = 0;
    DXGI_FORMAT psoFormat_ = DXGI_FORMAT_UNKNOWN;
};
} // namespace r5::native
