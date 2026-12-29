#pragma once

// r5_native_wind_motion.h: draws the grass batches and moving trees of the main
// view into the native velocity target again, as R4 does in its G-buffer pass.
// Depth test EQUAL and no depth writes: only the pixels those draws won change.
//
// Author: Claude Opus 5.6 (Claude Code)

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "../../Include/level_view.h"
#include "../../Include/level_wind_motion_shader.h"
#include "r5_native_arena.h"
#include "r5_native_cull.h"
#include "r5_native_fail.h"
#include "r5_native_meadow.h"
#include "r5_native_textures.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

class WindMotion
{
public:
    // One moving tree draw as the G-buffer pass issued it. Its buffers live in
    // the frame arena and the level, so it is valid for that frame only.
    struct Tree
    {
        D3D12_VERTEX_BUFFER_VIEW vb[2];
        D3D12_INDEX_BUFFER_VIEW ib;
        UINT indices;
        UINT instances;
        UINT firstIndex;
        INT baseVertex;
        bool branch;
    };

    // Expects the velocity target, the main depth, viewport, scissor and
    // triangle list to be bound. grass returns the number of batches drawn.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        FrameArena* arena, const level_view::View& view, const MeadowPass& meadow,
        const MeadowPass::Target& meadowTarget, const std::vector<Tree>& trees, UINT& grass)
    {
        grass = 0;
        const bool hasGrass = view.meadow.active && !view.meadow.batches.empty();
        if (!hasGrass && trees.empty())
            return S_OK;
        if (device == nullptr || list == nullptr || arena == nullptr || !view.windMotion)
            return E_POINTER;
        HRESULT hr = ensure(device);
        if (FAILED(hr))
            return hr;

        ID3D12DescriptorHeap* heaps[2]{};
        hr = textureTables(&heaps[0], &heaps[1]);
        if (FAILED(hr))
            return hr;
        ID3D12Resource* waves = nullptr;
        D3D12_SHADER_RESOURCE_VIEW_DESC wavesDesc{};
        D3D12_CPU_DESCRIPTOR_HANDLE wavesCpu{};
        D3D12_GPU_DESCRIPTOR_HANDLE wavesGpu{};
        // With no waves image, grass or a branch crown is a draw that asks.
        const bool noWind = view.shadows.wind.none;
        if (noWind && (hasGrass || std::any_of(trees.begin(), trees.end(),
                [](const Tree& tree) { return tree.branch; })))
            return R5_UNEXPECTED;
        hr = textureLookup(noWind ? 0u : view.shadows.wind.image, &waves, &wavesDesc, &wavesCpu, &wavesGpu);
        if (FAILED(hr) || waves == nullptr || wavesGpu.ptr == 0)
            return FAILED(hr) ? hr : R5_UNEXPECTED;

        const level_shadow::Wind& wind = view.shadows.wind;
        const level_wind_motion::Previous& previous = *view.windMotion;
        level_wind_motion::Constants old{};
        std::memcpy(old.vp, view.motion.prevViewProjection.m, sizeof old.vp);
        old.wind[0] = previous.direction;
        old.wind[1] = previous.velocity;
        old.wind[2] = wind.setup[3];
        std::memcpy(old.anim, previous.anim, sizeof previous.anim);
        std::memcpy(old.benders, previous.benders, sizeof old.benders);
        UploadSlice oldUpload{};
        hr = arena->constants(&old, sizeof old, oldUpload);
        if (FAILED(hr))
            return hr;

        list->SetDescriptorHeaps(2, heaps);
        list->SetGraphicsRootSignature(root_.Get());
        list->SetGraphicsRootConstantBufferView(kPrevious, oldUpload.gpu);
        list->SetGraphicsRootDescriptorTable(kWaves, wavesGpu);
        if (hasGrass)
        {
            list->SetPipelineState(psos_[0].Get());
            hr = meadow.drawGrass(list, meadowTarget, view.meadow, kView, grass);
            if (FAILED(hr))
                return hr;
        }
        if (trees.empty())
            return S_OK;

        level_surface::DeferredConstants constants{};
        std::memcpy(constants.viewProjection, view.viewProjection, sizeof constants.viewProjection);
        const level_shadow_tree::WindConstants treeWind{
            {wind.direction, wind.velocity, 0.0f, 0.0f},
            {wind.anim[0], wind.anim[1], wind.anim[2], 0.0f},
            {wind.setup[0], wind.setup[1], wind.setup[2], wind.setup[3]},
        };
        UploadSlice viewUpload{}, windUpload{};
        hr = arena->constants(&constants, sizeof constants, viewUpload);
        if (FAILED(hr))
            return hr;
        hr = arena->constants(&treeWind, sizeof treeWind, windUpload);
        if (FAILED(hr))
            return hr;
        list->SetGraphicsRootConstantBufferView(kView, viewUpload.gpu);
        list->SetGraphicsRootConstantBufferView(kTreeWind, windUpload.gpu);
        for (const Tree& tree : trees)
        {
            list->SetPipelineState(psos_[tree.branch ? 2 : 1].Get());
            list->IASetVertexBuffers(0, 2, tree.vb);
            list->IASetIndexBuffer(&tree.ib);
            list->DrawIndexedInstanced(tree.indices, tree.instances, tree.firstIndex, tree.baseVertex, 0);
        }
        return S_OK;
    }

    // Call only while the queue is idle. Idempotent.
    void reset() noexcept
    {
        for (auto& pso : psos_)
            pso.Reset();
        root_.Reset();
    }

