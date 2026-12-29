#pragma once

#include "r5_native_sampler.h"
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include "../../Include/level_post_pp.h"
#include "../../Include/level_post_pp_shader.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{
struct PostPpConstants
{
    level_post_pp::UvRect rightUv;
    level_post_pp::UvRect leftUv;
    level_post_pp::UvRect noiseUv;
    level_post_pp::Float3 brightness;
    float noiseMipBias;
    level_post_pp::Float2 inverseExtent;
    UINT color;
    UINT grayColor;
    UINT applyPhasePp;
};
static_assert(sizeof(PostPpConstants) == 21 * sizeof(UINT));

template<unsigned SlotCount>
class PostPpPass
{
public:
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list, unsigned slot,
        ID3D12Resource* scene, ID3D12Resource* noise, ID3D12Resource* output,
        const level_post_pp::Settings& settings)
    {
        const auto desc = output->GetDesc();
        HRESULT hr = ensure(device, desc.Format);
        if (FAILED(hr))
            return hr;

        const auto tableIndex = slot * 2;
        auto srvHandle = srvHeap_->GetCPUDescriptorHandleForHeapStart();
        srvHandle.ptr += SIZE_T(tableIndex) * srvStride_;
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        device->CreateShaderResourceView(scene, &srv, srvHandle);
        srvHandle.ptr += srvStride_;
        srv.Format = noise ? noise->GetDesc().Format : DXGI_FORMAT_R8G8B8A8_UNORM;
        srv.Texture2D.MipLevels = noise ? noise->GetDesc().MipLevels : 1;
        device->CreateShaderResourceView(noise, &srv, srvHandle);

        auto rtv = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr += SIZE_T(slot) * rtvStride_;
        device->CreateRenderTargetView(output, nullptr, rtv);

        const float width = static_cast<float>(desc.Width);
        const float height = static_cast<float>(desc.Height);
        const PostPpConstants constants{settings.scene.right, settings.scene.left,
            settings.noise, settings.brightness, settings.noiseMipBias,
            {1.f / width, 1.f / height}, settings.color, settings.grayColor, noise ? 1u : 0u};

        ID3D12DescriptorHeap* heaps[] = {srvHeap_.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(root_.Get());
        list->SetPipelineState(pso_.Get());
        list->SetGraphicsRoot32BitConstants(0, kConstantCount, &constants, 0);
        auto table = srvHeap_->GetGPUDescriptorHandleForHeapStart();
        table.ptr += UINT64(tableIndex) * srvStride_;
        list->SetGraphicsRootDescriptorTable(1, table);
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        const D3D12_VIEWPORT viewport{0.f, 0.f, width, height, 0.f, 1.f};
        const D3D12_RECT scissor{0, 0, static_cast<LONG>(desc.Width), static_cast<LONG>(desc.Height)};
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(3, 1, 0, 0);
        return S_OK;
    }

    void reset() { *this = PostPpPass{}; }

private:
    static constexpr UINT kConstantCount = sizeof(PostPpConstants) / sizeof(UINT);

    HRESULT ensure(ID3D12Device* device, DXGI_FORMAT format)
    {
        if (pso_)
            return S_OK;

        constexpr auto& shader = level_post_pp_shader::source;
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3 |
            D3DCOMPILE_WARNINGS_ARE_ERRORS;
        Microsoft::WRL::ComPtr<ID3DBlob> vs, ps, rootBlob;
        HRESULT hr = r5_shader::compile(shader, sizeof(shader) - 1, "level_post_pp_shader.h",
            nullptr, nullptr, "VSMain", "vs_5_0", flags, 0, &vs, nullptr);
        if (FAILED(hr))
            return hr;
        hr = r5_shader::compile(shader, sizeof(shader) - 1, "level_post_pp_shader.h",
            nullptr, nullptr, "PSMain", "ps_5_0", flags, 0, &ps, nullptr);
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_RANGE range{};
        range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        range.NumDescriptors = 2;
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.Num32BitValues = kConstantCount;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable = {1, &range};
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC samplers[2]{};
        for (UINT i = 0; i < 2; ++i)
        {
            auto& sampler = samplers[i];
            sampler.Filter = i == 0 ? D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT : D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            sampler.AddressU = sampler.AddressV = sampler.AddressW =
                i == 0 ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            sampler.MaxAnisotropy = 1;
            sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
            sampler.MaxLOD = i == 0 ? 0.f : D3D12_FLOAT32_MAX;
            sampler.ShaderRegister = i;
            if (i == 1) // the wrapped noise, the only mipped read
                sampler.MipLODBias = r5_sampler::mainMipBias();
            sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        }

        D3D12_ROOT_SIGNATURE_DESC root{};
        root.NumParameters = 2;
        root.pParameters = params;
        root.NumStaticSamplers = 2;
        root.pStaticSamplers = samplers;
        hr = D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &rootBlob, nullptr);
        if (FAILED(hr))
            return hr;
        hr = device->CreateRootSignature(0, rootBlob->GetBufferPointer(), rootBlob->GetBufferSize(),
            IID_PPV_ARGS(root_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;
        r5_sampler::note(r5_sampler::postPpBuilt);

        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap.NumDescriptors = SlotCount * 2;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(srvHeap_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;
        srvStride_ = device->GetDescriptorHandleIncrementSize(heap.Type);
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heap.NumDescriptors = SlotCount;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(rtvHeap_.ReleaseAndGetAddressOf()));
        if (FAILED(hr))
            return hr;
        rtvStride_ = device->GetDescriptorHandleIncrementSize(heap.Type);

        D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline{};
        pipeline.pRootSignature = root_.Get();
        pipeline.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        pipeline.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        pipeline.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        pipeline.SampleMask = UINT_MAX;
        pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        pipeline.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        pipeline.RasterizerState.DepthClipEnable = TRUE;
        pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pipeline.NumRenderTargets = 1;
        pipeline.RTVFormats[0] = format;
        pipeline.SampleDesc.Count = 1;
        return r5_shader::graphicsPipeline(device, &pipeline, IID_PPV_ARGS(&pso_));
    }

    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvHeap_, rtvHeap_;
    UINT srvStride_ = 0;
    UINT rtvStride_ = 0;
};
} // namespace r5::native
