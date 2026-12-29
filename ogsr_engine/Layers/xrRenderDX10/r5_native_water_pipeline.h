#pragma once

// r5_native_water_pipeline.h - N7 M4 native water pipeline (dry and, N8 M3, rain).
//
// Author - Claude Sonnet 5.5 (Anthropic).
// Rain permutation - Claude Sonnet 5.6 (Claude Code).
//
// Header-only root signature, strict O3 SM5 shaders and PSO for the dry water
// pass (level_water_shader.h). Root 0 is a CBV b0 (ALL visibility, a
// kConstantsBytes constant block in a kUploadBytes upload slot), root 1 a
// contiguous pixel SRV table t0..t9 (t8 rain is bound but optimized out of the
// dry shader), root 2 a pixel sampler table holding s2 (the existing level
// sampler); s0 point clamp and s1 trilinear wrap are static pixel samplers.
// Input layout, blend, depth and RTV/DSV formats match r5_native_forward.h:
// full FP16 RGBA source-alpha blend, D32 LESS_EQUAL without depth writes.
// prepare() compiles, reflects (exact b0 size and offsets, input layout, used
// registers) and creates the objects; recording lives elsewhere.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "r5_native_sampler.h"
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstring>
#include <utility>

#include "../../Include/level_water_shader.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

class WaterPipeline
{
public:
    static constexpr UINT kConstantsBytes =
        static_cast<UINT>(sizeof(level_water_shader::Constants));
    static constexpr UINT kUploadBytes = 512u;
    static constexpr UINT kSrvCount = 10u;
    static_assert(kConstantsBytes == 368u,
        "water constants must stay 368 bytes");
    static_assert(kConstantsBytes <= kUploadBytes,
        "water constants must fit the upload slot");

    HRESULT prepare(ID3D12Device* device) noexcept
    {
        if (device == nullptr)
            return E_INVALIDARG;
        if (ready_)
            return device_ == device ? S_OK : R5_UNEXPECTED;
        try
        {
            Microsoft::WRL::ComPtr<ID3DBlob> vs;
            Microsoft::WRL::ComPtr<ID3DBlob> ps;
            HRESULT hr = compileStage("VSMain", "vs_5_0", vs);
            if (FAILED(hr))
                return fail(hr);
            hr = compileStage("PSMain", "ps_5_0", ps);
            if (FAILED(hr))
                return fail(hr);
            Microsoft::WRL::ComPtr<ID3DBlob> rainPs;
            hr = compileStage("PSMain", "ps_5_0", rainPs, true);
            if (FAILED(hr))
                return fail(hr);
            hr = reflectPixel(rainPs.Get(), true);
            if (FAILED(hr))
                return fail(hr);
            hr = reflectVertex(vs.Get());
            if (FAILED(hr))
                return fail(hr);
            hr = reflectPixel(ps.Get());
            if (FAILED(hr))
                return fail(hr);
            hr = createRoot(device);
            if (FAILED(hr))
                return fail(hr);
            hr = createPso(device, vs.Get(), ps.Get(), pso_);
            if (FAILED(hr))
                return fail(hr);
            hr = createPso(device, vs.Get(), rainPs.Get(), rainPso_);
            if (FAILED(hr))
                return fail(hr);
            device_ = device;
            ready_ = true;
            return S_OK;
        }
        catch (...)
        {
            return fail(E_FAIL);
        }
    }

    ID3D12RootSignature* root() const noexcept { return root_.Get(); }
    ID3D12PipelineState* pso(bool rain = false) const noexcept
    {
        return rain ? rainPso_.Get() : pso_.Get();
    }

    void reset() noexcept
    {
        pso_.Reset();
        rainPso_.Reset();
        root_.Reset();
        device_ = nullptr;
        ready_ = false;
    }

private:
    static constexpr HRESULT unsupported() noexcept
    {
        return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    }

    HRESULT fail(HRESULT hr) noexcept
    {
        reset();
        return FAILED(hr) ? hr : E_FAIL;
    }

