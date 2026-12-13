#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>

#include "../../Include/level_atmosphere.h"
#include "../../Include/level_surface.h"
#include "../../Include/level_surface_shader.h"
#include "../../Include/level_view.h"
#include "r5_native_arena.h"
#include "r5_native_textures.h"

namespace r5::native
{

class LevelSurface
{
public:
    HRESULT prepare(ID3D12Device* device, ID3D12GraphicsCommandList* list)
    {
        if (device == nullptr || list == nullptr)
            return E_POINTER;
        const HRESULT hr = ensurePipelines(device);
        if (FAILED(hr))
            return hr;

        ID3D12DescriptorHeap* srvHeap = nullptr;
        ID3D12DescriptorHeap* samplerHeap = nullptr;
        const HRESULT tableHr = textureTables(&srvHeap, &samplerHeap);
        if (FAILED(tableHr))
            return tableHr;
        if (srvHeap == nullptr || samplerHeap == nullptr ||
            srvHeap->GetDesc().Type != D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV ||
            samplerHeap->GetDesc().Type != D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER ||
            !(srvHeap->GetDesc().Flags &
                D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE) ||
            !(samplerHeap->GetDesc().Flags &
                D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE))
        {
            return E_UNEXPECTED;
        }

        ID3D12DescriptorHeap* heaps[] = { srvHeap, samplerHeap };
        list->SetDescriptorHeaps(2, heaps);
        list->SetGraphicsRootSignature(root_.Get());
        return S_OK;
    }

    HRESULT bind(ID3D12GraphicsCommandList* list, FrameArena* arena,
        const level_view::View& view,
        const level_view::Draw& draw, const level_view::TreeBatch* tree)
    {
        if (list == nullptr || arena == nullptr)
            return E_POINTER;
        const level_surface::Binding* binding = nullptr;
        std::uint32_t uvOffset = 0;
        if (!level_surface::resolve(draw, binding, uvOffset) ||
            binding == nullptr ||
            ((tree == nullptr && uvOffset != 24u && uvOffset != 28u) ||
                (tree != nullptr && uvOffset != 24u)) ||
            !std::isfinite(binding->scale) || binding->scale <= 0.0f ||
            !std::isfinite(binding->alphaRef))
        {
            return E_INVALIDARG;
        }
        const std::uint32_t bindingKind =
            static_cast<std::uint32_t>(binding->kind);
        if (bindingKind >
            static_cast<std::uint32_t>(level_surface::Kind::Cutout))
        {
            return E_INVALIDARG;
        }
        if (view.lit && !level_atmosphere::validate(view.atmosphere))
            return E_INVALIDARG;

        D3D12_GPU_DESCRIPTOR_HANDLE sampler{};
        ID3D12DescriptorHeap* srvHeap = nullptr;
        ID3D12DescriptorHeap* samplerHeap = nullptr;
        HRESULT hr = textureTables(&srvHeap, &samplerHeap);
        if (FAILED(hr) || srvHeap == nullptr || samplerHeap == nullptr)
            return FAILED(hr) ? hr : E_UNEXPECTED;
        sampler = samplerHeap->GetGPUDescriptorHandleForHeapStart();
        if (sampler.ptr == 0)
            return E_UNEXPECTED;

        D3D12_GPU_DESCRIPTOR_HANDLE textures[6]{};
        for (std::size_t i = 0; i < 6; ++i)
        {
            ID3D12Resource* resource = nullptr;
            D3D12_SHADER_RESOURCE_VIEW_DESC descriptor{};
            D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
            hr = textureLookup(binding->images[i], &resource,
                &descriptor, &cpu, &textures[i]);
            if (FAILED(hr))
                return hr;
            if (resource == nullptr || cpu.ptr == 0 || textures[i].ptr == 0 ||
                descriptor.Format == DXGI_FORMAT_UNKNOWN ||
                descriptor.ViewDimension != D3D12_SRV_DIMENSION_TEXTURE2D)
            {
                return E_UNEXPECTED;
            }
            const D3D12_RESOURCE_DESC resourceDesc = resource->GetDesc();
            if (resourceDesc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
                resourceDesc.DepthOrArraySize != 1 ||
                resourceDesc.MipLevels == 0 ||
                resourceDesc.Format != descriptor.Format)
            {
                return E_UNEXPECTED;
            }
        }

        level_surface::Constants constants{};
        std::memcpy(constants.viewProjection, view.viewProjection,
            sizeof constants.viewProjection);
        constants.visual = draw.visual;
        constants.material = draw.material;
        constants.kind = bindingKind;
        constants.scale = binding->scale;
        constants.alphaRef = binding->alphaRef;
        if (view.lit)
        {
            constants.lit = 1;
            constants.atmosphere = view.atmosphere;
        }
        UploadSlice upload{};
        hr = arena->constants(&constants, sizeof constants, upload);
        if (FAILED(hr))
            return hr;

        ID3D12PipelineState* const pso = tree != nullptr ? psos_[2].Get() :
            (uvOffset == 24u ? psos_[0].Get() : psos_[1].Get());
        if (pso == nullptr || root_ == nullptr)
            return E_UNEXPECTED;
        list->SetPipelineState(pso);
        list->SetGraphicsRootConstantBufferView(0, upload.gpu);
        for (UINT i = 0; i < 6; ++i)
            list->SetGraphicsRootDescriptorTable(1 + i, textures[i]);
        list->SetGraphicsRootDescriptorTable(7, sampler);
        return S_OK;
    }

