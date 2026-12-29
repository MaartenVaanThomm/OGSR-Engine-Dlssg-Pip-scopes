#pragma once

#include "r5_native_post_blur.h"
#include "../../Include/level_post_dof.h"
#include "../../Include/level_post_dof_shader.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{
template <std::size_t Slots>
class PostDofPass
{
public:
    using Image = typename PostBlurPass<Slots>::Output;
    static constexpr auto kFormat = PostBlurPass<Slots>::kFormat;
    static constexpr auto kSrv = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    static constexpr auto kRt = D3D12_RESOURCE_STATE_RENDER_TARGET;

    // The slot has retired. The DOF snapshot and blur2 enter and leave in SRV
    // state, the source in its declared state, and the output stays in RT.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list, std::size_t slot,
        const Image& source, const Image& blur2, ID3D12Resource* depth,
        const level_post_dof::Inputs& inputs, Image& output)
    {
        return draw(device, list, slot, false, source, blur2, depth, inputs, output);
    }

    HRESULT recordFixture(ID3D12Device* device, ID3D12GraphicsCommandList* list, std::size_t slot,
        const Image& source, const Image& blur2, Image& output)
    {
        const auto extent = source.extent;
        if (slot >= Slots || !source.resource || !blur2.resource || extent.width < 2 || !extent.height)
            return E_INVALIDARG;
        HRESULT hr = ensurePipeline(device);
        if (FAILED(hr))
            return hr;
        auto& depth = slots_[slot].fixtureDepth;
        hr = ensureTarget(device, depth, extent, DXGI_FORMAT_R32_FLOAT);
        if (FAILED(hr))
            return hr;

        const auto rtv = rtvHandle(slot * 3 + 2);
        device->CreateRenderTargetView(depth.Get(), nullptr, rtv);
        const LONG width = static_cast<LONG>(extent.width);
        const LONG height = static_cast<LONG>(extent.height);
        const D3D12_RECT nearHalf{0, 0, width / 2, height};
        const float farClear[4] = {level_post_dof::fixtureFarDepth};
        const float nearClear[4] = {level_post_dof::fixtureNearDepth};
        list->ClearRenderTargetView(rtv, farClear, 0, nullptr);
        list->ClearRenderTargetView(rtv, nearClear, 1, &nearHalf);
        transition(list, depth.Get(), kRt, kSrv);
        hr = draw(device, list, slot, true, source, blur2, depth.Get(),
            level_post_dof::fixtureInputs(extent.width, extent.height), output);
        transition(list, depth.Get(), kSrv, kRt);
        return hr;
    }

    std::size_t resourceCount() const
    {
        std::size_t count = 0;
        for (const auto& slot : slots_)
        {
            count += slot.liveOutput.Get() != nullptr;
            count += slot.fixtureOutput.Get() != nullptr;
            count += slot.fixtureDepth.Get() != nullptr;
        }
        return count;
    }

    void reset()
    {
        slots_ = {};
        pipeline_ = {};
    }

