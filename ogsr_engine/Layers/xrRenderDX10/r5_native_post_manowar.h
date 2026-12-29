#pragma once

// ss_manowar in the native presentation path: mask, mask blur, two generation passes and the term
// the grade and bloom map composite. Author: Claude Sonnet 5.6 (claude-sonnet-5-6)

#include "r5_native_light_targets.h"
#include "../../Include/level_post_shafts.h"
#include "../../Include/level_post_manowar_shader.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{
template <std::size_t Slots>
class PostManowarPass
{
public:
    static constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
    static constexpr UINT kDraws = 5;

    // The grade values the mask needs to show the sky as the grade will.
    struct Look
    {
        float gradeColor[3]{};
        float exposureScale = 1.f;
        float gradeExposure = 0.f, gradeSaturation = 0.f;
        bool mainAces = false;
        float cas = 0.f; // the grade's CAS intensity, 0 when it does not sharpen
    };

    // scene (linear FP16) and LightTargets' position plane in render target state, as the OGSE mask
    // takes them. term is left in render target state.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list, std::size_t slot,
        const LightTargets& light, ID3D12Resource* scene, level_post_shafts::Extent render,
        const level_post_shafts::Inputs& inputs, const Look& look, ID3D12Resource*& term)
    {
        constexpr auto plane = LightTargets::Plane::Position;
        auto* const position = light.texture(plane);
        const auto display = inputs.display;
        if (slot >= Slots || !position || !scene || !display.width || !display.height || !render.width ||
            !render.height || render.height > 8192)
            return E_INVALIDARG;
        const auto positionDesc = position->GetDesc();
        const auto sceneDesc = scene->GetDesc();
        if (positionDesc.Width != render.width || positionDesc.Height != render.height ||
            positionDesc.Format != kFormat || sceneDesc.Width != render.width ||
            sceneDesc.Height != render.height || sceneDesc.Format != kFormat)
            return E_INVALIDARG;

        const HRESULT hr = prepare(device, slot, display, render);
        if (FAILED(hr))
            return hr;
        // These descriptors belong to the retired frame slot, like the render targets.
        device->CreateShaderResourceView(position, nullptr, cpuSrv(slot, kPositionSrv));
        device->CreateShaderResourceView(scene, nullptr, cpuSrv(slot, kPositionSrv + 1));

        const auto& blur = inputs.blur;
        const auto& manowar = inputs.manowar;
        Constants constants{};
        constants.screenRes = level_post_shafts::renderRes(display);
        constants.renderRes = level_post_shafts::renderRes(render);
        constants.eyePosition = blur.eyePosition;
        constants.eyeDirection = blur.eyeDirection;
        constants.sunDirection = blur.sunDirection;
        constants.viewProjection = blur.viewProjection;
        constants.sunColor = inputs.final.sunColor;
        constants.sunShaftsIntensity = {manowar.sunShaftsIntensity, manowar.sunShaftsIntensity,
            manowar.sunShaftsIntensity, 0.f};
        std::copy(look.gradeColor, look.gradeColor + 3, constants.gradeColor);
        constants.exposureScale = look.exposureScale;
        constants.gradeExposure = look.gradeExposure;
        constants.gradeSaturation = look.gradeSaturation;
        constants.useMainAces = look.mainAces ? 1u : 0u;
        constants.casIntensity = look.cas;

        D3D12_RESOURCE_BARRIER inputBarriers[] = {
            transition(position, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
            transition(scene, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)};
        list->ResourceBarrier(2, inputBarriers);
        draw(list, slot, kMask, display, pipeline_.mask.Get(), nullptr, gpuSrv(slot, kPositionSrv), constants);
        for (auto& barrier : inputBarriers)
            std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list->ResourceBarrier(2, inputBarriers);

        draw(list, slot, kSmoothed, display, pipeline_.blur.Get(), targets_[slot][kMask].Get(),
            gpuSrv(slot, kMask), constants);
        constants.params = {manowar.step0, manowar.radius, 0.f, 0.f};
        draw(list, slot, kPass0, display, pipeline_.generate.Get(), targets_[slot][kSmoothed].Get(),
            gpuSrv(slot, kSmoothed), constants);
        constants.params = {manowar.step1, manowar.radius, 0.f, 0.f};
        draw(list, slot, kSmoothed, display, pipeline_.generate.Get(), targets_[slot][kPass0].Get(),
            gpuSrv(slot, kPass0), constants);
        constants.params = {blur.intensity, manowar.blend, 0.f, 0.f};
        draw(list, slot, kTerm, {render.width, render.height * 2}, pipeline_.term.Get(),
            targets_[slot][kSmoothed].Get(), gpuSrv(slot, kSmoothed), constants);
        term = targets_[slot][kTerm].Get();
        return S_OK;
    }

    // The pipelines and this slot's four targets. Called every frame while ss_manowar is selected, so
    // they exist before the sun first makes rays.
    HRESULT prepare(ID3D12Device* device, std::size_t slot, level_post_shafts::Extent display,
        level_post_shafts::Extent render)
    {
        if (slot >= Slots || !display.width || !display.height || !render.width || !render.height ||
            render.height > 8192)
            return E_INVALIDARG;
        HRESULT hr = ensurePipeline(device);
        if (FAILED(hr))
            return hr;
        for (std::size_t image = 0; image < kImages; ++image)
        {
            const level_post_shafts::Extent extent =
                image == kTerm ? level_post_shafts::Extent{render.width, render.height * 2} : display;
            if (FAILED(hr = ensureTarget(device, slot, image, extent)))
                return hr;
        }
        return S_OK;
    }

    // Releases a retired slot's targets while the mode is off (1.3 GiB at 4K over three slots).
    void releaseSlot(std::size_t slot) noexcept
    {
        if (slot < Slots)
            targets_[slot] = {};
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

    HRESULT ensurePipeline(ID3D12Device* device)
    {
        if (pipeline_.mask)
            return S_OK;
        using Microsoft::WRL::ComPtr;
        constexpr auto& shader = level_post_manowar_shader::source;
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        ComPtr<ID3DBlob> vs, mask, blur, generate, term, rootBlob;
        HRESULT hr = r5_shader::compile(shader, sizeof(shader) - 1, "level_post_manowar_shader.h",
            nullptr, nullptr, "VSMain", "vs_5_0", flags, 0, &vs, nullptr);
        if (FAILED(hr))
            return hr;
        hr = r5_shader::compile(shader, sizeof(shader) - 1, "level_post_manowar_shader.h",
            nullptr, nullptr, "PSMask", "ps_5_0", flags, 0, &mask, nullptr);
        if (FAILED(hr))
            return hr;
        hr = r5_shader::compile(shader, sizeof(shader) - 1, "level_post_manowar_shader.h",
            nullptr, nullptr, "PSBlurMask", "ps_5_0", flags, 0, &blur, nullptr);
        if (FAILED(hr))
            return hr;
        hr = r5_shader::compile(shader, sizeof(shader) - 1, "level_post_manowar_shader.h",
            nullptr, nullptr, "PSGenerate", "ps_5_0", flags, 0, &generate, nullptr);
        if (FAILED(hr))
            return hr;
        hr = r5_shader::compile(shader, sizeof(shader) - 1, "level_post_manowar_shader.h",
            nullptr, nullptr, "PSTerm", "ps_5_0", flags, 0, &term, nullptr);
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_RANGE range{};
        range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        range.NumDescriptors = 2; // t0, and PSMask's t1
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.Num32BitValues = kConstantDwords;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable = {1, &range};
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.MaxAnisotropy = 1;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_ROOT_SIGNATURE_DESC root{};
        root.NumParameters = 2;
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
        const std::pair<ID3DBlob*, ComPtr<ID3D12PipelineState>*> stages[] = {{mask.Get(), &pipeline.mask},
            {blur.Get(), &pipeline.blur}, {generate.Get(), &pipeline.generate}, {term.Get(), &pipeline.term}};
        for (const auto& [ps, target] : stages)
        {
            pso.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
            hr = r5_shader::graphicsPipeline(device, &pso, IID_PPV_ARGS(target->GetAddressOf()));
            if (FAILED(hr))
                return hr;
        }

        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heap.NumDescriptors = static_cast<UINT>(Slots * kImages);
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&pipeline.rtvs));
        if (FAILED(hr))
            return hr;
        pipeline.rtvStride = device->GetDescriptorHandleIncrementSize(heap.Type);
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap.NumDescriptors = static_cast<UINT>(Slots * kSrvs);
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&pipeline.srvs));
        if (FAILED(hr))
            return hr;
        pipeline.srvStride = device->GetDescriptorHandleIncrementSize(heap.Type);
        // The tables' unread second entries hold null views.
        D3D12_SHADER_RESOURCE_VIEW_DESC none{};
        none.Format = kFormat;
        none.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        none.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        none.Texture2D.MipLevels = 1;
        auto handle = pipeline.srvs->GetCPUDescriptorHandleForHeapStart();
        for (std::size_t i = 0; i < Slots * kSrvs; ++i, handle.ptr += pipeline.srvStride)
            device->CreateShaderResourceView(nullptr, &none, handle);
        pipeline_ = std::move(pipeline);
        return S_OK;
    }

