#pragma once

#include "r5_native_light_targets.h"
#include "r5_native_post_blur.h"
#include "../../Include/level_post_shafts.h"
#include "../../Include/level_post_shafts_shader.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{
template <std::size_t Slots>
class PostShaftsPass
{
public:
    using Image = typename PostBlurPass<Slots>::Output;
    static constexpr auto kFormat = PostBlurPass<Slots>::kFormat;

    HRESULT recordMask(ID3D12Device* device, ID3D12GraphicsCommandList* list, std::size_t slot,
        const LightTargets& light, level_post_shafts::Extent render,
        level_post_shafts::Extent display, Image& output)
    {
        constexpr auto plane = LightTargets::Plane::Position;
        // The LightTargets heap has ID at slot zero followed by planes in enum order.
        const auto positionSrv = light.srv(1 + static_cast<UINT>(plane));
        auto* position = light.texture(plane);
        if (slot >= Slots || !position || !positionSrv.ptr || !display.width || !display.height ||
            !render.width || !render.height)
            return E_INVALIDARG;
        const auto positionDesc = position->GetDesc();
        if (positionDesc.Width != render.width || positionDesc.Height != render.height ||
            positionDesc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT)
            return E_INVALIDARG;

        HRESULT hr = ensurePipeline(device);
        if (FAILED(hr))
            return hr;
        hr = ensureTarget(device, slot, 0, display);
        if (FAILED(hr))
            return hr;
        hr = ensureTarget(device, slot, 1, display);
        if (FAILED(hr))
            return hr;

        const auto constants = level_post_shafts::renderRes(render);
        output = draw(list, slot, 0, display, pipeline_.mask.Get(), light.srvHeap(), positionSrv,
            position, constants.data(), static_cast<UINT>(constants.size()));
        return S_OK;
    }

    // Called in E1, E2, E3 order after recordMask prepared both slot targets.
    Image recordBlur(ID3D12GraphicsCommandList* list, std::size_t slot, std::size_t pass,
        const level_post_shafts::Inputs& inputs) const
    {
        const std::size_t src = pass % 2;
        const auto srv = gpuSrv(slot, src);
        const auto& blur = inputs.blur;
        const BlurConstants constants{level_post_shafts::renderRes(inputs.display),
            blur.eyePosition, blur.eyeDirection, blur.sunDirection, blur.viewProjection,
            level_post_shafts::blurParams(blur, pass)};
        return draw(list, slot, 1 - src, inputs.display, pipeline_.blur.Get(), pipeline_.srvs.Get(), srv,
            targets_[slot][src].Get(), &constants, kBlurDwords);
    }

    HRESULT recordFinal(ID3D12Device* device, ID3D12GraphicsCommandList* list, std::size_t slot,
        const level_post_shafts::Inputs& inputs, const Image& scene, Image& output)
    {
        if (slot >= Slots || !scene.resource || !scene.extent.width || !scene.extent.height ||
            inputs.final.jitterHq != level_post_shafts::JitterHq::nullSrv)
            return E_INVALIDARG;
        const auto desc = scene.resource->GetDesc();
        if (desc.Format != kFormat || desc.Width != scene.extent.width || desc.Height != scene.extent.height ||
            scene.state != D3D12_RESOURCE_STATE_RENDER_TARGET)
            return E_INVALIDARG;

        constexpr std::size_t lastBlur = level_post_shafts::blurSteps.size() % 2;
        if (!targets_[slot][lastBlur])
            return R5_UNEXPECTED;
        const level_post_shafts::Extent extent{scene.extent.width, scene.extent.height};
        const HRESULT hr = ensureTarget(device, slot, kFinal, extent);
        if (FAILED(hr))
            return hr;

        // This descriptor belongs to the retired frame slot, just like the RTV.
        device->CreateShaderResourceView(scene.resource, nullptr, cpuSrv(slot, kFinal));
        const auto& blur = inputs.blur;
        const FinalConstants constants{{level_post_shafts::renderRes(inputs.display),
            blur.eyePosition, blur.eyeDirection, blur.sunDirection, blur.viewProjection,
            {blur.intensity, blur.length, 0.f, blur.radius}}, inputs.final.sunColor};
        output = draw(list, slot, kFinal, extent, pipeline_.final.Get(), pipeline_.srvs.Get(),
            gpuSrv(slot, lastBlur), targets_[slot][lastBlur].Get(), &constants, kFinalDwords,
            scene.resource, gpuSrv(slot, kFinal));
        return S_OK;
    }