private:
    using Texture = Microsoft::WRL::ComPtr<ID3D12Resource>;
    using Extent = level_post_blur::Extent;
    struct Slot
    {
        Texture liveOutput, fixtureOutput, fixtureDepth;
    };
    struct Pipeline
    {
        Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> pso;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvs, rtvs;
        UINT srvStride = 0, rtvStride = 0;
    };

    static void transition(ID3D12GraphicsCommandList* list, ID3D12Resource* texture,
        D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
    {
        if (before == after)
            return;
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {texture, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
        list->ResourceBarrier(1, &barrier);
    }

    static HRESULT ensureTarget(ID3D12Device* device, Texture& texture, Extent extent, DXGI_FORMAT format)
    {
        if (texture)
        {
            const auto desc = texture->GetDesc();
            if (desc.Width == extent.width && desc.Height == extent.height)
                return S_OK;
        }
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = extent.width;
        desc.Height = extent.height;
        desc.DepthOrArraySize = desc.MipLevels = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        Texture replacement;
        const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
            &desc, kRt, nullptr, IID_PPV_ARGS(&replacement));
        if (SUCCEEDED(hr))
            texture = std::move(replacement);
        return hr;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle(std::size_t index) const
    {
        auto handle = pipeline_.rtvs->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += index * pipeline_.rtvStride;
        return handle;
    }

    HRESULT draw(ID3D12Device* device, ID3D12GraphicsCommandList* list, std::size_t index, bool fixture,
        const Image& source, const Image& blur2, ID3D12Resource* depth,
        const level_post_dof::Inputs& inputs, Image& output)
    {
        if (index >= Slots || !source.resource || !blur2.resource || !depth ||
            !source.extent.width || !source.extent.height || !level_post_dof::validShaderInputs(inputs))
            return E_INVALIDARG;
        const auto depthDesc = depth->GetDesc();
        if (source.resource->GetDesc().Format != kFormat || blur2.resource->GetDesc().Format != kFormat ||
            depthDesc.Format != (fixture ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R32_TYPELESS) ||
            depthDesc.Width != inputs.depthWidth || depthDesc.Height != inputs.depthHeight)
            return E_INVALIDARG;
        HRESULT hr = ensurePipeline(device);
        if (FAILED(hr))
            return hr;
        auto& slot = slots_[index];
        auto& target = fixture ? slot.fixtureOutput : slot.liveOutput;
        hr = ensureTarget(device, target, source.extent, kFormat);
        if (FAILED(hr))
            return hr;

        const auto rtv = rtvHandle(index * 3 + (fixture ? 1 : 0));
        device->CreateRenderTargetView(target.Get(), nullptr, rtv);
        const std::size_t srvOffset = index * 6 + (fixture ? 3 : 0);
        auto cpu = pipeline_.srvs->GetCPUDescriptorHandleForHeapStart();
        cpu.ptr += srvOffset * pipeline_.srvStride;
        const auto writeSrv = [&](ID3D12Resource* image, DXGI_FORMAT format) {
            D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
            desc.Format = format;
            desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            desc.Texture2D.MipLevels = 1;
            device->CreateShaderResourceView(image, &desc, cpu);
            cpu.ptr += pipeline_.srvStride;
        };
        writeSrv(source.resource, kFormat);
        writeSrv(blur2.resource, kFormat);
        writeSrv(depth, DXGI_FORMAT_R32_FLOAT);

        const auto [width, height] = source.extent;
        const auto constants = level_post_dof::shaderConstants(inputs, width, height);
        const D3D12_VIEWPORT viewport{0.f, 0.f, static_cast<float>(width), static_cast<float>(height), 0.f, 1.f};
        const D3D12_RECT scissor{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
        auto table = pipeline_.srvs->GetGPUDescriptorHandleForHeapStart();
        table.ptr += srvOffset * pipeline_.srvStride;

        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        transition(list, source.resource, source.state, kSrv);
        transition(list, blur2.resource, blur2.state, kSrv);
        ID3D12DescriptorHeap* heaps[] = {pipeline_.srvs.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(pipeline_.root.Get());
        list->SetPipelineState(pipeline_.pso.Get());
        list->SetGraphicsRoot32BitConstants(0, sizeof(constants) / sizeof(float), &constants, 0);
        list->SetGraphicsRootDescriptorTable(1, table);
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(3, 1, 0, 0);
        transition(list, source.resource, kSrv, source.state);
        transition(list, blur2.resource, kSrv, blur2.state);
        output = {target.Get(), source.extent, kRt};
        return S_OK;
    }

    HRESULT ensurePipeline(ID3D12Device* device)
    {
        if (pipeline_.pso)
            return S_OK;
        using Microsoft::WRL::ComPtr;
        constexpr auto& shader = level_post_dof_shader::source;
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        ComPtr<ID3DBlob> vs, ps, rootBlob;
        HRESULT hr = r5_shader::compile(shader, sizeof(shader) - 1, "level_post_dof_shader.h",
            nullptr, nullptr, "VSMain", "vs_5_0", flags, 0, &vs, nullptr);
        if (FAILED(hr))
            return hr;
        hr = r5_shader::compile(shader, sizeof(shader) - 1, "level_post_dof_shader.h",
            nullptr, nullptr, "PSMain", "ps_5_0", flags, 0, &ps, nullptr);
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_RANGE range{};
        range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        range.NumDescriptors = 3;
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.Num32BitValues = sizeof(level_post_dof::ShaderConstants) / sizeof(float);
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable = {1, &range};
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_STATIC_SAMPLER_DESC samplers[2]{};
        for (UINT i = 0; i < 2; ++i)
        {
            auto& sampler = samplers[i];
            sampler.Filter = i == 0 ? D3D12_FILTER_MIN_MAG_MIP_POINT : D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
            sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            sampler.MaxAnisotropy = 1;
            sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
            sampler.MaxLOD = D3D12_FLOAT32_MAX;
            sampler.ShaderRegister = i;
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

        Pipeline pipeline;
        hr = device->CreateRootSignature(0, rootBlob->GetBufferPointer(), rootBlob->GetBufferSize(),
            IID_PPV_ARGS(&pipeline.root));
        if (FAILED(hr))
            return hr;

        D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
        pso.pRootSignature = pipeline.root.Get();
        pso.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        pso.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        auto& blend = pso.BlendState.RenderTarget[0];
        blend.SrcBlend = blend.SrcBlendAlpha = D3D12_BLEND_ONE;
        blend.DestBlend = blend.DestBlendAlpha = D3D12_BLEND_ZERO;
        blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        blend.LogicOp = D3D12_LOGIC_OP_NOOP;
        blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        pso.SampleMask = UINT_MAX;
        pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        pso.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        pso.RasterizerState.DepthClipEnable = TRUE;
        pso.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pso.NumRenderTargets = 1;
        pso.RTVFormats[0] = kFormat;
        pso.SampleDesc.Count = 1;
        hr = r5_shader::graphicsPipeline(device, &pso, IID_PPV_ARGS(&pipeline.pso));
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap.NumDescriptors = static_cast<UINT>(Slots * 6);
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&pipeline.srvs));
        if (FAILED(hr))
            return hr;
        pipeline.srvStride = device->GetDescriptorHandleIncrementSize(heap.Type);

        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heap.NumDescriptors = static_cast<UINT>(Slots * 3);
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&pipeline.rtvs));
        if (FAILED(hr))
            return hr;
        pipeline.rtvStride = device->GetDescriptorHandleIncrementSize(heap.Type);
        pipeline_ = std::move(pipeline);
        return S_OK;
    }

    std::array<Slot, Slots> slots_{};
    Pipeline pipeline_{};
};
} // namespace r5::native