    HRESULT sky(ID3D12GraphicsCommandList* list, FrameArena* arena,
        const level_view::View& view)
    {
        if (list == nullptr || arena == nullptr)
            return E_POINTER;
        if (!view.lit || !level_atmosphere::validate(view.atmosphere))
            return E_INVALIDARG;
        if (!psos_[3] || !root_)
            return E_UNEXPECTED;

        level_surface::Constants constants{};
        std::memcpy(constants.viewProjection, view.viewProjection,
            sizeof constants.viewProjection);
        constants.lit = 1;
        constants.atmosphere = view.atmosphere;
        UploadSlice upload{};
        const HRESULT hr = arena->constants(
            &constants, sizeof constants, upload);
        if (FAILED(hr))
            return hr;

        list->SetPipelineState(psos_[3].Get());
        list->SetGraphicsRootConstantBufferView(0, upload.gpu);
        return S_OK;
    }

    void reset() noexcept
    {
        psos_[0].Reset();
        psos_[1].Reset();
        psos_[2].Reset();
        psos_[3].Reset();
        root_.Reset();
        vs_.Reset();
        vsTree_.Reset();
        vsSky_.Reset();
        ps_.Reset();
        psSky_.Reset();
        initialized_ = false;
    }

private:
    HRESULT ensurePipelines(ID3D12Device* device)
    {
        if (initialized_)
            return S_OK;

        constexpr UINT flags =
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        Microsoft::WRL::ComPtr<ID3DBlob> vs;
        Microsoft::WRL::ComPtr<ID3DBlob> vsTree;
        Microsoft::WRL::ComPtr<ID3DBlob> vsSky;
        Microsoft::WRL::ComPtr<ID3DBlob> ps;
        Microsoft::WRL::ComPtr<ID3DBlob> psSky;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = D3DCompile(level_surface::source,
            sizeof(level_surface::source) - 1, "level_surface_shader.h",
            nullptr, nullptr, "VSMain", "vs_5_0", flags, 0, &vs, &errors);
        if (FAILED(hr) || !vs || vs->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = D3DCompile(level_surface::source,
            sizeof(level_surface::source) - 1, "level_surface_shader.h",
            nullptr, nullptr, "VSTree", "vs_5_0", flags, 0, &vsTree, &errors);
        if (FAILED(hr) || !vsTree || vsTree->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = D3DCompile(level_surface::source,
            sizeof(level_surface::source) - 1, "level_surface_shader.h",
            nullptr, nullptr, "VSSky", "vs_5_0", flags, 0, &vsSky, &errors);
        if (FAILED(hr) || !vsSky || vsSky->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = D3DCompile(level_surface::source,
            sizeof(level_surface::source) - 1, "level_surface_shader.h",
            nullptr, nullptr, "PSMain", "ps_5_0", flags, 0, &ps, &errors);
        if (FAILED(hr) || !ps || ps->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = D3DCompile(level_surface::source,
            sizeof(level_surface::source) - 1, "level_surface_shader.h",
            nullptr, nullptr, "PSSky", "ps_5_0", flags, 0, &psSky, &errors);
        if (FAILED(hr) || !psSky || psSky->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;

        D3D12_DESCRIPTOR_RANGE srvRanges[6]{};
        D3D12_ROOT_PARAMETER params[8]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[0].Descriptor.ShaderRegister = 0;
        params[0].Descriptor.RegisterSpace = 0;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        for (UINT i = 0; i < 6; ++i)
        {
            srvRanges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            srvRanges[i].NumDescriptors = 1;
            srvRanges[i].BaseShaderRegister = i;
            srvRanges[i].RegisterSpace = 0;
            srvRanges[i].OffsetInDescriptorsFromTableStart = 0;
            params[1 + i].ParameterType =
                D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            params[1 + i].DescriptorTable.NumDescriptorRanges = 1;
            params[1 + i].DescriptorTable.pDescriptorRanges = &srvRanges[i];
            params[1 + i].ShaderVisibility =
                D3D12_SHADER_VISIBILITY_PIXEL;
        }
        D3D12_DESCRIPTOR_RANGE samplerRange{};
        samplerRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
        samplerRange.NumDescriptors = 1;
        samplerRange.BaseShaderRegister = 0;
        samplerRange.RegisterSpace = 0;
        samplerRange.OffsetInDescriptorsFromTableStart = 0;
        params[7].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[7].DescriptorTable.NumDescriptorRanges = 1;
        params[7].DescriptorTable.pDescriptorRanges = &samplerRange;
        params[7].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_ROOT_SIGNATURE_DESC rootDesc{};
        rootDesc.NumParameters = static_cast<UINT>(
            sizeof params / sizeof params[0]);
        rootDesc.pParameters = params;
        rootDesc.Flags =
            D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;
        Microsoft::WRL::ComPtr<ID3DBlob> rootBlob;
        errors.Reset();
        hr = D3D12SerializeRootSignature(
            &rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &rootBlob, &errors);
        if (FAILED(hr) || !rootBlob || rootBlob->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;

        Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
        hr = device->CreateRootSignature(0, rootBlob->GetBufferPointer(),
            rootBlob->GetBufferSize(), IID_PPV_ARGS(&root));
        if (FAILED(hr) || !root)
            return FAILED(hr) ? hr : E_FAIL;

        Microsoft::WRL::ComPtr<ID3D12PipelineState> psos[4];
        for (std::size_t i = 0; i < 4; ++i)
        {
            D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
            const bool sky = i == 3;
            fillPipelineDesc(desc, root.Get(),
                sky ? vsSky.Get() : (i == 2 ? vsTree.Get() : vs.Get()),
                sky ? psSky.Get() : ps.Get(), i == 0 ? 24u : 28u,
                i == 2, sky);
            hr = device->CreateGraphicsPipelineState(
                &desc, IID_PPV_ARGS(&psos[i]));
            if (FAILED(hr) || !psos[i])
                return FAILED(hr) ? hr : E_FAIL;
        }

        vs_ = std::move(vs);
        vsTree_ = std::move(vsTree);
        vsSky_ = std::move(vsSky);
        ps_ = std::move(ps);
        psSky_ = std::move(psSky);
        root_ = std::move(root);
        psos_[0] = std::move(psos[0]);
        psos_[1] = std::move(psos[1]);
        psos_[2] = std::move(psos[2]);
        psos_[3] = std::move(psos[3]);
        initialized_ = true;
        return S_OK;
    }

    static void fillPipelineDesc(
        D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc,
        ID3D12RootSignature* root, ID3DBlob* vs, ID3DBlob* ps,
        UINT uvOffset, bool tree, bool sky)
    {
        static const D3D12_INPUT_ELEMENT_DESC input24[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TANGENT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "BINORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R16G16_SINT, 0, 24,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };
        static const D3D12_INPUT_ELEMENT_DESC input28[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TANGENT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "BINORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R16G16_SINT, 0, 28,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };
        static const D3D12_INPUT_ELEMENT_DESC inputTree[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R16G16B16A16_SINT, 0, 24,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0,
                D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
            { "TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16,
                D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
            { "TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32,
                D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
            { "TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48,
                D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
        };
        const D3D12_INPUT_ELEMENT_DESC* const input =
            tree ? inputTree : (uvOffset == 24u ? input24 : input28);
        desc.pRootSignature = root;
        desc.VS.pShaderBytecode = vs->GetBufferPointer();
        desc.VS.BytecodeLength = vs->GetBufferSize();
        desc.PS.pShaderBytecode = ps->GetBufferPointer();
        desc.PS.BytecodeLength = ps->GetBufferSize();
        desc.InputLayout.pInputElementDescs = sky ? nullptr : input;
        desc.InputLayout.NumElements = sky ? 0 : static_cast<UINT>(tree ?
            sizeof inputTree / sizeof inputTree[0] :
            sizeof input24 / sizeof input24[0]);
        desc.BlendState.IndependentBlendEnable = FALSE;
        for (auto& target : desc.BlendState.RenderTarget)
        {
            target.SrcBlend = D3D12_BLEND_ONE;
            target.DestBlend = D3D12_BLEND_ZERO;
            target.BlendOp = D3D12_BLEND_OP_ADD;
            target.SrcBlendAlpha = D3D12_BLEND_ONE;
            target.DestBlendAlpha = D3D12_BLEND_ZERO;
            target.BlendOpAlpha = D3D12_BLEND_OP_ADD;
            target.LogicOp = D3D12_LOGIC_OP_NOOP;
            target.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        }
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = sky ? FALSE : TRUE;
        desc.DepthStencilState.DepthWriteMask =
            sky ? D3D12_DEPTH_WRITE_MASK_ZERO : D3D12_DEPTH_WRITE_MASK_ALL;
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
        desc.DepthStencilState.StencilReadMask =
            D3D12_DEFAULT_STENCIL_READ_MASK;
        desc.DepthStencilState.StencilWriteMask =
            D3D12_DEFAULT_STENCIL_WRITE_MASK;
        for (D3D12_DEPTH_STENCILOP_DESC* face : {
                &desc.DepthStencilState.FrontFace,
                &desc.DepthStencilState.BackFace })
        {
            face->StencilFailOp = D3D12_STENCIL_OP_KEEP;
            face->StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
            face->StencilPassOp = D3D12_STENCIL_OP_KEEP;
            face->StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        }
        desc.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
        desc.PrimitiveTopologyType =
            D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 2;
        desc.RTVFormats[0] = DXGI_FORMAT_R32_UINT;
        desc.RTVFormats[1] = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.SampleDesc.Quality = 0;
    }

    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> psos_[4];
    Microsoft::WRL::ComPtr<ID3DBlob> vs_;
    Microsoft::WRL::ComPtr<ID3DBlob> vsTree_;
    Microsoft::WRL::ComPtr<ID3DBlob> vsSky_;
    Microsoft::WRL::ComPtr<ID3DBlob> ps_;
    Microsoft::WRL::ComPtr<ID3DBlob> psSky_;
    bool initialized_ = false;
};

} // namespace r5::native
