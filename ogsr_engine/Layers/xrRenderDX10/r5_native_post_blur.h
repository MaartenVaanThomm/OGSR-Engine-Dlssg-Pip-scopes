#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <array>
#include <climits>
#include <cstddef>
#include <span>
#include <utility>

#include "../../Include/level_post_blur.h"
#include "../../Include/level_post_blur_shader.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{
template <std::size_t Slots>
class PostBlurPass
{
public:
    static constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
    static constexpr auto kOutputState = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;

    struct Output
    {
        ID3D12Resource* resource = nullptr;
        level_post_blur::Extent extent{};
        D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
    };

    PostBlurPass() = default;
    PostBlurPass(const PostBlurPass&) = delete;
    PostBlurPass& operator=(const PostBlurPass&) = delete;

    // Call once for the main view after retiring slotIndex. The caller owns
    // mainColor through the slot fence. Enter and leave in RENDER_TARGET;
    // the next pass binds its own render targets, viewport, root and heaps.
    // S_FALSE skips a PiP view or a display too small for the complete chain.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        std::size_t slotIndex, ID3D12Resource* mainColor, level_post_blur::Extent display,
        bool renderingPip = false)
    {
        using namespace level_post_blur;
        if (slotIndex >= Slots)
            return E_INVALIDARG;
        if (renderingPip)
            return S_FALSE;

        Slot& slot = slots_[slotIndex];
        slot.ready = false;
        const auto passes = makePasses(display, renderingPip);
        if (!passes)
            return S_FALSE;
        if (!device || !list || !mainColor)
            return E_INVALIDARG;

        const auto mainDesc = mainColor->GetDesc();
        if (mainDesc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
            mainDesc.Format != kFormat || mainDesc.SampleDesc.Count != 1 ||
            mainDesc.DepthOrArraySize != 1 || mainDesc.MipLevels != 1 ||
            mainDesc.Width != display.width || mainDesc.Height != display.height ||
            !(mainDesc.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) ||
            (mainDesc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
            return E_INVALIDARG;
        for (const auto& target : slot.targets)
            if (target.Get() == mainColor)
                return E_INVALIDARG;

        HRESULT hr = ensurePipeline(device);
        if (FAILED(hr))
            return hr;
        const auto srvBase = slotIndex * kSrvsPerSlot;
        const auto rtvBase = slotIndex * kRtvsPerSlot;
        hr = ensureTargets(device, slot, display, *passes, srvBase, rtvBase);
        if (FAILED(hr))
            return hr;
        device->CreateShaderResourceView(mainColor, nullptr, srvCpu(srvBase));
        recordDraws(list, mainColor, D3D12_RESOURCE_STATE_RENDER_TARGET,
            slot, *passes, srvBase, rtvBase, OutputConversion::linear);
        return S_OK;
    }

    // The mapped source enters and leaves in PSR. Reserve independent
    // descriptors and targets for the first two spiral draws.
    HRESULT recordBloomBlur2(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        std::size_t slotIndex, ID3D12Resource* mappedScene, level_post_blur::Extent display)
    {
        using namespace level_post_blur;
        if (slotIndex >= Slots || !device || !list || !mappedScene)
            return E_INVALIDARG;
        auto& slot = bloomSlots_[slotIndex];
        slot.ready = false;
        const auto passes = makePasses(display, false);
        if (!passes)
            return E_INVALIDARG;
        HRESULT hr = ensurePipeline(device);
        if (FAILED(hr))
            return hr;

        const auto srvBase = slotIndex * kSrvsPerSlot + kLiveSrvCount + kTraceDrawCount + 1;
        const auto rtvBase = slotIndex * kRtvsPerSlot + kPassCount + kTraceDrawCount + 1;
        const auto pair = std::span<const Pass>{*passes}.first(kBloomDrawCount);
        hr = ensureTargets(device, slot, display, pair, srvBase, rtvBase);
        if (FAILED(hr))
            return hr;
        device->CreateShaderResourceView(mappedScene, nullptr, srvCpu(srvBase));
        recordDraws(list, mappedScene, kOutputState, slot, pair, srvBase, rtvBase, OutputConversion::unorm8);
        return S_OK;
    }

    // Repeat the first two draws with the same pipeline and an isolated source.
    // Diagnostic targets and descriptors are disjoint from the live chain.
    HRESULT recordTrace(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        std::size_t slotIndex, float red, bool clampFirst)
    {
        using namespace level_post_blur;
        if (slotIndex >= Slots || !device || !list)
            return E_INVALIDARG;
        auto& trace = traces_[slotIndex];
        trace.blur.ready = false;
        HRESULT hr = ensurePipeline(device);
        if (FAILED(hr))
            return hr;

        const auto srvBase = slotIndex * kSrvsPerSlot + kLiveSrvCount;
        const auto rtvBase = slotIndex * kRtvsPerSlot + kPassCount;
        const auto sourceRtv = rtvCpu(rtvBase + kTraceDrawCount);
        if (!trace.source)
        {
            constexpr float clear[4]{};
            hr = createTarget(device, traceExtent, D3D12_RESOURCE_STATE_RENDER_TARGET, trace.source, clear);
            if (FAILED(hr))
                return hr;
            device->CreateRenderTargetView(trace.source.Get(), nullptr, sourceRtv);
            device->CreateShaderResourceView(trace.source.Get(), nullptr, srvCpu(srvBase));
        }

        constexpr auto passes = makePasses(traceExtent, false).value();
        const auto pair = std::span<const Pass>{passes}.first(kTraceDrawCount);
        hr = ensureTargets(device, trace.blur, traceExtent, pair, srvBase, rtvBase);
        if (FAILED(hr))
            return hr;

        // Each texture is cleared only to its optimized clear value (debug
        // warning 820), so the impulse is a cleared texel copied into the source.
        // CPU RTVs are consumed at record time: one descriptor serves both.
        constexpr float black[4]{};
        const float highlight[4]{red, 0.f, 0.f, 0.f};
        if (!trace.impulse)
        {
            hr = createTarget(device, {1, 1}, D3D12_RESOURCE_STATE_RENDER_TARGET, trace.impulse, highlight);
            if (FAILED(hr))
                return hr;
        }
        device->CreateRenderTargetView(trace.impulse.Get(), nullptr, sourceRtv);
        list->ClearRenderTargetView(sourceRtv, highlight, 0, nullptr);
        device->CreateRenderTargetView(trace.source.Get(), nullptr, sourceRtv);
        list->ClearRenderTargetView(sourceRtv, black, 0, nullptr);
        transition(list, trace.impulse.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        transition(list, trace.source.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION from{}, to{};
        from.pResource = trace.impulse.Get();
        from.Type = to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        to.pResource = trace.source.Get();
        list->CopyTextureRegion(&to, traceX, traceY, 0, &from, nullptr);
        transition(list, trace.impulse.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        transition(list, trace.source.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_RENDER_TARGET);
        recordDraws(list, trace.source.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
            trace.blur, pair, srvBase, rtvBase, clampFirst ? OutputConversion::clamp : OutputConversion::linear);
        return S_OK;
    }

    // Outputs are available through slot reuse; restore state after any copy.
    Output output(std::size_t slotIndex, level_post_blur::Image image) const
    {
        if (slotIndex >= Slots)
            return {};
        return outputOf(slots_[slotIndex], image);
    }

    Output traceOutput(std::size_t slotIndex, level_post_blur::Image image) const
    {
        if (slotIndex >= Slots || !traces_[slotIndex].blur.ready)
            return {};
        const auto& trace = traces_[slotIndex];
        if (image == level_post_blur::Image::postLensMain)
            return {trace.source.Get(), level_post_blur::traceExtent, D3D12_RESOURCE_STATE_RENDER_TARGET};
        return outputOf(trace.blur, image);
    }

    Output bloomBlur2(std::size_t slotIndex) const
    {
        if (slotIndex >= Slots)
            return {};
        return outputOf(bloomSlots_[slotIndex], level_post_blur::Image::blur2);
    }

    std::size_t resourceCount() const
    {
        std::size_t count = 0;
        for (std::size_t i = 0; i < Slots; ++i)
        {
            for (const auto& target : slots_[i].targets)
                count += target.Get() != nullptr;
            for (const auto& target : bloomSlots_[i].targets)
                count += target.Get() != nullptr;
            for (const auto& target : traces_[i].blur.targets)
                count += target.Get() != nullptr;
            count += traces_[i].source.Get() != nullptr;
            count += traces_[i].impulse.Get() != nullptr;
        }
        return count;
    }

    // Retire all slots before reset, destruction or changing devices.
    void reset()
    {
        slots_ = {};
        bloomSlots_ = {};
        traces_ = {};
        pipeline_ = {};
        device_ = nullptr;
    }

private:
    using Texture = Microsoft::WRL::ComPtr<ID3D12Resource>;
    static constexpr auto kPassCount = level_post_blur::Passes{}.size();
    static constexpr std::size_t kTraceDrawCount = 2;
    static constexpr std::size_t kBloomDrawCount = 2;
    static constexpr auto kLiveSrvCount = kPassCount + 1;
    static constexpr auto kSrvsPerSlot = kLiveSrvCount + (kTraceDrawCount + 1) + (kBloomDrawCount + 1);
    static constexpr auto kRtvsPerSlot = kPassCount + (kTraceDrawCount + 1) + kBloomDrawCount;
    static_assert(Slots > 0);

    enum class OutputConversion : UINT { linear = 0, clamp = 1, unorm8 = 2 };

    struct Slot
    {
        std::array<Texture, kPassCount> targets;
        level_post_blur::Extent display{};
        bool ready = false;
    };

    struct TraceSlot
    {
        Slot blur;
        Texture source;
        Texture impulse;
    };

    static Output outputOf(const Slot& slot, level_post_blur::Image image)
    {
        const auto index = imageIndex(image);
        if (!slot.ready || index == 0 || index > kPassCount || !slot.targets[index - 1])
            return {};
        auto* resource = slot.targets[index - 1].Get();
        const auto desc = resource->GetDesc();
        return {resource, {static_cast<UINT>(desc.Width), desc.Height}, kOutputState};
    }

    void recordDraws(ID3D12GraphicsCommandList* list, ID3D12Resource* source, D3D12_RESOURCE_STATES sourceState,
        Slot& slot, std::span<const level_post_blur::Pass> passes,
        std::size_t srvBase, std::size_t rtvBase, OutputConversion conversion)
    {
        using namespace level_post_blur;
        const auto display = slot.display;
        const float width = static_cast<float>(display.width);
        const float height = static_cast<float>(display.height);
        const float screenRes[] = {width, height, 1.f / width, 1.f / height};
        ID3D12DescriptorHeap* heaps[] = {pipeline_.srvHeap.Get()};
        if (sourceState != kOutputState)
            transition(list, source, sourceState, kOutputState);
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(pipeline_.root.Get());
        list->SetPipelineState(pipeline_.pso.Get());
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->SetGraphicsRoot32BitConstants(0, 4, screenRes, 0);

        for (const Pass& pass : passes)
        {
            const auto targetIndex = imageIndex(pass.destination) - 1;
            auto* target = slot.targets[targetIndex].Get();
            const auto extent = pass.destinationExtent;
            const D3D12_VIEWPORT viewport{0.f, 0.f, static_cast<float>(extent.width),
                static_cast<float>(extent.height), 0.f, 1.f};
            const D3D12_RECT scissor{0, 0, static_cast<LONG>(extent.width), static_cast<LONG>(extent.height)};
            const auto rtv = rtvCpu(rtvBase + targetIndex);
            auto srv = pipeline_.srvHeap->GetGPUDescriptorHandleForHeapStart();
            srv.ptr += (srvBase + imageIndex(pass.source)) * pipeline_.srvStride;

            transition(list, target, kOutputState, D3D12_RESOURCE_STATE_RENDER_TARGET);
            list->RSSetViewports(1, &viewport);
            list->RSSetScissorRects(1, &scissor);
            list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
            list->SetGraphicsRoot32BitConstants(0, 4, pass.r4Params.data(), 4);
            const auto drawConversion = conversion == OutputConversion::clamp && targetIndex != 0
                ? OutputConversion::linear : conversion;
            list->SetGraphicsRoot32BitConstant(0, static_cast<UINT>(drawConversion), 8);
            list->SetGraphicsRootDescriptorTable(1, srv);
            list->DrawInstanced(3, 1, 0, 0);
            transition(list, target, D3D12_RESOURCE_STATE_RENDER_TARGET, kOutputState);
        }

        if (sourceState != kOutputState)
            transition(list, source, kOutputState, sourceState);
        slot.ready = true;
    }

    struct Pipeline
    {
        Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> pso;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvHeap;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap;
        UINT srvStride = 0;
        UINT rtvStride = 0;
    };

    static constexpr std::size_t imageIndex(level_post_blur::Image image)
    {
        return static_cast<std::size_t>(image);
    }

    D3D12_CPU_DESCRIPTOR_HANDLE srvCpu(std::size_t index) const
    {
        auto handle = pipeline_.srvHeap->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += index * pipeline_.srvStride;
        return handle;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE rtvCpu(std::size_t index) const
    {
        auto handle = pipeline_.rtvHeap->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += index * pipeline_.rtvStride;
        return handle;
    }

    static void transition(ID3D12GraphicsCommandList* list, ID3D12Resource* resource,
        D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
    {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
        list->ResourceBarrier(1, &barrier);
    }

    static HRESULT createTarget(ID3D12Device* device, level_post_blur::Extent extent,
        D3D12_RESOURCE_STATES state, Texture& target, const float* clear = nullptr)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask = 1;
        heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = kFormat;
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

        desc.Width = extent.width;
        desc.Height = extent.height;
        D3D12_CLEAR_VALUE value{};
        value.Format = kFormat;
        if (clear)
            std::copy_n(clear, 4, value.Color);
        return device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
            &desc, state, clear ? &value : nullptr, IID_PPV_ARGS(&target));
    }

    HRESULT ensureTargets(ID3D12Device* device, Slot& slot, level_post_blur::Extent display,
        std::span<const level_post_blur::Pass> passes, std::size_t srvBase, std::size_t rtvBase)
    {
        if (slot.display.width == display.width && slot.display.height == display.height)
            return S_OK;

        std::array<Texture, kPassCount> targets;
        for (const auto& pass : passes)
        {
            auto& target = targets[imageIndex(pass.destination) - 1];
            const HRESULT hr = createTarget(device, pass.destinationExtent, kOutputState, target);
            if (FAILED(hr))
                return hr;
        }
        for (std::size_t i = 0; i < passes.size(); ++i)
        {
            device->CreateShaderResourceView(targets[i].Get(), nullptr, srvCpu(srvBase + i + 1));
            device->CreateRenderTargetView(targets[i].Get(), nullptr, rtvCpu(rtvBase + i));
        }
        slot.targets = std::move(targets);
        slot.display = display;
        return S_OK;
    }

    HRESULT ensurePipeline(ID3D12Device* device)
    {
        if (device_)
            return device_ == device ? S_OK : R5_UNEXPECTED;

        using Microsoft::WRL::ComPtr;
        Pipeline pipeline;
        ComPtr<ID3DBlob> vs, ps, rootBlob;
        constexpr auto& shader = level_post_blur_shader::source;
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        HRESULT hr = r5_shader::compile(shader, sizeof(shader) - 1, "level_post_blur_shader.h",
            nullptr, nullptr, "VSMain", "vs_5_0", flags, 0, &vs, nullptr);
        if (FAILED(hr))
            return hr;
        hr = r5_shader::compile(shader, sizeof(shader) - 1, "level_post_blur_shader.h",
            nullptr, nullptr, "PSMain", "ps_5_0", flags, 0, &ps, nullptr);
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_RANGE range{};
        range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        range.NumDescriptors = 1;
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.Num32BitValues = 9;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable = {1, &range};
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.MaxAnisotropy = 1;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_ROOT_SIGNATURE_DESC rootDesc{};
        rootDesc.NumParameters = 2;
        rootDesc.pParameters = params;
        rootDesc.NumStaticSamplers = 1;
        rootDesc.pStaticSamplers = &sampler;
        hr = D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &rootBlob, nullptr);
        if (FAILED(hr))
            return hr;
        hr = device->CreateRootSignature(0, rootBlob->GetBufferPointer(), rootBlob->GetBufferSize(),
            IID_PPV_ARGS(&pipeline.root));
        if (FAILED(hr))
            return hr;

        D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
        psoDesc.pRootSignature = pipeline.root.Get();
        psoDesc.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        psoDesc.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        auto& blend = psoDesc.BlendState.RenderTarget[0];
        blend.SrcBlend = blend.SrcBlendAlpha = D3D12_BLEND_ONE;
        blend.DestBlend = blend.DestBlendAlpha = D3D12_BLEND_ZERO;
        blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        blend.LogicOp = D3D12_LOGIC_OP_NOOP;
        blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        psoDesc.SampleMask = UINT_MAX;
        psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        psoDesc.RasterizerState.DepthClipEnable = TRUE;
        psoDesc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        psoDesc.NumRenderTargets = 1;
        psoDesc.RTVFormats[0] = kFormat;
        psoDesc.SampleDesc.Count = 1;
        hr = r5_shader::graphicsPipeline(device, &psoDesc, IID_PPV_ARGS(&pipeline.pso));
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap.NumDescriptors = static_cast<UINT>(Slots * kSrvsPerSlot);
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&pipeline.srvHeap));
        if (FAILED(hr))
            return hr;
        pipeline.srvStride = device->GetDescriptorHandleIncrementSize(heap.Type);

        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heap.NumDescriptors = static_cast<UINT>(Slots * kRtvsPerSlot);
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&pipeline.rtvHeap));
        if (FAILED(hr))
            return hr;
        pipeline.rtvStride = device->GetDescriptorHandleIncrementSize(heap.Type);
        pipeline_ = std::move(pipeline);
        device_ = device;
        return S_OK;
    }

    std::array<Slot, Slots> slots_{};
    std::array<Slot, Slots> bloomSlots_{};
    std::array<TraceSlot, Slots> traces_{};
    Pipeline pipeline_;
    ID3D12Device* device_ = nullptr;
};
} // namespace r5::native
