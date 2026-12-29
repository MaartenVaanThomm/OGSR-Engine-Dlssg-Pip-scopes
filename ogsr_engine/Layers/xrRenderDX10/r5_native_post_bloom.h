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
#include <span>
#include <utility>

#include "../../Include/level_post_bloom.h"
#include "../../Include/level_post_bloom_shader.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{
template <std::size_t Slots>
class PostBloom
{
    static_assert(Slots > 0);

public:
    static constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
    static constexpr auto kOutputState = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;

    // ss_manowar's map pipeline, made at load so that a preset change in play only picks it.
    static HRESULT prepareManowar(ID3D12Device* device)
    {
        Pipeline pipeline;
        return ensurePipeline(device, pipeline, Stage::mapManowar);
    }

    // The live map pipeline, made while ss_manowar is selected.
    HRESULT ensureManowar(ID3D12Device* device)
    {
        return ensurePipeline(device, mapManowarPipeline_, Stage::mapManowar);
    }

    // Map the post-lens scene once per texel for the bloom-only spiral pair.
    // The scene enters and leaves in RT. The mapped copy stays in PSR.
    HRESULT recordMap(ID3D12Device* device, ID3D12GraphicsCommandList* list, std::size_t slot,
        level_post_bloom::Extent display, const level_post_bloom::ColorGrade& grade,
        float exposureScale, ID3D12Resource* scene, ID3D12Resource* shaftsTerm = nullptr,
        ID3D12Resource* lensBack = nullptr, ID3D12Resource* lensScope1 = nullptr,
        ID3D12Resource* lensScope2 = nullptr, float lensExposure = 0.f,
        ID3D12Resource* compiledDisplay = nullptr, bool manowar = false)
    {
        if (!device || !list || slot >= Slots || !matches(scene, display, kFormat) ||
            !(scene->GetDesc().Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET))
            return E_INVALIDARG;

        auto& pipeline = mapPipeline_;
        HRESULT hr = ensurePipeline(device, pipeline, Stage::map);
        if (FAILED(hr))
            return hr;
        auto rtv = pipeline.rtvHeap->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr += slot * pipeline.rtvStride;
        auto& target = mapTargets_[slot];
        hr = ensureTarget(device, target, display, rtv);
        if (FAILED(hr))
            return hr;

        // The target's RTV stays in the plain map heap; only the draw differs.
        Pipeline* drawPipeline = &pipeline;
        UINT srvCount = 1;
        const bool lensInput = lensBack && lensScope1 && lensScope2;
        if (compiledDisplay && (!lensInput || !matches(compiledDisplay, display, kFormat)))
            return E_INVALIDARG;
        if (shaftsTerm || lensInput)
        {
            // ss_manowar's term holds two images, one above the other.
            manowar = manowar && shaftsTerm;
            if (shaftsTerm && !matches(shaftsTerm, {display.width, display.height * (manowar ? 2u : 1u)}, kFormat))
                return E_INVALIDARG;
            auto& shaftsPipeline = manowar ? mapManowarPipeline_ : mapShaftsPipeline_;
            hr = ensurePipeline(device, shaftsPipeline, manowar ? Stage::mapManowar : Stage::mapShafts);
            if (FAILED(hr))
                return hr;
            drawPipeline = &shaftsPipeline;
            srvCount = 5;
        }
        auto srvCpu = drawPipeline->srvHeap->GetCPUDescriptorHandleForHeapStart();
        srvCpu.ptr += slot * srvCount * drawPipeline->srvStride;
        device->CreateShaderResourceView(scene, nullptr, srvCpu);
        if (srvCount == 5)
        {
            D3D12_SHADER_RESOURCE_VIEW_DESC view{}; // describes the null inputs
            view.Format = kFormat;
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            view.Texture2D.MipLevels = 1;
            // Both candidates for t4 are already in PIXEL_SHADER_RESOURCE.
            for (ID3D12Resource* input : {shaftsTerm, lensBack, lensScope1,
                compiledDisplay ? compiledDisplay : lensScope2})
            {
                srvCpu.ptr += drawPipeline->srvStride;
                device->CreateShaderResourceView(input, &view, srvCpu);
            }
        }
        auto srvGpu = drawPipeline->srvHeap->GetGPUDescriptorHandleForHeapStart();
        srvGpu.ptr += slot * srvCount * drawPipeline->srvStride;

        constexpr auto kRt = D3D12_RESOURCE_STATE_RENDER_TARGET;
        D3D12_RESOURCE_BARRIER barriers[] = {
            transition(scene, kRt, kOutputState),
            transition(target.Get(), kOutputState, kRt),
        };
        list->ResourceBarrier(2, barriers);
        const std::array<float, level_post_bloom::mapConstantCount> constants{
            grade.color[0], grade.color[1], grade.color[2], level_post_bloom::displayCurveExposure(grade),
                grade.saturation, exposureScale,
            lensExposure, std::bit_cast<float>(compiledDisplay ? 2u : lensInput ? 1u : 0u),
        };
        bindPipeline(list, *drawPipeline);
        draw(list, display, constants, srvGpu, rtv);
        for (auto& barrier : barriers)
            std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list->ResourceBarrier(2, barriers);
        return S_OK;
    }