    static HRESULT compileStage(const char* entry, const char* profile,
        Microsoft::WRL::ComPtr<ID3DBlob>& out, bool rain = false)
    {
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS |
            D3DCOMPILE_OPTIMIZATION_LEVEL3 |
            D3DCOMPILE_WARNINGS_ARE_ERRORS;
        static const D3D_SHADER_MACRO rainDefines[] = {
            { "R5_WATER_RAIN", "1" }, { nullptr, nullptr } };
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        const HRESULT hr = r5_shader::compile(level_water_shader::source,
            sizeof(level_water_shader::source) - 1,
            "level_water_shader.h", rain ? rainDefines : nullptr, nullptr,
            entry, profile,
            flags, 0, &out, &errors);
        if (FAILED(hr) || !out || out->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    static HRESULT checkBuffer(ID3D12ShaderReflection* reflection)
    {
        ID3D12ShaderReflectionConstantBuffer* buffer =
            reflection->GetConstantBufferByName("WaterConstants");
        if (buffer == nullptr)
            return unsupported();
        D3D12_SHADER_BUFFER_DESC bufferDesc{};
        if (FAILED(buffer->GetDesc(&bufferDesc)) ||
            bufferDesc.Size != kConstantsBytes ||
            bufferDesc.Variables != 14u)
        {
            return unsupported();
        }
        static const char* const names[14] = {
            "viewProjection", "ambient", "hemi", "sunDirection",
            "sunColor", "fogPlane", "fogColor", "flags", "view",
            "projection", "eyeTime", "sky", "fogParams", "screen",
        };
        static const UINT offsets[14] = {
            0, 64, 80, 96, 112, 128, 144, 160, 176, 240, 304, 320, 336,
            352,
        };
        static const UINT sizes[14] = {
            64, 16, 16, 16, 16, 16, 16, 16, 64, 64, 16, 16, 16, 16,
        };
        for (UINT i = 0; i < 14; ++i)
        {
            ID3D12ShaderReflectionVariable* variable =
                buffer->GetVariableByName(names[i]);
            if (variable == nullptr)
                return unsupported();
            D3D12_SHADER_VARIABLE_DESC variableDesc{};
            if (FAILED(variable->GetDesc(&variableDesc)) ||
                variableDesc.StartOffset != offsets[i] ||
                variableDesc.Size != sizes[i])
            {
                return unsupported();
            }
        }
        return S_OK;
    }

    static HRESULT reflect(ID3DBlob* code,
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection>& out,
        UINT programType)
    {
        if (code == nullptr)
            return E_INVALIDARG;
        HRESULT hr = D3DReflect(code->GetBufferPointer(),
            code->GetBufferSize(), IID_PPV_ARGS(&out));
        if (FAILED(hr) || !out)
            return FAILED(hr) ? hr : E_FAIL;
        D3D12_SHADER_DESC shader{};
        hr = out->GetDesc(&shader);
        if (FAILED(hr) ||
            ((shader.Version >> 16) & 0xFFFFu) != programType ||
            ((shader.Version >> 4) & 0xFu) != 5u ||
            (shader.Version & 0xFu) != 0u || shader.ConstantBuffers != 1u)
        {
            return unsupported();
        }
        return checkBuffer(out.Get());
    }

    static HRESULT reflectVertex(ID3DBlob* code)
    {
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection> reflection;
        HRESULT hr = reflect(code, reflection, 1u);
        if (FAILED(hr))
            return hr;
        D3D12_SHADER_DESC shader{};
        if (FAILED(reflection->GetDesc(&shader)) ||
            shader.BoundResources != 1u || shader.InputParameters != 6u)
        {
            return unsupported();
        }
        D3D12_SHADER_INPUT_BIND_DESC bind{};
        if (FAILED(reflection->GetResourceBindingDesc(0, &bind)) ||
            bind.Type != D3D_SIT_CBUFFER || bind.BindPoint != 0u ||
            bind.BindCount != 1u || bind.Space != 0u ||
            bind.Name == nullptr ||
            std::strcmp(bind.Name, "WaterConstants") != 0)
        {
            return unsupported();
        }
        struct Input
        {
            const char* semantic;
            D3D_REGISTER_COMPONENT_TYPE type;
        };
        static const Input inputs[6] = {
            { "POSITION", D3D_REGISTER_COMPONENT_FLOAT32 },
            { "NORMAL", D3D_REGISTER_COMPONENT_FLOAT32 },
            { "TANGENT", D3D_REGISTER_COMPONENT_FLOAT32 },
            { "BINORMAL", D3D_REGISTER_COMPONENT_FLOAT32 },
            { "COLOR", D3D_REGISTER_COMPONENT_FLOAT32 },
            { "TEXCOORD", D3D_REGISTER_COMPONENT_SINT32 },
        };
        for (UINT i = 0; i < 6; ++i)
        {
            D3D12_SIGNATURE_PARAMETER_DESC param{};
            if (FAILED(reflection->GetInputParameterDesc(i, &param)) ||
                param.SemanticName == nullptr ||
                std::strcmp(param.SemanticName, inputs[i].semantic) != 0 ||
                param.SemanticIndex != 0u || param.Register != i ||
                param.ComponentType != inputs[i].type)
            {
                return unsupported();
            }
        }
        return S_OK;
    }

    static HRESULT reflectPixel(ID3DBlob* code, bool rain = false)
    {
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection> reflection;
        HRESULT hr = reflect(code, reflection, 0u);
        if (FAILED(hr))
            return hr;
        D3D12_SHADER_DESC shader{};
        if (FAILED(reflection->GetDesc(&shader)) ||
            shader.OutputParameters != 1u)
        {
            return unsupported();
        }
        D3D12_SIGNATURE_PARAMETER_DESC target{};
        if (FAILED(reflection->GetOutputParameterDesc(0, &target)) ||
            target.SemanticName == nullptr ||
            std::strcmp(target.SemanticName, "SV_Target") != 0 ||
            target.SemanticIndex != 0u || target.Register != 0u)
        {
            return unsupported();
        }
        // Used registers: b0, s0..s2 and t0..t9; the dry shader optimizes t8
        // (the rain image) out, the rain shader must use it.
        const UINT expectedBound = 1u + (rain ? 10u : 9u) + 3u;
        if (shader.BoundResources != expectedBound)
            return unsupported();
        bool cbuffer = false;
        bool samplers[3] = {};
        bool textures[10] = {};
        for (UINT i = 0; i < shader.BoundResources; ++i)
        {
            D3D12_SHADER_INPUT_BIND_DESC bind{};
            hr = reflection->GetResourceBindingDesc(i, &bind);
            if (FAILED(hr) || bind.BindCount != 1u || bind.Space != 0u)
                return unsupported();
            if (bind.Type == D3D_SIT_CBUFFER)
            {
                if (cbuffer || bind.BindPoint != 0u ||
                    bind.Name == nullptr ||
                    std::strcmp(bind.Name, "WaterConstants") != 0)
                {
                    return unsupported();
                }
                cbuffer = true;
            }
            else if (bind.Type == D3D_SIT_SAMPLER)
            {
                if (bind.BindPoint >= 3u || samplers[bind.BindPoint])
                    return unsupported();
                samplers[bind.BindPoint] = true;
            }
            else if (bind.Type == D3D_SIT_TEXTURE)
            {
                const bool cube = bind.BindPoint == 4u ||
                    bind.BindPoint == 5u;
                if (bind.BindPoint >= 10u || (!rain && bind.BindPoint == 8u) ||
                    textures[bind.BindPoint] ||
                    bind.ReturnType != D3D_RETURN_TYPE_FLOAT ||
                    bind.Dimension != (cube
                        ? D3D_SRV_DIMENSION_TEXTURECUBE
                        : D3D_SRV_DIMENSION_TEXTURE2D))
                {
                    return unsupported();
                }
                textures[bind.BindPoint] = true;
            }
            else
            {
                return unsupported();
            }
        }
        if (!cbuffer || !samplers[0] || !samplers[1] || !samplers[2])
            return unsupported();
        for (UINT i = 0; i < 10; ++i)
        {
            if ((rain || i != 8u) && !textures[i])
                return unsupported();
        }
        return S_OK;
    }

    HRESULT createRoot(ID3D12Device* device)
    {
        D3D12_ROOT_PARAMETER params[3]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[0].Descriptor.ShaderRegister = 0;
        params[0].Descriptor.RegisterSpace = 0;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        D3D12_DESCRIPTOR_RANGE srvRange{};
        srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRange.NumDescriptors = kSrvCount;
        srvRange.BaseShaderRegister = 0;
        srvRange.RegisterSpace = 0;
        srvRange.OffsetInDescriptorsFromTableStart = 0;
        params[1].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable.NumDescriptorRanges = 1;
        params[1].DescriptorTable.pDescriptorRanges = &srvRange;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_DESCRIPTOR_RANGE samplerRange{};
        samplerRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
        samplerRange.NumDescriptors = 1;
        samplerRange.BaseShaderRegister = 2;
        samplerRange.RegisterSpace = 0;
        samplerRange.OffsetInDescriptorsFromTableStart = 0;
        params[2].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[2].DescriptorTable.NumDescriptorRanges = 1;
        params[2].DescriptorTable.pDescriptorRanges = &samplerRange;
        params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_STATIC_SAMPLER_DESC statics[2]{};
        for (UINT i = 0; i < 2; ++i)
        {
            statics[i].MipLODBias = r5_sampler::mainMipBias();
            statics[i].MaxAnisotropy = 1;
            statics[i].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
            statics[i].BorderColor =
                D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
            statics[i].MinLOD = 0.0f;
            statics[i].MaxLOD = D3D12_FLOAT32_MAX;
            statics[i].ShaderRegister = i;
            statics[i].RegisterSpace = 0;
            statics[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        }
        statics[0].Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
        statics[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        statics[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        statics[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        statics[1].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        statics[1].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        statics[1].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        statics[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;

        D3D12_ROOT_SIGNATURE_DESC desc{};
        desc.NumParameters = 3;
        desc.pParameters = params;
        desc.NumStaticSamplers = 2;
        desc.pStaticSamplers = statics;
        desc.Flags =
            D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;
        Microsoft::WRL::ComPtr<ID3DBlob> blob;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = D3D12SerializeRootSignature(&desc,
            D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors);
        if (FAILED(hr) || !blob || blob->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        hr = device->CreateRootSignature(0, blob->GetBufferPointer(),
            blob->GetBufferSize(), IID_PPV_ARGS(&root_));
        return FAILED(hr) || !root_
            ? (FAILED(hr) ? hr : E_FAIL) : S_OK;
    }

    HRESULT createPso(ID3D12Device* device, ID3DBlob* vs, ID3DBlob* ps,
        Microsoft::WRL::ComPtr<ID3D12PipelineState>& out)
    {
        static const D3D12_INPUT_ELEMENT_DESC input[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TANGENT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "BINORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 24,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R16G16_SINT, 0, 28,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root_.Get();
        desc.VS.pShaderBytecode = vs->GetBufferPointer();
        desc.VS.BytecodeLength = vs->GetBufferSize();
        desc.PS.pShaderBytecode = ps->GetBufferPointer();
        desc.PS.BytecodeLength = ps->GetBufferSize();
        desc.InputLayout.pInputElementDescs = input;
        desc.InputLayout.NumElements =
            static_cast<UINT>(sizeof(input) / sizeof(input[0]));
        desc.BlendState.AlphaToCoverageEnable = FALSE;
        desc.BlendState.IndependentBlendEnable = FALSE;
        for (int i = 0; i < 8; ++i)
        {
            D3D12_RENDER_TARGET_BLEND_DESC& rt =
                desc.BlendState.RenderTarget[i];
            rt.BlendEnable = FALSE;
            rt.LogicOpEnable = FALSE;
            rt.SrcBlend = D3D12_BLEND_ONE;
            rt.DestBlend = D3D12_BLEND_ZERO;
            rt.BlendOp = D3D12_BLEND_OP_ADD;
            rt.SrcBlendAlpha = D3D12_BLEND_ONE;
            rt.DestBlendAlpha = D3D12_BLEND_ZERO;
            rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
            rt.LogicOp = D3D12_LOGIC_OP_NOOP;
            rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        }
        D3D12_RENDER_TARGET_BLEND_DESC& blend =
            desc.BlendState.RenderTarget[0];
        blend.BlendEnable = TRUE;
        blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        blend.BlendOp = D3D12_BLEND_OP_ADD;
        blend.SrcBlendAlpha = D3D12_BLEND_SRC_ALPHA;
        blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
        desc.RasterizerState.FrontCounterClockwise = FALSE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.RasterizerState.ConservativeRaster =
            D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
        desc.DepthStencilState.DepthEnable = TRUE;
        desc.DepthStencilState.DepthWriteMask =
            D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.DepthStencilState.DepthFunc =
            D3D12_COMPARISON_FUNC_LESS_EQUAL;
        desc.DepthStencilState.StencilEnable = FALSE;
        desc.DepthStencilState.StencilReadMask =
            D3D12_DEFAULT_STENCIL_READ_MASK;
        desc.DepthStencilState.StencilWriteMask =
            D3D12_DEFAULT_STENCIL_WRITE_MASK;
        const D3D12_DEPTH_STENCILOP_DESC keep = {
            D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP,
            D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS };
        desc.DepthStencilState.FrontFace = keep;
        desc.DepthStencilState.BackFace = keep;
        desc.IBStripCutValue =
            D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
        desc.PrimitiveTopologyType =
            D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.SampleDesc.Quality = 0;
        const HRESULT hr = r5_shader::graphicsPipeline(device,
            &desc, IID_PPV_ARGS(&out));
        return FAILED(hr) || !out
            ? (FAILED(hr) ? hr : E_FAIL) : S_OK;
    }

    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> rainPso_;
    ID3D12Device* device_ = nullptr;
    bool ready_ = false;
};

} // namespace r5::native
