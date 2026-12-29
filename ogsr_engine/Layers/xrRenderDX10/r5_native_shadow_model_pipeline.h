#pragma once

// r5_native_shadow_model_pipeline.h — N7 M2 C model sun-shadow depth PSOs.
//
// Standalone header-only unit. No PCH, no engine includes beyond
// ../../Include/level_shadow_model_shader.h — only the Windows SDK
// (d3d12.h, d3dcompiler.h), WRL and the C++ standard library. C++20,
// NOMINMAX, namespace r5::native. CPU-side helpers only: no submits,
// no draws, no waits; no exceptions escape; no global state. Link
// d3d12.lib (root-signature serialization, PSO creation) and
// d3dcompiler.lib (D3DCompile, D3DReflect).
//
// One ShadowModelPipeline owns one root signature and ten depth-only
// PSOs over the D24_UNORM_S8_UINT shadow maps from
// r5_native_shadow_targets.h, selected by influence count 0..4 and the
// cutout flag: the rigid vertex stage forwards the unmodified input xyz
// with homogeneous 1 and never binds the palette, while the 1..4-weight
// stages rebuild the bone rows exactly like the R4 skin.h combinations
// (single row, lerp by weights.y, weighted sums) and the cutout pixel
// stage alpha-tests the stage-0 albedo against the exact b0 threshold.
// The signature matches the ShadowModels record contract:
//
// * slot 0: 17 root DWORDs for register b0, visible to all stages
//   (16 row-major world-view-projection words, then the alpha
//   threshold);
// * slot 1: root CBV for register b1, visible to the vertex stage only
//   (the current palette: at most 384 float4s, three rows per bone;
//   rigid shaders declare no b1 binding, so rigid draws bind nothing);
// * slot 2: pixel descriptor table with a single t0 Texture2D SRV
//   (stage-0 albedo; opaque shaders declare no table bindings);
// * one static s0 sampler, visible to all stages: linear min/mag/mip,
//   wrap, bias 0, matching the R4 smp_linear state.
//
// Per-draw input assemblage: vertex slot 0 always carries float3
// POSITION0 at byte 0 (stride 44); the cutout variants add float2
// TEXCOORD0 at byte 12, and the skinned variants add uint16x4
// BLENDINDICES0 at byte 20 plus float4 BLENDWEIGHT0 at byte 28 (the
// 1-weight stage reads only the joint index, like the R4 single-bone
// path, and ignores the weight lane), so no IA data can reference
// undeclared joint lanes. Hull/domain/geometry
// stages are denied at the signature level and absent from every PSO;
// depth clip is enabled, depth bias is zero, depth tests LESS_EQUAL
// with writes ALL, stencil is disabled, culling is BACK with clockwise
// front faces (the R4 model blenders leave culling at the default and
// the sun shadow phase draws with CULL_CCW, which maps to D3D back),
// and blending/rasterizer state is otherwise default.
//
// HLSL is the level_shadow_model text (entries VSMain/PSMain, SM5,
// strict + O3, warnings as errors), compiled once per variant with the
// INFLUENCES value and, for cutout, the USE_AREF define from the shader
// header; every compiled stage is reflected before use and only its
// used subset may bind, so a binding drift fails prepare() instead of
// drawing wrong. Fail-closed: a prepare() on a different device is
// rejected until reset(), and any failure releases every owned handle.
//
// Author -- Muse Spark 1.3 (T3 Code harness).

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cfloat>
#include <cstdint>
#include <cstring>

#include "../../Include/level_shadow_model_shader.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

class ShadowModelPipeline
{
public:
    ShadowModelPipeline() = default;
    ShadowModelPipeline(const ShadowModelPipeline&) = delete;
    ShadowModelPipeline& operator=(const ShadowModelPipeline&) = delete;
    ShadowModelPipeline(ShadowModelPipeline&&) noexcept = default;
    ShadowModelPipeline& operator=(ShadowModelPipeline&&) noexcept = default;
    ~ShadowModelPipeline() = default;