    // The frame slot must be retired before rebinding descriptors or resizing.
    // Blur2 stays in PSR. Emissive and Position enter and leave in RT.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list, std::size_t slot,
        level_post_bloom::Extent display, const level_post_bloom::Settings& settings,
        const level_post_bloom::BuildResponse& response, ID3D12Resource* blur2,
        ID3D12Resource* emissive, ID3D12Resource* position,
        ID3D12Resource* restoredDepth, ID3D12Resource* glassBack)
    {
        const auto half = level_post_bloom::buildExtent(display);
        if (!device || !list || slot >= Slots || !level_post_bloom::valid(settings) ||
            !matches(blur2, half, kFormat) || !matches(position, display, kFormat) ||
            (restoredDepth == nullptr) != (glassBack == nullptr) ||
            (glassBack && (!matches(glassBack, display, kFormat) ||
                !matches(restoredDepth, display, DXGI_FORMAT_R32_TYPELESS))) ||
            !matches(emissive, display, DXGI_FORMAT_R8G8B8A8_UNORM))
            return E_INVALIDARG;

        HRESULT hr = ensurePipeline(device, buildPipeline_, Stage::build);
        if (FAILED(hr))
            return hr;
        auto rtv = buildPipeline_.rtvHeap->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr += slot * buildPipeline_.rtvStride;
        auto& target = buildTargets_[slot];
        hr = ensureTarget(device, target, half, rtv);
        if (FAILED(hr))
            return hr;

        const auto srvBase = slot * kBuildInputCount * buildPipeline_.srvStride;
        auto srvCpu = buildPipeline_.srvHeap->GetCPUDescriptorHandleForHeapStart();
        srvCpu.ptr += srvBase;
        for (auto* input : {blur2, emissive, position})
        {
            device->CreateShaderResourceView(input, nullptr, srvCpu);
            srvCpu.ptr += buildPipeline_.srvStride;
        }
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        srv.Format = DXGI_FORMAT_R32_FLOAT;
        device->CreateShaderResourceView(restoredDepth, &srv, srvCpu);
        srvCpu.ptr += buildPipeline_.srvStride;
        srv.Format = kFormat;
        device->CreateShaderResourceView(glassBack, &srv, srvCpu);
        auto srvGpu = buildPipeline_.srvHeap->GetGPUDescriptorHandleForHeapStart();
        srvGpu.ptr += srvBase;

        constexpr auto kRt = D3D12_RESOURCE_STATE_RENDER_TARGET;
        D3D12_RESOURCE_BARRIER barriers[] = {
            transition(emissive, kRt, kOutputState),
            transition(position, kRt, kOutputState),
            transition(target.Get(), kOutputState, kRt),
            {},
        };
        UINT count = 3;
        if (restoredDepth)
            barriers[count++] = transition(restoredDepth, D3D12_RESOURCE_STATE_DEPTH_WRITE, kOutputState);
        list->ResourceBarrier(count, barriers);

        const auto& grade = settings.grade;
        const std::array<float, level_post_bloom::buildConstantCount> constants{
            settings.threshold, settings.skyIntensity, level_post_bloom::skyEpsilon, response.mapsInBuild() ? 1.f : 0.f,
            grade.color[0], grade.color[1], grade.color[2], level_post_bloom::displayCurveExposure(grade),
            grade.saturation, response.exposureScale,
        };
        bindPipeline(list, buildPipeline_);
        draw(list, half, constants, srvGpu, rtv);

        for (UINT i = 0; i < count; ++i)
            std::swap(barriers[i].Transition.StateBefore, barriers[i].Transition.StateAfter);
        list->ResourceBarrier(count, barriers);
        return S_OK;
    }

    // Called after the current slot's build draw. Its output and every
    // downsample target are in PSR when this returns successfully.
    HRESULT recordDownsample(ID3D12Device* device, ID3D12GraphicsCommandList* list, std::size_t slot,
        const level_post_bloom::DownsamplePasses& passes)
    {
        if (!device || !list || slot >= Slots ||
            !matches(buildOutput(slot), passes.front().sourceExtent, kFormat))
            return E_INVALIDARG;

        auto& pipeline = downsamplePipeline_;
        HRESULT hr = ensurePipeline(device, pipeline, Stage::downsample);
        if (FAILED(hr))
            return hr;
        auto& targets = downsampleTargets_[slot];
        const auto slotBase = slot * targets.size();
        auto rtv = pipeline.rtvHeap->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr += slotBase * pipeline.rtvStride;
        auto srvCpu = pipeline.srvHeap->GetCPUDescriptorHandleForHeapStart();
        srvCpu.ptr += slotBase * pipeline.srvStride;

        auto* input = buildOutput(slot);
        for (std::size_t i = 0; i < targets.size(); ++i)
        {
            hr = ensureTarget(device, targets[i], passes[i].destinationExtent, rtv);
            if (FAILED(hr))
                return hr;
            device->CreateShaderResourceView(input, nullptr, srvCpu);
            input = targets[i].Get();
            rtv.ptr += pipeline.rtvStride;
            srvCpu.ptr += pipeline.srvStride;
        }

        rtv.ptr -= targets.size() * pipeline.rtvStride;
        auto srvGpu = pipeline.srvHeap->GetGPUDescriptorHandleForHeapStart();
        srvGpu.ptr += slotBase * pipeline.srvStride;
        bindPipeline(list, pipeline);
        constexpr auto kRt = D3D12_RESOURCE_STATE_RENDER_TARGET;
        for (std::size_t i = 0; i < targets.size(); ++i)
        {
            const auto toRt = transition(targets[i].Get(), kOutputState, kRt);
            list->ResourceBarrier(1, &toRt);
            draw(list, passes[i].destinationExtent, passes[i].blurSetup, srvGpu, rtv);
            const auto toSample = transition(targets[i].Get(), kRt, kOutputState);
            list->ResourceBarrier(1, &toSample);
            rtv.ptr += pipeline.rtvStride;
            srvGpu.ptr += pipeline.srvStride;
        }
        return S_OK;
    }

    // Called after the slot's downsample draws. Keep every output in PSR
    // and allocate up2 separately from down2 so both remain available.
    HRESULT recordUpsample(ID3D12Device* device, ID3D12GraphicsCommandList* list, std::size_t slot,
        const level_post_bloom::UpsamplePasses& passes)
    {
        if (!device || !list || slot >= Slots)
            return E_INVALIDARG;

        auto& pipeline = upsamplePipeline_;
        HRESULT hr = ensurePipeline(device, pipeline, Stage::upsample);
        if (FAILED(hr))
            return hr;

        auto& targets = upsampleTargets_[slot];
        const auto slotBase = slot * targets.size();
        const auto srvBase = slotBase * kUpsampleInputCount * pipeline.srvStride;
        auto rtv = pipeline.rtvHeap->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr += slotBase * pipeline.rtvStride;
        auto srvCpu = pipeline.srvHeap->GetCPUDescriptorHandleForHeapStart();
        srvCpu.ptr += srvBase;
        for (std::size_t i = 0; i < targets.size(); ++i)
        {
            const auto& pass = passes[i];
            if (pass.downsampleIndex >= kDownsampleCount)
                return E_INVALIDARG;
            auto* downsample = downsampleOutput(slot, pass.downsampleIndex);
            auto* bloom = i == 0 ? downsample : targets[i - 1].Get();
            if (!matches(downsample, pass.downsampleExtent, kFormat) || !matches(bloom, pass.bloomExtent, kFormat))
                return E_INVALIDARG;

            hr = ensureTarget(device, targets[i], pass.destinationExtent, rtv);
            if (FAILED(hr))
                return hr;
            for (auto* input : {bloom, downsample})
            {
                device->CreateShaderResourceView(input, nullptr, srvCpu);
                srvCpu.ptr += pipeline.srvStride;
            }
            rtv.ptr += pipeline.rtvStride;
        }

        rtv.ptr -= targets.size() * pipeline.rtvStride;
        auto srvGpu = pipeline.srvHeap->GetGPUDescriptorHandleForHeapStart();
        srvGpu.ptr += srvBase;
        bindPipeline(list, pipeline);
        constexpr auto kRt = D3D12_RESOURCE_STATE_RENDER_TARGET;
        for (std::size_t i = 0; i < targets.size(); ++i)
        {
            const auto toRt = transition(targets[i].Get(), kOutputState, kRt);
            list->ResourceBarrier(1, &toRt);
            draw(list, passes[i].destinationExtent, passes[i].blurSetup, srvGpu, rtv);
            const auto toSample = transition(targets[i].Get(), kRt, kOutputState);
            list->ResourceBarrier(1, &toSample);
            rtv.ptr += pipeline.rtvStride;
            srvGpu.ptr += kUpsampleInputCount * pipeline.srvStride;
        }
        return S_OK;
    }

    // Keep build and up2 available for readback. The combine stays in PSR
    // for the main presentation grade, which consumes it after DOF.
    HRESULT recordCombine(ID3D12Device* device, ID3D12GraphicsCommandList* list, std::size_t slot,
        level_post_bloom::Extent pyramidExtent, const level_post_bloom::Settings& settings)
    {
        if (!device || !list || slot >= Slots || level_post_bloom::combineSkipReason(settings))
            return E_INVALIDARG;
        auto* up2 = upsampleTargets_[slot].back().Get();
        if (!matches(up2, pyramidExtent, kFormat))
            return E_INVALIDARG;

        auto& pipeline = combinePipeline_;
        HRESULT hr = ensurePipeline(device, pipeline, Stage::combine);
        if (FAILED(hr))
            return hr;
        const auto extent = level_post_bloom::buildExtent(settings.screenRes);
        auto rtv = pipeline.rtvHeap->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr += slot * pipeline.rtvStride;
        auto& target = combineTargets_[slot];
        hr = ensureTarget(device, target, extent, rtv);
        if (FAILED(hr))
            return hr;

        auto srvCpu = pipeline.srvHeap->GetCPUDescriptorHandleForHeapStart();
        srvCpu.ptr += slot * pipeline.srvStride;
        device->CreateShaderResourceView(up2, nullptr, srvCpu);
        auto srvGpu = pipeline.srvHeap->GetGPUDescriptorHandleForHeapStart();
        srvGpu.ptr += slot * pipeline.srvStride;

        const auto black = level_post_bloom::gradeBlack(settings.grade);
        const float constants[]{static_cast<float>(settings.screenRes.width),
            static_cast<float>(settings.screenRes.height), settings.exposure, settings.vibrance,
            black[0], black[1], black[2], 0.f};
        constexpr auto kRt = D3D12_RESOURCE_STATE_RENDER_TARGET;
        const auto toRt = transition(target.Get(), kOutputState, kRt);
        list->ResourceBarrier(1, &toRt);
        bindPipeline(list, pipeline);
        draw(list, extent, constants, srvGpu, rtv);
        const auto toSample = transition(target.Get(), kRt, kOutputState);
        list->ResourceBarrier(1, &toSample);
        return S_OK;
    }

    // Only read the current slot after successfully recording the corresponding pass.
    ID3D12Resource* mapOutput(std::size_t slot) const { return mapTargets_[slot].Get(); }
    ID3D12Resource* buildOutput(std::size_t slot) const { return buildTargets_[slot].Get(); }
    ID3D12Resource* downsampleOutput(std::size_t slot, std::size_t i) const
    {
        return downsampleTargets_[slot][i].Get();
    }

    ID3D12Resource* upsampleOutput(std::size_t slot, std::size_t i) const
    {
        return upsampleTargets_[slot][i].Get();
    }

    ID3D12Resource* combineOutput(std::size_t slot) const { return combineTargets_[slot].Get(); }

    std::size_t resourceCount() const
    {
        std::size_t count = 0;
        for (const auto& target : mapTargets_)
            count += target.Get() != nullptr;
        for (const auto& target : buildTargets_)
            count += target.Get() != nullptr;
        for (const auto& slot : downsampleTargets_)
            for (const auto& target : slot)
                count += target.Get() != nullptr;
        for (const auto& slot : upsampleTargets_)
            for (const auto& target : slot)
                count += target.Get() != nullptr;
        for (const auto& target : combineTargets_)
            count += target.Get() != nullptr;
        return count;
    }

    // Retire all slots before resetting.
    void reset()
    {
        mapTargets_ = {};
        buildTargets_ = {};
        downsampleTargets_ = {};
        upsampleTargets_ = {};
        combineTargets_ = {};
        mapPipeline_ = {};
        mapShaftsPipeline_ = {};
        mapManowarPipeline_ = {};
        buildPipeline_ = {};
        downsamplePipeline_ = {};
        upsamplePipeline_ = {};
        combinePipeline_ = {};
    }