    // The composite's added term, shafts * sun colour * intensity, without
    // the (1 - scene) factor: PSFinal with a null scene. Grade and the bloom
    // map apply that factor to their own display value.
    HRESULT recordTerm(ID3D12Device* device, ID3D12GraphicsCommandList* list, std::size_t slot,
        const level_post_shafts::Inputs& inputs, level_post_shafts::Extent extent, Image& output)
    {
        if (slot >= Slots || !extent.width || !extent.height ||
            inputs.final.jitterHq != level_post_shafts::JitterHq::nullSrv)
            return E_INVALIDARG;
        constexpr std::size_t lastBlur = level_post_shafts::blurSteps.size() % 2;
        if (!targets_[slot][lastBlur])
            return R5_UNEXPECTED;
        const HRESULT hr = ensureTarget(device, slot, kFinal, extent);
        if (FAILED(hr))
            return hr;

        D3D12_SHADER_RESOURCE_VIEW_DESC none{};
        none.Format = kFormat;
        none.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        none.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        none.Texture2D.MipLevels = 1;
        device->CreateShaderResourceView(nullptr, &none, cpuSrv(slot, kFinal));
        const auto& blur = inputs.blur;
        const FinalConstants constants{{level_post_shafts::renderRes(inputs.display),
            blur.eyePosition, blur.eyeDirection, blur.sunDirection, blur.viewProjection,
            {blur.intensity, blur.length, 0.f, blur.radius}}, inputs.final.sunColor};
        output = draw(list, slot, kFinal, extent, pipeline_.final.Get(), pipeline_.srvs.Get(),
            gpuSrv(slot, lastBlur), targets_[slot][lastBlur].Get(), &constants, kFinalDwords,
            nullptr, gpuSrv(slot, kFinal));
        return S_OK;
    }

    std::size_t resourceCount() const
    {
        std::size_t count = 0;
        for (const auto& slot : targets_)
            for (const auto& target : slot)
                count += target.Get() != nullptr;
        return count;
    }

    void reset()
    {
        targets_ = {};
        pipeline_ = {};
    }

private:
    static constexpr std::size_t kFinal = 2;
    static constexpr std::size_t kImages = 3;

    struct Pipeline
    {
        Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> mask, blur, final;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvs, srvs;
        UINT rtvStride = 0, srvStride = 0;
    };

    struct BlurConstants
    {
        std::array<float, 4> screenRes, eyePosition, eyeDirection, sunDirection;
        std::array<float, 16> viewProjection;
        std::array<float, 4> params;
    };
    static constexpr UINT kBlurDwords = 36;
    static_assert(sizeof(BlurConstants) == kBlurDwords * sizeof(float));

    struct FinalConstants
    {
        BlurConstants shafts;
        std::array<float, 4> sunColor;
    };
    static constexpr UINT kFinalDwords = kBlurDwords + 4;
    static_assert(sizeof(FinalConstants) == kFinalDwords * sizeof(float));

    D3D12_CPU_DESCRIPTOR_HANDLE cpuSrv(std::size_t slot, std::size_t image) const
    {
        auto handle = pipeline_.srvs->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += (slot * kImages + image) * pipeline_.srvStride;
        return handle;
    }