private:
    enum : UINT { kView, kTreeWind, kPrevious, kWaves };

    HRESULT ensure(ID3D12Device* device)
    {
        if (root_)
            return S_OK;

        D3D12_DESCRIPTOR_RANGE waves[2]{};
        for (UINT i = 0; i < 2; ++i)
        {
            // One texture under both names: t2 in the grass shader, t12 in the tree shader.
            waves[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            waves[i].NumDescriptors = 1;
            waves[i].BaseShaderRegister = i == 0 ? 2 : 12;
        }
        D3D12_ROOT_PARAMETER params[4]{};
        for (UINT i = kView; i <= kPrevious; ++i)
        {
            params[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            params[i].Descriptor.ShaderRegister = i;
            params[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        }
        params[kWaves].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[kWaves].DescriptorTable.NumDescriptorRanges = 2;
        params[kWaves].DescriptorTable.pDescriptorRanges = waves;
        params[kWaves].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        D3D12_STATIC_SAMPLER_DESC samplers[2]{};
        for (UINT i = 0; i < 2; ++i)
        {
            samplers[i].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            samplers[i].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            samplers[i].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            samplers[i].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            samplers[i].MaxAnisotropy = 1;
            samplers[i].MaxLOD = D3D12_FLOAT32_MAX;
            samplers[i].ShaderRegister = 1 + i;
            samplers[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        }
        D3D12_ROOT_SIGNATURE_DESC rootDesc{4, params, 2, samplers,
            D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
        Microsoft::WRL::ComPtr<ID3DBlob> blob, errors;
        HRESULT hr = D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors);
        if (FAILED(hr))
            return hr;
        Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
        hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root));
        if (FAILED(hr))
            return hr;

        const std::string grass = level_wind_motion::grassSource();
        const std::string tree = level_wind_motion::treeSource();
        for (UINT i = 0; i < 3; ++i)
        {
            const D3D_SHADER_MACRO defines[] = {{"LEVEL_SURFACE_DEFERRED", "1"},
                {i == 1 ? "LEVEL_SURFACE_PIP_WIND_TRUNK" : "LEVEL_SURFACE_PIP_WIND_BRANCH", "1"},
                {nullptr, nullptr}};
            hr = createPso(device, root.Get(), i == 0 ? grass : tree, i == 0 ? nullptr : defines, i != 0, psos_[i]);
            if (FAILED(hr))
                return hr;
        }
        root_ = std::move(root);
        return S_OK;
    }

    static HRESULT compile(const std::string& text, const char* entry, const char* profile,
        const D3D_SHADER_MACRO* defines, Microsoft::WRL::ComPtr<ID3DBlob>& out)
    {
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        const HRESULT hr = r5_shader::compile(text.data(), text.size(), "level_wind_motion_shader.h", defines, nullptr,
            entry, profile, D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &out, &errors);
        if (FAILED(hr) && errors)
            OutputDebugStringA(static_cast<const char*>(errors->GetBufferPointer()));
        return FAILED(hr) ? hr : (out ? S_OK : E_FAIL);
    }

    static HRESULT createPso(ID3D12Device* device, ID3D12RootSignature* root, const std::string& text,
        const D3D_SHADER_MACRO* defines, bool tree, Microsoft::WRL::ComPtr<ID3D12PipelineState>& out)
    {
        Microsoft::WRL::ComPtr<ID3DBlob> vs, ps;
        HRESULT hr = compile(text, "VSMotion", "vs_5_0", defines, vs);
        if (FAILED(hr))
            return hr;
        hr = compile(text, "PSMotion", "ps_5_0", defines, ps);
        if (FAILED(hr))
            return hr;

        constexpr auto vertex = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
        constexpr auto instance = D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA;
        // The layouts of MeadowPipeline::createGrass and LevelSurface's deferred trees.
        static const D3D12_INPUT_ELEMENT_DESC grassLayout[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, vertex, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, vertex, 0},
            {"TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, instance, 1},
            {"TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, instance, 1},
            {"TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, instance, 1},
            {"TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, instance, 1},
            {"TEXCOORD", 5, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 64, instance, 1},
        };
        static const D3D12_INPUT_ELEMENT_DESC treeLayout[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, vertex, 0},
            {"NORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12, vertex, 0},
            {"TANGENT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16, vertex, 0},
            {"BINORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20, vertex, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R16G16B16A16_SINT, 0, 24, vertex, 0},
            {"TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, instance, 1},
            {"TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, instance, 1},
            {"TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, instance, 1},
            {"TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, instance, 1},
        };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root;
        desc.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        desc.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        desc.InputLayout = tree ? D3D12_INPUT_LAYOUT_DESC{treeLayout, 9} : D3D12_INPUT_LAYOUT_DESC{grassLayout, 7};
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = tree ? r5::sceneCullMode() : D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = TRUE;
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_EQUAL;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R16G16_FLOAT;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        return r5_shader::graphicsPipeline(device, &desc, IID_PPV_ARGS(&out));
    }

    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> psos_[3]; // grass, trunk, branch
};

} // namespace r5::native