private:
    enum class Stage { map, mapShafts, build, downsample, upsample, combine, mapManowar };

    static constexpr UINT kBuildInputCount = 5;
    static constexpr UINT kUpsampleInputCount = 2;
    static constexpr UINT kUpsampleCount = static_cast<UINT>(level_post_bloom::upsampleDivisors.size());
    static constexpr UINT kDownsampleCount = static_cast<UINT>(level_post_bloom::downsampleDivisors.size());
    using Texture = Microsoft::WRL::ComPtr<ID3D12Resource>;

    struct Pipeline
    {
        Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> pso;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvHeap;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap;
        UINT srvStride = 0;
        UINT rtvStride = 0;
    };

    static void bindPipeline(ID3D12GraphicsCommandList* list, const Pipeline& pipeline)
    {
        ID3D12DescriptorHeap* heaps[]{pipeline.srvHeap.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(pipeline.root.Get());
        list->SetPipelineState(pipeline.pso.Get());
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    }

    static void draw(ID3D12GraphicsCommandList* list, level_post_bloom::Extent extent,
        std::span<const float> constants, D3D12_GPU_DESCRIPTOR_HANDLE srv, D3D12_CPU_DESCRIPTOR_HANDLE rtv)
    {
        const D3D12_VIEWPORT viewport{0.f, 0.f, static_cast<float>(extent.width),
            static_cast<float>(extent.height), 0.f, 1.f};
        const D3D12_RECT scissor{0, 0, static_cast<LONG>(extent.width), static_cast<LONG>(extent.height)};
        list->SetGraphicsRoot32BitConstants(0, static_cast<UINT>(constants.size()), constants.data(), 0);
        list->SetGraphicsRootDescriptorTable(1, srv);
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        list->DrawInstanced(3, 1, 0, 0);
    }

    static bool matches(ID3D12Resource* texture, level_post_bloom::Extent extent, DXGI_FORMAT format)
    {
        if (!texture)
            return false;
        const auto desc = texture->GetDesc();
        return desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && desc.Format == format &&
            desc.Width == extent.width && desc.Height == extent.height &&
            desc.DepthOrArraySize == 1 && desc.MipLevels == 1 && desc.SampleDesc.Count == 1 &&
            !(desc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE);
    }

    static D3D12_RESOURCE_BARRIER transition(ID3D12Resource* texture,
        D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
    {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {texture, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
        return barrier;
    }

    static HRESULT ensureTarget(ID3D12Device* device, Texture& current,
        level_post_bloom::Extent extent, D3D12_CPU_DESCRIPTOR_HANDLE rtv)
    {
        if (matches(current.Get(), extent, kFormat))
            return S_OK;

        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask = 1;
        heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = extent.width;
        desc.Height = extent.height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = kFormat;
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        Texture target;
        const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
            &desc, kOutputState, nullptr, IID_PPV_ARGS(&target));
        if (FAILED(hr))
            return hr;
        device->CreateRenderTargetView(target.Get(), nullptr, rtv);
        current = std::move(target);
        return S_OK;
    }

    static HRESULT ensurePipeline(ID3D12Device* device, Pipeline& current, Stage stage)
    {
        if (current.pso)
            return S_OK;

        Microsoft::WRL::ComPtr<ID3DBlob> vs, ps, root;
        constexpr auto& shader = level_post_bloom_shader::source;
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        HRESULT hr = r5_shader::compile(shader, sizeof(shader) - 1, "level_post_bloom_shader.h",
            nullptr, nullptr, "VSMain", "vs_5_0", flags, 0, &vs, nullptr);
        if (FAILED(hr))
            return hr;
        const auto compilePixel = [&](const auto& source) {
            return r5_shader::compile(source, sizeof(source) - 1, "level_post_bloom_shader.h",
                nullptr, nullptr, "PSMain", "ps_5_0", flags, 0, &ps, nullptr);
        };
        switch (stage)
        {
        case Stage::map: hr = compilePixel(level_post_bloom_shader::map); break;
        case Stage::mapShafts:
        {
            const D3D_SHADER_MACRO defines[]{{"R5_SHAFTS_TERM", "1"}, {nullptr, nullptr}};
            hr = r5_shader::compile(level_post_bloom_shader::map, sizeof(level_post_bloom_shader::map) - 1,
                "level_post_bloom_shader.h", defines, nullptr, "PSMain", "ps_5_0", flags, 0, &ps, nullptr);
            break;
        }
        case Stage::mapManowar:
        {
            const D3D_SHADER_MACRO defines[]{{"R5_SHAFTS_TERM", "1"}, {"R5_SHAFTS_MANOWAR", "1"}, {nullptr, nullptr}};
            hr = r5_shader::compile(level_post_bloom_shader::map, sizeof(level_post_bloom_shader::map) - 1,
                "level_post_bloom_shader.h", defines, nullptr, "PSMain", "ps_5_0", flags, 0, &ps, nullptr);
            break;
        }
        case Stage::build: hr = compilePixel(shader); break;
        case Stage::downsample: hr = compilePixel(level_post_bloom_shader::downsample); break;
        case Stage::upsample: hr = compilePixel(level_post_bloom_shader::upsample); break;
        case Stage::combine: hr = compilePixel(level_post_bloom_shader::combine); break;
        }
        if (FAILED(hr))
            return hr;

        D3D12_DESCRIPTOR_RANGE range{};
        range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        const bool build = stage == Stage::build;
        UINT drawCount = 1;
        range.NumDescriptors = 1;
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        auto& constantCount = params[0].Constants.Num32BitValues;
        switch (stage)
        {
        case Stage::map:
            constantCount = static_cast<UINT>(level_post_bloom::mapConstantCount);
            break;
        case Stage::mapShafts:
        case Stage::mapManowar:
            range.NumDescriptors = 5;
            constantCount = static_cast<UINT>(level_post_bloom::mapConstantCount);
            break;
        case Stage::build:
            range.NumDescriptors = kBuildInputCount;
            constantCount = static_cast<UINT>(level_post_bloom::buildConstantCount);
            break;
        case Stage::downsample:
            drawCount = kDownsampleCount;
            constantCount = 4;
            break;
        case Stage::upsample:
            drawCount = kUpsampleCount;
            range.NumDescriptors = kUpsampleInputCount;
            constantCount = 4;
            break;
        case Stage::combine:
            constantCount = 8;
            break;
        }
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable = {1, &range};
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_STATIC_SAMPLER_DESC linear{};
        linear.Filter = build ? D3D12_FILTER_MIN_MAG_MIP_LINEAR : D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        linear.AddressU = linear.AddressV = linear.AddressW =
            build ? D3D12_TEXTURE_ADDRESS_MODE_WRAP : D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        linear.MaxAnisotropy = 1;
        linear.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        linear.MaxLOD = D3D12_FLOAT32_MAX;
        linear.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        auto point = linear;
        point.ShaderRegister = 1;
        point.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
        point.AddressU = point.AddressV = point.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        const D3D12_STATIC_SAMPLER_DESC samplers[]{linear, point};

        D3D12_ROOT_SIGNATURE_DESC rootDesc{};
        rootDesc.NumParameters = 2;
        rootDesc.pParameters = params;
        const bool mapStage = stage == Stage::map || stage == Stage::mapShafts || stage == Stage::mapManowar;
        rootDesc.NumStaticSamplers = mapStage ? 0 : build ? 2 : 1;
        rootDesc.pStaticSamplers = mapStage ? nullptr : samplers;
        hr = D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &root, nullptr);
        if (FAILED(hr))
            return hr;

        Pipeline pipeline;
        hr = device->CreateRootSignature(0, root->GetBufferPointer(), root->GetBufferSize(),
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
        heap.NumDescriptors = static_cast<UINT>(Slots * drawCount * range.NumDescriptors);
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&pipeline.srvHeap));
        if (FAILED(hr))
            return hr;
        pipeline.srvStride = device->GetDescriptorHandleIncrementSize(heap.Type);

        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heap.NumDescriptors = static_cast<UINT>(Slots * drawCount);
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&pipeline.rtvHeap));
        if (FAILED(hr))
            return hr;
        pipeline.rtvStride = device->GetDescriptorHandleIncrementSize(heap.Type);
        current = std::move(pipeline);
        return S_OK;
    }

    std::array<Texture, Slots> mapTargets_{};
    std::array<Texture, Slots> buildTargets_{};
    std::array<std::array<Texture, kDownsampleCount>, Slots> downsampleTargets_{};
    std::array<std::array<Texture, kUpsampleCount>, Slots> upsampleTargets_{};
    std::array<Texture, Slots> combineTargets_{};
    Pipeline mapPipeline_;
    Pipeline mapShaftsPipeline_;
    Pipeline mapManowarPipeline_; // ss_manowar's bloom map
    Pipeline buildPipeline_;
    Pipeline downsamplePipeline_;
    Pipeline upsamplePipeline_;
    Pipeline combinePipeline_;
};
} // namespace r5::native