    D3D12_GPU_DESCRIPTOR_HANDLE gpuSrv(std::size_t slot, std::size_t image) const
    {
        auto handle = pipeline_.srvs->GetGPUDescriptorHandleForHeapStart();
        handle.ptr += (slot * kImages + image) * pipeline_.srvStride;
        return handle;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE rtv(std::size_t slot, std::size_t image) const
    {
        auto handle = pipeline_.rtvs->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += (slot * kImages + image) * pipeline_.rtvStride;
        return handle;
    }

    Image draw(ID3D12GraphicsCommandList* list, std::size_t slot, std::size_t dst,
        level_post_shafts::Extent extent, ID3D12PipelineState* pso, ID3D12DescriptorHeap* srvHeap,
        D3D12_GPU_DESCRIPTOR_HANDLE srv, ID3D12Resource* source, const void* constants, UINT dwords,
        ID3D12Resource* scene = nullptr, D3D12_GPU_DESCRIPTOR_HANDLE sceneSrv = {}) const
    {
        const auto [width, height] = extent;
        const D3D12_VIEWPORT viewport{0.f, 0.f, static_cast<float>(width), static_cast<float>(height), 0.f, 1.f};
        const D3D12_RECT scissor{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
        const auto target = rtv(slot, dst);
        list->OMSetRenderTargets(1, &target, FALSE, nullptr);

        // Restore every sampled target to RT state for its next consumer.
        D3D12_RESOURCE_BARRIER barriers[2]{};
        barriers[0].Type = barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barriers[0].Transition = {source, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
            D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
        barriers[1].Transition = barriers[0].Transition;
        barriers[1].Transition.pResource = scene;
        const UINT barrierCount = scene ? 2 : 1;
        list->ResourceBarrier(barrierCount, barriers);
        ID3D12DescriptorHeap* heaps[] = {srvHeap};
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(pipeline_.root.Get());
        list->SetPipelineState(pso);
        list->SetGraphicsRoot32BitConstants(0, dwords, constants, 0);
        list->SetGraphicsRootDescriptorTable(1, srv);
        if (scene || sceneSrv.ptr)
            list->SetGraphicsRootDescriptorTable(2, sceneSrv);
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(3, 1, 0, 0);
        for (auto& barrier : barriers)
            std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list->ResourceBarrier(barrierCount, barriers);
        return {targets_[slot][dst].Get(), {width, height}, D3D12_RESOURCE_STATE_RENDER_TARGET};
    }

    // The slot has retired before any resource or descriptor is replaced.
    HRESULT ensureTarget(ID3D12Device* device, std::size_t slot, std::size_t image, level_post_shafts::Extent extent)
    {
        auto& target = targets_[slot][image];
        if (target)
        {
            const auto desc = target->GetDesc();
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
        desc.Format = kFormat;
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        Microsoft::WRL::ComPtr<ID3D12Resource> replacement;
        const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
            &desc, D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&replacement));
        if (FAILED(hr))
            return hr;

        constexpr const wchar_t* names[] = {L"OGSE PhaseSSSS mask and E[2]",
            L"OGSE PhaseSSSS E[1] and E[3]", L"OGSE PhaseSSSS E[4] linear scene"};
        replacement->SetName(names[image]);
        target = std::move(replacement);
        device->CreateRenderTargetView(target.Get(), nullptr, rtv(slot, image));
        if (image != kFinal)
            device->CreateShaderResourceView(target.Get(), nullptr, cpuSrv(slot, image));
        return S_OK;
    }

    HRESULT ensurePipeline(ID3D12Device* device)
    {
        if (pipeline_.mask)
            return S_OK;
        using Microsoft::WRL::ComPtr;
        constexpr auto& shader = level_post_shafts_shader::source;
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        ComPtr<ID3DBlob> vs, mask, blur, final, rootBlob;
        HRESULT hr = r5_shader::compile(shader, sizeof(shader) - 1, "level_post_shafts_shader.h",
            nullptr, nullptr, "VSMain", "vs_5_0", flags, 0, &vs, nullptr);
        if (FAILED(hr))
            return hr;
        hr = r5_shader::compile(shader, sizeof(shader) - 1, "level_post_shafts_shader.h",
            nullptr, nullptr, "PSMain", "ps_5_0", flags, 0, &mask, nullptr);
        if (FAILED(hr))
            return hr;
        hr = r5_shader::compile(shader, sizeof(shader) - 1, "level_post_shafts_shader.h",
            nullptr, nullptr, "PSBlur", "ps_5_0", flags, 0, &blur, nullptr);
        if (FAILED(hr))
            return hr;

        hr = r5_shader::compile(shader, sizeof(shader) - 1, "level_post_shafts_shader.h",
            nullptr, nullptr, "PSFinal", "ps_5_0", flags, 0, &final, nullptr);
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_RANGE ranges[2]{};
        D3D12_ROOT_PARAMETER params[3]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.Num32BitValues = kFinalDwords;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        for (UINT i = 0; i < 2; ++i)
        {
            ranges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            ranges[i].NumDescriptors = 1;
            ranges[i].BaseShaderRegister = i;
            params[1 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            params[1 + i].DescriptorTable = {1, &ranges[i]};
            params[1 + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        }

        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.MaxAnisotropy = 1;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_ROOT_SIGNATURE_DESC root{};
        root.NumParameters = 3;
        root.pParameters = params;
        root.NumStaticSamplers = 1;
        root.pStaticSamplers = &sampler;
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
        pso.PS = {mask->GetBufferPointer(), mask->GetBufferSize()};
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
        hr = r5_shader::graphicsPipeline(device, &pso, IID_PPV_ARGS(&pipeline.mask));
        if (FAILED(hr))
            return hr;
        pso.PS = {blur->GetBufferPointer(), blur->GetBufferSize()};
        hr = r5_shader::graphicsPipeline(device, &pso, IID_PPV_ARGS(&pipeline.blur));
        if (FAILED(hr))
            return hr;

        pso.PS = {final->GetBufferPointer(), final->GetBufferSize()};
        hr = r5_shader::graphicsPipeline(device, &pso, IID_PPV_ARGS(&pipeline.final));
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heap.NumDescriptors = static_cast<UINT>(Slots * kImages);
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&pipeline.rtvs));
        if (FAILED(hr))
            return hr;
        pipeline.rtvStride = device->GetDescriptorHandleIncrementSize(heap.Type);
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&pipeline.srvs));
        if (FAILED(hr))
            return hr;
        pipeline.srvStride = device->GetDescriptorHandleIncrementSize(heap.Type);
        pipeline_ = std::move(pipeline);
        return S_OK;
    }

    std::array<std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, kImages>, Slots> targets_{};
    Pipeline pipeline_{};
};
}