    // Root slot indices in the shared signature.
    static constexpr UINT kRootWvp = 0;
    static constexpr UINT kRootPalette = 1;
    static constexpr UINT kTableAlbedo = 2;

    // Palette capacity: 384 float4s, three rows per bone, 128 bones.
    static constexpr UINT kPaletteDwords = 1536;
    static constexpr UINT kPaletteBones = 128;

    // Compiles the level_shadow_model sources for all ten variants,
    // reflects the used subset of every stage, and creates the root
    // signature plus all ten PSOs. Idempotent on the same device; a
    // different device reports E_UNEXPECTED and leaves the owned state
    // untouched until reset(). Any other failure releases every owned
    // handle (root() and pso() read null after).
    HRESULT prepare(ID3D12Device* device) noexcept
    {
        if (device == nullptr)
            return E_INVALIDARG;
        if (root_)
        {
            if (device_ != device)
                return R5_UNEXPECTED;
            return S_OK;
        }

        Microsoft::WRL::ComPtr<ID3DBlob> vs[5][2];
        for (unsigned influences = 0; influences < 5; ++influences)
        {
            for (unsigned mode = 0; mode < 2; ++mode)
            {
                char count[2]{static_cast<char>('0' + influences), '\0'};
                const bool cutout = mode == 1;
                const D3D_SHADER_MACRO defines[] = {
                    {level_shadow_model::arefDefine, "1"},
                    {level_shadow_model::influencesDefine, count},
                    {nullptr, nullptr}};
                HRESULT hr = compileStage(level_shadow_model::source,
                    level_shadow_model::vsEntry,
                    level_shadow_model::vsProfile,
                    cutout ? defines : defines + 1,
                    cutout ? 2u : 1u, &vs[influences][mode]);
                if (FAILED(hr))
                    return fail(hr);
                hr = reflectVertex(vs[influences][mode].Get(),
                    influences, cutout);
                if (FAILED(hr))
                    return fail(hr);
            }
        }
        Microsoft::WRL::ComPtr<ID3DBlob> cutPS;
        {
            const D3D_SHADER_MACRO defines[] = {
                {level_shadow_model::arefDefine, "1"}, {nullptr, nullptr}};
            HRESULT hr = compileStage(level_shadow_model::source,
                level_shadow_model::psEntry, level_shadow_model::psProfile,
                defines, 1u, &cutPS);
            if (FAILED(hr))
                return fail(hr);
            hr = reflectPixel(cutPS.Get());
            if (FAILED(hr))
                return fail(hr);
        }

        HRESULT hr = createRoot(device);
        if (FAILED(hr))
            return fail(hr);
        for (unsigned influences = 0; influences < 5; ++influences)
        {
            hr = createDepthOnly(device, vs[influences][0].Get(), nullptr,
                influences, false, &psos_[influences][0]);
            if (FAILED(hr))
                return fail(hr);
            hr = createDepthOnly(device, vs[influences][1].Get(),
                cutPS.Get(), influences, true, &psos_[influences][1]);
            if (FAILED(hr))
                return fail(hr);
        }

        device_ = device;
        return S_OK;
    }

    // Releases every owned handle. Call only while the queue is idle
    // for this instance. Idempotent.
    void reset() noexcept
    {
        for (auto& row : psos_)
            for (auto& pso : row)
                pso.Reset();
        root_.Reset();
        device_ = nullptr;
    }

    ID3D12RootSignature* root() const noexcept
    {
        return root_.Get();
    }

    // Influence count 0..4 selects the row; the cutout flag selects the
    // column. Anything else (or an unprepared pipeline) reads null.
    ID3D12PipelineState* pso(
        unsigned influences, bool cutout) const noexcept
    {
        if (!root_ || influences > 4)
            return nullptr;
        return psos_[influences][cutout ? 1u : 0u].Get();
    }

private:
    static constexpr UINT kTransformDwords = 17;
    static constexpr UINT kReflectedB0Bytes = 80;
    static constexpr UINT kReflectedPaletteBytes = 6144;

