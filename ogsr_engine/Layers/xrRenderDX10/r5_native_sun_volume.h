#pragma once

// R4's volumetric sun (accum_direct_volumetric). DeferredPass calls SunVolumePass::record while the far
// cascade is readable; the result (R4 generic2) sits in one target per view, and the volumetric combine adds
// it to the image with the lamp cones.
//
// Author: Claude Sonnet 5.6 (W1).

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "../../Include/level_post_shafts.h"
#include "../../Include/level_receiver.h"
#include "../../Include/level_sun_volume_shader.h"
#include "../../Include/r5_shader.h"
#include "r5_native_arena.h"
#include "r5_native_fail.h"

namespace r5::native
{
// The volumetric sun of one view, in RENDER_TARGET between passes. Owned per frame slot and view;
// begin() and reset() only when that slot has retired.
class SunVolumeTarget
{
public:
    static constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

    // Every frame while the option is selected, so the target exists before the sun first needs it.
    HRESULT begin(ID3D12Device* device, UINT width, UINT height)
    {
        drawn_ = false;
        if (!device || !width || !height)
            return E_INVALIDARG;
        if (texture_ && width_ == width && height_ == height)
            return S_OK;
        reset();
        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heapDesc.NumDescriptors = 1;
        HRESULT hr = device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&heap_));
        if (FAILED(hr))
            return hr;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = kFormat;
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_CLEAR_VALUE clear{};
        clear.Format = kFormat;
        hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_RENDER_TARGET, &clear, IID_PPV_ARGS(&texture_));
        if (FAILED(hr))
        {
            reset();
            return hr;
        }
        device->CreateRenderTargetView(texture_.Get(), nullptr, rtv());
        width_ = width;
        height_ = height;
        return S_OK;
    }

    void reset() noexcept
    {
        texture_.Reset();
        heap_.Reset();
        width_ = height_ = 0;
        drawn_ = false;
    }

    ID3D12Resource* texture() const noexcept { return texture_.Get(); }
    D3D12_CPU_DESCRIPTOR_HANDLE rtv() const { return heap_->GetCPUDescriptorHandleForHeapStart(); }
    // The texture holds this frame's sun only when this is set.
    bool drawn() const noexcept { return drawn_; }
    unsigned count() const noexcept { return texture_ ? 1u : 0u; }

private:
    friend class SunVolumePass;
    Microsoft::WRL::ComPtr<ID3D12Resource> texture_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
    UINT width_ = 0, height_ = 0;
    bool drawn_ = false;
};

class SunVolumePass
{
public:
    static constexpr UINT kQualities = 3; // r_sun_shafts 1..3