private:
    static constexpr std::size_t kMask = 0, kSmoothed = 1, kPass0 = 2, kTerm = 3, kImages = 4;
    // A target's view and the one after it (read by nothing) form its table; then position and scene.
    static constexpr std::size_t kPositionSrv = kPass0 + 2, kSrvs = kPositionSrv + 2;

    struct Pipeline
    {
        Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> mask, blur, generate, term;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvs, srvs;
        UINT rtvStride = 0, srvStride = 0;
    };

    struct Constants
    {
        std::array<float, 4> screenRes, renderRes, eyePosition, eyeDirection, sunDirection;
        std::array<float, 16> viewProjection;
        std::array<float, 4> params, sunColor, sunShaftsIntensity;
        float gradeColor[3];
        float exposureScale, gradeExposure, gradeSaturation;
        std::uint32_t useMainAces;
        float casIntensity;
    };
    static constexpr UINT kConstantDwords = 56;
    static_assert(sizeof(Constants) == kConstantDwords * sizeof(float));

    D3D12_CPU_DESCRIPTOR_HANDLE cpuSrv(std::size_t slot, std::size_t index) const
    {
        auto handle = pipeline_.srvs->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += (slot * kSrvs + index) * pipeline_.srvStride;
        return handle;
    }

    D3D12_GPU_DESCRIPTOR_HANDLE gpuSrv(std::size_t slot, std::size_t index) const
    {
        auto handle = pipeline_.srvs->GetGPUDescriptorHandleForHeapStart();
        handle.ptr += (slot * kSrvs + index) * pipeline_.srvStride;
        return handle;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE rtv(std::size_t slot, std::size_t image) const
    {
        auto handle = pipeline_.rtvs->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += (slot * kImages + image) * pipeline_.rtvStride;
        return handle;
    }

    static D3D12_RESOURCE_BARRIER transition(ID3D12Resource* resource,
        D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
    {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
        return barrier;
    }

    // source (when this pass's own target) is made readable around the draw; all stay in RT between draws.
    void draw(ID3D12GraphicsCommandList* list, std::size_t slot, std::size_t dst, level_post_shafts::Extent extent,
        ID3D12PipelineState* pso, ID3D12Resource* source, D3D12_GPU_DESCRIPTOR_HANDLE srv,
        const Constants& constants) const
    {
        const D3D12_VIEWPORT viewport{0.f, 0.f, static_cast<float>(extent.width), static_cast<float>(extent.height), 0.f, 1.f};
        const D3D12_RECT scissor{0, 0, static_cast<LONG>(extent.width), static_cast<LONG>(extent.height)};
        if (source)
        {
            const auto read = transition(source, D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            list->ResourceBarrier(1, &read);
        }
        const auto target = rtv(slot, dst);
        list->OMSetRenderTargets(1, &target, FALSE, nullptr);
        ID3D12DescriptorHeap* heaps[] = {pipeline_.srvs.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(pipeline_.root.Get());
        list->SetPipelineState(pso);
        list->SetGraphicsRoot32BitConstants(0, kConstantDwords, &constants, 0);
        list->SetGraphicsRootDescriptorTable(1, srv);
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(3, 1, 0, 0);
        if (source)
        {
            const auto back = transition(source, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                D3D12_RESOURCE_STATE_RENDER_TARGET);
            list->ResourceBarrier(1, &back);
        }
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
        constexpr const wchar_t* names[] = {L"manowar mask", L"manowar smoothed", L"manowar pass0", L"manowar term"};
        replacement->SetName(names[image]);
        target = std::move(replacement);
        device->CreateRenderTargetView(target.Get(), nullptr, rtv(slot, image));
        if (image != kTerm)
            device->CreateShaderResourceView(target.Get(), nullptr, cpuSrv(slot, image));
        return S_OK;
    }

    std::array<std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, kImages>, Slots> targets_{};
    Pipeline pipeline_{};
};
}