    HRESULT fail(HRESULT hr) noexcept
    {
        reset();
        return FAILED(hr) ? hr : E_FAIL;
    }

    static HRESULT compileStage(const char* source, const char* entry,
        const char* profile, const D3D_SHADER_MACRO* defines,
        unsigned defineCount, Microsoft::WRL::ComPtr<ID3DBlob>* out)
    {
        if (source == nullptr || entry == nullptr || profile == nullptr ||
            defines == nullptr || out == nullptr)
            return E_INVALIDARG;
        unsigned used = 0;
        for (unsigned i = 0; i < defineCount; ++i)
        {
            if (defines[i].Name == nullptr)
                break;
            ++used;
        }
        if (used != defineCount)
            return E_INVALIDARG;
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS |
            D3DCOMPILE_OPTIMIZATION_LEVEL3 |
            D3DCOMPILE_WARNINGS_ARE_ERRORS;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        const HRESULT hr = r5_shader::compile(source, std::strlen(source), nullptr,
            defines, nullptr, entry, profile, flags, 0, &*out, &errors);
        if (FAILED(hr) || !*out || (*out)->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    static HRESULT boundCBuffer(ID3D12ShaderReflection* refl)
    {
        if (refl == nullptr)
            return E_INVALIDARG;
        D3D12_SHADER_DESC desc{};
        HRESULT hr = refl->GetDesc(&desc);
        if (FAILED(hr))
            return hr;
        if (desc.ConstantBuffers < 1)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        ID3D12ShaderReflectionConstantBuffer* cb =
            refl->GetConstantBufferByName("ShadowConstants");
        if (cb == nullptr)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        D3D12_SHADER_BUFFER_DESC buffer{};
        hr = cb->GetDesc(&buffer);
        if (FAILED(hr))
            return hr;
        // HLSL packs cbuffer members into 16-byte rows: the 64-byte
        // matrix fills 4 rows and the trailing float takes a fifth, so
        // reflection reports 80 bytes while only 68 are ever read. The
        // 17-DWORD root contract is unchanged; the variable offsets
        // below pin the accessed range.
        if (buffer.Size != kReflectedB0Bytes || buffer.Variables != 2)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        ID3D12ShaderReflectionVariable* transformVar =
            cb->GetVariableByName("wvp");
        ID3D12ShaderReflectionVariable* thresholdVar =
            cb->GetVariableByName("alphaRef");
        if (transformVar == nullptr || thresholdVar == nullptr)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        D3D12_SHADER_VARIABLE_DESC transformDesc{};
        D3D12_SHADER_VARIABLE_DESC thresholdDesc{};
        hr = transformVar->GetDesc(&transformDesc);
        if (FAILED(hr))
            return hr;
        hr = thresholdVar->GetDesc(&thresholdDesc);
        if (FAILED(hr))
            return hr;
        if (transformDesc.StartOffset != 0 || transformDesc.Size != 64 ||
            thresholdDesc.StartOffset != 64 || thresholdDesc.Size != 4)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        return S_OK;
    }

    // The current palette: 384 float4s, three rows per bone, packed with
    // no padding. Skinned vertex stages only.
    static HRESULT boundPalette(ID3D12ShaderReflection* refl)
    {
        if (refl == nullptr)
            return E_INVALIDARG;
        ID3D12ShaderReflectionConstantBuffer* cb =
            refl->GetConstantBufferByName("ModelPalette");
        if (cb == nullptr)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        D3D12_SHADER_BUFFER_DESC buffer{};
        HRESULT hr = cb->GetDesc(&buffer);
        if (FAILED(hr))
            return hr;
        if (buffer.Size != kReflectedPaletteBytes || buffer.Variables != 1)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        ID3D12ShaderReflectionVariable* rowsVar =
            cb->GetVariableByName("boneRows");
        if (rowsVar == nullptr)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        D3D12_SHADER_VARIABLE_DESC rowsDesc{};
        hr = rowsVar->GetDesc(&rowsDesc);
        if (FAILED(hr))
            return hr;
        if (rowsDesc.StartOffset != 0 ||
            rowsDesc.Size != kReflectedPaletteBytes)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        return S_OK;
    }

    // Vertex stages, each pinned to its used subset: the 68-byte b0
    // cbuffer always; the skinned stages add only the 6144-byte b1
    // palette cbuffer. Neither vertex stage samples, so no texture or
    // sampler may bind here on any variant.
    static HRESULT reflectVertex(
        ID3DBlob* code, unsigned influences, bool cutout)
    {
        if (code == nullptr)
            return E_INVALIDARG;
        if (influences > 4)
            return E_INVALIDARG;
        (void)cutout;
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection> refl;
        HRESULT hr = D3DReflect(code->GetBufferPointer(),
            code->GetBufferSize(), IID_PPV_ARGS(&refl));
        if (FAILED(hr) || !refl)
            return FAILED(hr) ? hr : E_FAIL;
        hr = boundCBuffer(refl.Get());
        if (FAILED(hr))
            return hr;
        D3D12_SHADER_DESC desc{};
        hr = refl->GetDesc(&desc);
        if (FAILED(hr))
            return hr;
        const UINT want = influences == 0 ? 1u : 2u;
        if (desc.BoundResources != want)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        if (influences == 0)
            return S_OK;
        hr = boundPalette(refl.Get());
        if (FAILED(hr))
            return hr;
        bool cbuffer = false;
        bool palette = false;
        for (UINT i = 0; i < desc.BoundResources; ++i)
        {
            D3D12_SHADER_INPUT_BIND_DESC bind{};
            hr = refl->GetResourceBindingDesc(i, &bind);
            if (FAILED(hr))
                return hr;
            if (bind.BindCount != 1 || bind.Space != 0)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            if (bind.Type == D3D_SIT_CBUFFER && bind.BindPoint == 0)
                cbuffer = true;
            else if (bind.Type == D3D_SIT_CBUFFER && bind.BindPoint == 1)
            {
                // ModelPalette: validated by name, size and offsets.
                palette = true;
            }
            else
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        if (!cbuffer || !palette)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        return S_OK;
    }

    // Cutout pixel stage: b0 cbuffer plus one t0 Texture2D and one s0.
    static HRESULT reflectPixel(ID3DBlob* code)
    {
        if (code == nullptr)
            return E_INVALIDARG;
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection> refl;
        HRESULT hr = D3DReflect(code->GetBufferPointer(),
            code->GetBufferSize(), IID_PPV_ARGS(&refl));
        if (FAILED(hr) || !refl)
            return FAILED(hr) ? hr : E_FAIL;
        hr = boundCBuffer(refl.Get());
        if (FAILED(hr))
            return hr;
        D3D12_SHADER_DESC desc{};
        hr = refl->GetDesc(&desc);
        if (FAILED(hr))
            return hr;
        if (desc.BoundResources != 3)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        bool cbuffer = false;
        bool texture = false;
        bool sampler = false;
        for (UINT i = 0; i < desc.BoundResources; ++i)
        {
            D3D12_SHADER_INPUT_BIND_DESC bind{};
            hr = refl->GetResourceBindingDesc(i, &bind);
            if (FAILED(hr))
                return hr;
            if (bind.BindCount != 1 || bind.Space != 0)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            if (bind.Type == D3D_SIT_CBUFFER && bind.BindPoint == 0)
                cbuffer = true;
            else if (bind.Type == D3D_SIT_TEXTURE &&
                bind.BindPoint == 0 &&
                bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D)
                texture = true;
            else if (bind.Type == D3D_SIT_SAMPLER && bind.BindPoint == 0)
                sampler = true;
            else
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        if (!cbuffer || !texture || !sampler)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        return S_OK;
    }

    HRESULT createRoot(ID3D12Device* device)
    {
        D3D12_DESCRIPTOR_RANGE albedoRange{};
        albedoRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        albedoRange.NumDescriptors = 1;
        albedoRange.BaseShaderRegister = 0;
        albedoRange.RegisterSpace = 0;
        albedoRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_ROOT_PARAMETER params[3]{};
        params[kRootWvp].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[kRootWvp].Constants.ShaderRegister = 0;
        params[kRootWvp].Constants.RegisterSpace = 0;
        params[kRootWvp].Constants.Num32BitValues = kTransformDwords;
        params[kRootWvp].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        params[kRootPalette].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[kRootPalette].Descriptor.ShaderRegister = 1;
        params[kRootPalette].Descriptor.RegisterSpace = 0;
        params[kRootPalette].ShaderVisibility =
            D3D12_SHADER_VISIBILITY_VERTEX;
        params[kTableAlbedo].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[kTableAlbedo].DescriptorTable.NumDescriptorRanges = 1;
        params[kTableAlbedo].DescriptorTable.pDescriptorRanges =
            &albedoRange;
        params[kTableAlbedo].ShaderVisibility =
            D3D12_SHADER_VISIBILITY_PIXEL;

        // Trilinear wrap, matching the R4 smp_linear state.
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        sampler.MipLODBias = 0.0f;
        sampler.MaxAnisotropy = 1;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK;
        sampler.MinLOD = 0.0f;
        sampler.MaxLOD = FLT_MAX;
        sampler.ShaderRegister = 0;
        sampler.RegisterSpace = 0;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        D3D12_VERSIONED_ROOT_SIGNATURE_DESC versioned{};
        versioned.Version = D3D_ROOT_SIGNATURE_VERSION_1_0;
        versioned.Desc_1_0.NumParameters = 3;
        versioned.Desc_1_0.pParameters = params;
        versioned.Desc_1_0.NumStaticSamplers = 1;
        versioned.Desc_1_0.pStaticSamplers = &sampler;
        versioned.Desc_1_0.Flags =
            D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;

        Microsoft::WRL::ComPtr<ID3DBlob> blob;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = D3D12SerializeVersionedRootSignature(&versioned,
            &blob, &errors);
        if (FAILED(hr) || !blob || blob->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        hr = device->CreateRootSignature(0, blob->GetBufferPointer(),
            blob->GetBufferSize(), IID_PPV_ARGS(&root_));
        if (FAILED(hr) || !root_)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    HRESULT createDepthOnly(ID3D12Device* device, ID3DBlob* vs,
        ID3DBlob* ps, unsigned influences, bool cutout,
        Microsoft::WRL::ComPtr<ID3D12PipelineState>* out)
    {
        if (device == nullptr || vs == nullptr || out == nullptr)
            return E_INVALIDARG;
        if (influences > 4)
            return E_INVALIDARG;
        if ((ps == nullptr) == cutout)
            return E_INVALIDARG;

        // One vertex slot, stride 44: POSITION at 0 always, TEXCOORD0
        // at 12 on cutout only, BLENDINDICES0/BLENDWEIGHT0 at 20/28 on
        // skinned variants only.
        D3D12_INPUT_ELEMENT_DESC layout[4]{};
        UINT elements = 0;
        layout[elements].SemanticName = "POSITION";
        layout[elements].SemanticIndex = 0;
        layout[elements].Format = DXGI_FORMAT_R32G32B32_FLOAT;
        layout[elements].InputSlot = 0;
        layout[elements].AlignedByteOffset = 0;
        layout[elements].InputSlotClass =
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
        ++elements;
        if (cutout)
        {
            layout[elements].SemanticName = "TEXCOORD";
            layout[elements].SemanticIndex = 0;
            layout[elements].Format = DXGI_FORMAT_R32G32_FLOAT;
            layout[elements].InputSlot = 0;
            layout[elements].AlignedByteOffset = 12;
            layout[elements].InputSlotClass =
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
            ++elements;
        }
        if (influences > 0)
        {
            layout[elements].SemanticName = "BLENDINDICES";
            layout[elements].SemanticIndex = 0;
            layout[elements].Format = DXGI_FORMAT_R16G16B16A16_UINT;
            layout[elements].InputSlot = 0;
            layout[elements].AlignedByteOffset = 20;
            layout[elements].InputSlotClass =
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
            ++elements;
        }
        if (influences > 0)
        {
            layout[elements].SemanticName = "BLENDWEIGHT";
            layout[elements].SemanticIndex = 0;
            layout[elements].Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
            layout[elements].InputSlot = 0;
            layout[elements].AlignedByteOffset = 28;
            layout[elements].InputSlotClass =
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
            ++elements;
        }

        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root_.Get();
        desc.VS.pShaderBytecode = vs->GetBufferPointer();
        desc.VS.BytecodeLength = vs->GetBufferSize();
        if (ps != nullptr)
        {
            desc.PS.pShaderBytecode = ps->GetBufferPointer();
            desc.PS.BytecodeLength = ps->GetBufferSize();
        }
        desc.BlendState.AlphaToCoverageEnable = FALSE;
        desc.BlendState.IndependentBlendEnable = FALSE;
        for (unsigned i = 0; i < 8; ++i)
        {
            desc.BlendState.RenderTarget[i].BlendEnable = FALSE;
            desc.BlendState.RenderTarget[i].LogicOpEnable = FALSE;
            desc.BlendState.RenderTarget[i].SrcBlend = D3D12_BLEND_ONE;
            desc.BlendState.RenderTarget[i].DestBlend = D3D12_BLEND_ZERO;
            desc.BlendState.RenderTarget[i].BlendOp = D3D12_BLEND_OP_ADD;
            desc.BlendState.RenderTarget[i].SrcBlendAlpha =
                D3D12_BLEND_ONE;
            desc.BlendState.RenderTarget[i].DestBlendAlpha =
                D3D12_BLEND_ZERO;
            desc.BlendState.RenderTarget[i].BlendOpAlpha =
                D3D12_BLEND_OP_ADD;
            desc.BlendState.RenderTarget[i].LogicOp =
                D3D12_LOGIC_OP_NOOP;
            desc.BlendState.RenderTarget[i].RenderTargetWriteMask =
                D3D12_COLOR_WRITE_ENABLE_ALL;
        }
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
        desc.RasterizerState.FrontCounterClockwise = FALSE;
        desc.RasterizerState.DepthBias = 0;
        desc.RasterizerState.DepthBiasClamp = 0.0f;
        desc.RasterizerState.SlopeScaledDepthBias = 0.0f;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.RasterizerState.MultisampleEnable = FALSE;
        desc.RasterizerState.AntialiasedLineEnable = FALSE;
        desc.RasterizerState.ForcedSampleCount = 0;
        desc.RasterizerState.ConservativeRaster =
            D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
        desc.DepthStencilState.DepthEnable = TRUE;
        desc.DepthStencilState.DepthWriteMask =
            D3D12_DEPTH_WRITE_MASK_ALL;
        desc.DepthStencilState.DepthFunc =
            D3D12_COMPARISON_FUNC_LESS_EQUAL;
        desc.DepthStencilState.StencilEnable = FALSE;
        desc.DepthStencilState.StencilReadMask = 0xff;
        desc.DepthStencilState.StencilWriteMask = 0xff;
        desc.DepthStencilState.FrontFace.StencilFailOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilDepthFailOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilPassOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilFunc =
            D3D12_COMPARISON_FUNC_ALWAYS;
        desc.DepthStencilState.BackFace = desc.DepthStencilState.FrontFace;
        desc.InputLayout.pInputElementDescs = layout;
        desc.InputLayout.NumElements = elements;
        desc.PrimitiveTopologyType =
            D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 0;
        desc.RTVFormats[0] = DXGI_FORMAT_UNKNOWN;
        desc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
        desc.SampleDesc.Count = 1;
        desc.SampleDesc.Quality = 0;
        desc.NodeMask = 0;
        desc.Flags = D3D12_PIPELINE_STATE_FLAG_NONE;

        const HRESULT hr = r5_shader::graphicsPipeline(device, &desc,
            IID_PPV_ARGS(&*out));
        if (FAILED(hr) || !*out)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    ID3D12Device* device_ = nullptr;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> psos_[5][2];
};

} // namespace r5::native