    // position and farShadow are single SRVs in the bound heap, readable by the pixel shader. Keeps viewport,
    // scissor, topology and heap; changes root signature, pipeline and target. Draws nothing when the inputs
    // say the sun makes no rays this frame.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list, FrameArena& arena,
        SunVolumeTarget& target, const level_post_shafts::VolumetricInputs& inputs,
        const level_receiver::Stream& receiver, const float (&projection)[16],
        D3D12_GPU_DESCRIPTOR_HANDLE position, D3D12_GPU_DESCRIPTOR_HANDLE farShadow)
    {
        if (!inputs.draw || !receiver.active)
            return S_OK;
        if (!device || !list || !target.texture() || inputs.quality < 1 || !position.ptr || !farShadow.ptr)
            return E_INVALIDARG;
        Constants constants{};
        if (!level_post_shafts::volumeCorners(receiver.volume[1], constants.corners))
            return E_INVALIDARG;
        HRESULT hr = ensure(device);
        if (FAILED(hr))
            return hr;
        std::memcpy(constants.projection, projection, sizeof(constants.projection));
        std::memcpy(constants.shadow, receiver.shadow[2], sizeof(constants.shadow));
        for (std::size_t i = 0; i < 3; ++i)
        {
            constants.sunDirection[i] = inputs.sunDirection[i];
            constants.sunColor[i] = inputs.sunColor[i];
        }
        const float scale = 1.f / (inputs.fogFar - inputs.fogNear);
        constants.params[0] = inputs.intensity;
        constants.params[1] = -inputs.fogNear * scale;
        constants.params[2] = scale;
        constants.size[0] = static_cast<float>(target.width_);
        constants.size[1] = static_cast<float>(target.height_);
        UploadSlice slice{};
        hr = arena.upload(sizeof(Constants), D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT, slice);
        if (FAILED(hr))
            return hr;
        std::memcpy(slice.cpu, &constants, sizeof(constants));

        const D3D12_CPU_DESCRIPTOR_HANDLE rtv = target.rtv();
        const float black[4]{};
        list->ClearRenderTargetView(rtv, black, 0, nullptr);
        list->SetGraphicsRootSignature(root_.Get());
        list->SetPipelineState(pso_[(inputs.quality < kQualities ? inputs.quality : kQualities) - 1].Get());
        list->SetGraphicsRootConstantBufferView(0, slice.gpu);
        list->SetGraphicsRootDescriptorTable(1, position);
        list->SetGraphicsRootDescriptorTable(2, farShadow);
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        list->DrawInstanced(36, 1, 0, 0);
        target.drawn_ = true;
        return S_OK;
    }

    // Builds all three qualities at once, so r_sun_shafts changes in play without a compile.
    HRESULT ensure(ID3D12Device* device)
    {
        if (!device)
            return E_INVALIDARG;
        if (root_)
            return device_ == device ? S_OK : R5_UNEXPECTED;
        constexpr auto& shader = level_sun_volume_shader::source;
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        Microsoft::WRL::ComPtr<ID3DBlob> vs, signature;
        constexpr const char* samples[kQualities] = {"15", "25", "30"};
        Microsoft::WRL::ComPtr<ID3DBlob> ps[kQualities];
        HRESULT hr = S_OK;
        for (UINT i = 0; i < kQualities; ++i)
        {
            const D3D_SHADER_MACRO macros[] = {{"RAY_SAMPLES", samples[i]}, {nullptr, nullptr}};
            if (i == 0)
                hr = r5_shader::compile(shader, sizeof(shader) - 1, "level_sun_volume_shader.h", macros, nullptr,
                    "VSMain", "vs_5_0", flags, 0, &vs, nullptr);
            if (SUCCEEDED(hr))
                hr = r5_shader::compile(shader, sizeof(shader) - 1, "level_sun_volume_shader.h", macros, nullptr,
                    "PSMain", "ps_5_0", flags, 0, &ps[i], nullptr);
            if (FAILED(hr))
                return hr;
        }

        D3D12_DESCRIPTOR_RANGE ranges[2]{};
        D3D12_ROOT_PARAMETER params[3]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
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
        sampler.Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.MaxAnisotropy = 1;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        const D3D12_ROOT_SIGNATURE_DESC rootDesc{3, params, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        hr = D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, nullptr);
        if (FAILED(hr))
            return hr;
        Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
        hr = device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(),
            IID_PPV_ARGS(&root));
        if (FAILED(hr))
            return hr;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root.Get();
        desc.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK; // R4 CULL_CCW
        desc.RasterizerState.DepthClipEnable = TRUE;
        auto& blend = desc.BlendState.RenderTarget[0];
        blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = SunVolumeTarget::kFormat;
        desc.SampleDesc.Count = 1;
        for (UINT i = 0; i < kQualities; ++i)
        {
            desc.PS = {ps[i]->GetBufferPointer(), ps[i]->GetBufferSize()};
            hr = r5_shader::graphicsPipeline(device, &desc, IID_PPV_ARGS(&pso_[i]));
            if (FAILED(hr))
            {
                reset();
                return hr;
            }
        }
        root_ = std::move(root);
        device_ = device;
        return S_OK;
    }

    void reset() noexcept
    {
        for (auto& pso : pso_)
            pso.Reset();
        root_.Reset();
        device_ = nullptr;
    }

private:
    struct Constants
    {
        float corners[8][4];
        float projection[16];
        float shadow[16];
        float sunDirection[4];
        float sunColor[4];
        float params[4];
        float size[4];
    };

    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_[kQualities];
    ID3D12Device* device_ = nullptr;
};
} // namespace r5::native
