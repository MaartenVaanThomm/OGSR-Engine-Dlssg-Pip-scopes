#pragma once

// r5_native_shadow_tree_pipeline.h — N7 M2 C tree sun-shadow depth PSOs.
//
// Standalone header-only unit. No PCH, no engine includes beyond
// ../../Include/level_shadow.h (TreeMode) and
// ../../Include/level_shadow_tree_shader.h — only the Windows SDK
// (d3d12.h, d3dcompiler.h), WRL and the C++ standard library. C++20,
// NOMINMAX, namespace r5::native. CPU-side helpers only: no submits,
// no draws, no waits; no exceptions escape; no global state. Link
// d3d12.lib (root-signature serialization, PSO creation) and
// d3dcompiler.lib (D3DCompile, D3DReflect).
//
// One ShadowTreePipeline owns one root signature and three depth-only
// PSOs over the D24_UNORM_S8_UINT shadow maps from
// r5_native_shadow_targets.h, selected by level_shadow::TreeMode:
// Trunk (wind, opaque), Still (no wind, opaque) and Branch
// (wind plus alpha test against the stage-0 albedo). All PSOs share one
// signature matching the ShadowPass tree record contract:
//
// * slot 0: 17 root DWORDs for register b0, visible to all stages
//   (16 row-major transform words, then the alpha threshold);
// * slot 1: pixel descriptor table with a single t0 Texture2D SRV
//   (stage-0 albedo; opaque tree shaders declare no table bindings);
// * slot 2: 12 root DWORDs for register b1, visible to the vertex
//   stage only (raw wind angle/velocity, animation clock, setup);
//   the shader derives direction and clamped speed itself, so the
//   recorder uploads raw words and never precomputes vectors;
// * slot 3: vertex descriptor table with a single t1 Texture2D SRV
//   (wind flow map);
// * one static s0 sampler, visible to all stages: linear min/mag/mip,
//   wrap, bias 0. It serves both the wind flow sampling and the albedo
//   alpha test, matching the R4 smp_linear2 and smp_linear states,
//   which carry identical wrap/trilinear words.
//
// Per-draw input assemblage: vertex slot 0 carries float3 POSITION0 at
// byte 0 plus the signed short4 TEXCOORD0 at byte 24 (stride 32);
// instance slot 1 carries the four float4 instance rows as
// TEXCOORD1..4 at bytes 0/16/32/48 with step rate 1 (stride 64).
// Hull/domain/geometry stages are denied at the signature level and
// absent from every PSO; depth clip is enabled, depth bias is zero,
// depth tests LESS_EQUAL with writes ALL, stencil is disabled, culling
// is BACK with clockwise front faces on every tree mode (the R4 tree
// blender leaves culling at its default), and blending/rasterizer
// state is otherwise default.
//
// HLSL is the level_shadow_tree text (entries VSMain/PSMain, SM5,
// strict + O3, warnings as errors), compiled once per variant with the
// variant define from the shader header; every compiled stage is
// reflected before use and only its used subset may bind, so a binding
// drift fails prepare() instead of drawing wrong. Fail-closed: a
// prepare() on a different device is rejected until reset(), and any
// failure releases every owned handle.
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

#include "../../Include/level_shadow.h"
#include "../../Include/level_shadow_tree_shader.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

class ShadowTreePipeline
{
public:
    ShadowTreePipeline() = default;
    ShadowTreePipeline(const ShadowTreePipeline&) = delete;
    ShadowTreePipeline& operator=(const ShadowTreePipeline&) = delete;
    ShadowTreePipeline(ShadowTreePipeline&&) noexcept = default;
    ShadowTreePipeline& operator=(ShadowTreePipeline&&) noexcept = default;
    ~ShadowTreePipeline() = default;

    // Compiles the level_shadow_tree sources for all three modes,
    // reflects the used subset of every stage, and creates the root
    // signature plus all three PSOs. Idempotent on the same device; a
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

        Microsoft::WRL::ComPtr<ID3DBlob> trunkVS;
        Microsoft::WRL::ComPtr<ID3DBlob> stillVS;
        Microsoft::WRL::ComPtr<ID3DBlob> branchVS;
        Microsoft::WRL::ComPtr<ID3DBlob> branchPS;
        HRESULT hr = compileStage(level_shadow_tree::source,
            level_shadow_tree::vsEntry, level_shadow_tree::vsProfile,
            nullptr, &trunkVS);
        if (FAILED(hr))
            return fail(hr);
        const D3D_SHADER_MACRO stillMacro[] = {
            {level_shadow_tree::stillDefine, "1"}, {nullptr, nullptr}};
        hr = compileStage(level_shadow_tree::source,
            level_shadow_tree::vsEntry, level_shadow_tree::vsProfile,
            stillMacro, &stillVS);
        if (FAILED(hr))
            return fail(hr);
        const D3D_SHADER_MACRO branchMacro[] = {
            {level_shadow_tree::branchDefine, "1"}, {nullptr, nullptr}};
        hr = compileStage(level_shadow_tree::source,
            level_shadow_tree::vsEntry, level_shadow_tree::vsProfile,
            branchMacro, &branchVS);
        if (FAILED(hr))
            return fail(hr);
        hr = compileStage(level_shadow_tree::source,
            level_shadow_tree::psEntry, level_shadow_tree::psProfile,
            branchMacro, &branchPS);
        if (FAILED(hr))
            return fail(hr);

        hr = reflectVertex(trunkVS.Get(),
            level_shadow::TreeMode::Trunk);
        if (FAILED(hr))
            return fail(hr);
        hr = reflectVertex(stillVS.Get(),
            level_shadow::TreeMode::Still);
        if (FAILED(hr))
            return fail(hr);
        hr = reflectVertex(branchVS.Get(),
            level_shadow::TreeMode::Branch);
        if (FAILED(hr))
            return fail(hr);
        hr = reflectPixel(branchPS.Get());
        if (FAILED(hr))
            return fail(hr);

        hr = createRoot(device);
        if (FAILED(hr))
            return fail(hr);
        hr = createDepthOnly(device, trunkVS.Get(), nullptr,
            level_shadow::TreeMode::Trunk, &psos_[0]);
        if (FAILED(hr))
            return fail(hr);
        hr = createDepthOnly(device, stillVS.Get(), nullptr,
            level_shadow::TreeMode::Still, &psos_[1]);
        if (FAILED(hr))
            return fail(hr);
        hr = createDepthOnly(device, branchVS.Get(), branchPS.Get(),
            level_shadow::TreeMode::Branch, &psos_[2]);
        if (FAILED(hr))
            return fail(hr);

        device_ = device;
        return S_OK;
    }

    // Releases every owned handle. Call only while the queue is idle
    // for this instance. Idempotent.
    void reset() noexcept
    {
        for (auto& pso : psos_)
            pso.Reset();
        root_.Reset();
        device_ = nullptr;
    }

    ID3D12RootSignature* root() const noexcept
    {
        return root_.Get();
    }

    // Trunk, Still and Branch select the matching PSO; anything else
    // (or an unprepared pipeline) reads null.
    ID3D12PipelineState* pso(level_shadow::TreeMode kind) const noexcept
    {
        if (!root_)
            return nullptr;
        if (kind == level_shadow::TreeMode::Trunk)
            return psos_[0].Get();
        if (kind == level_shadow::TreeMode::Still)
            return psos_[1].Get();
        if (kind == level_shadow::TreeMode::Branch)
            return psos_[2].Get();
        return nullptr;
    }

private:
    static constexpr UINT kTransformDwords = 17;
    static constexpr UINT kWindDwords = 12;
    static constexpr UINT kReflectedB0Bytes = 80;
    static constexpr UINT kReflectedWindBytes = 48;

    HRESULT fail(HRESULT hr) noexcept
    {
        reset();
        return FAILED(hr) ? hr : E_FAIL;
    }

    static HRESULT compileStage(const char* source, const char* entry,
        const char* profile, const D3D_SHADER_MACRO* defines,
        Microsoft::WRL::ComPtr<ID3DBlob>* out)
    {
        if (source == nullptr || entry == nullptr || profile == nullptr ||
            out == nullptr)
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
            cb->GetVariableByName("transform");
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

    // Three float4s, 48 bytes, packed with no padding: raw wind
    // angle/velocity, animation clock, setup quadruple.
    static HRESULT boundWind(ID3D12ShaderReflection* refl)
    {
        if (refl == nullptr)
            return E_INVALIDARG;
        ID3D12ShaderReflectionConstantBuffer* cb =
            refl->GetConstantBufferByName("TreeWind");
        if (cb == nullptr)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        D3D12_SHADER_BUFFER_DESC buffer{};
        HRESULT hr = cb->GetDesc(&buffer);
        if (FAILED(hr))
            return hr;
        if (buffer.Size != kReflectedWindBytes || buffer.Variables != 3)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        ID3D12ShaderReflectionVariable* dirVar =
            cb->GetVariableByName("windAngleVel");
        ID3D12ShaderReflectionVariable* animVar =
            cb->GetVariableByName("windAnim");
        ID3D12ShaderReflectionVariable* setupVar =
            cb->GetVariableByName("windSetup");
        if (dirVar == nullptr || animVar == nullptr || setupVar == nullptr)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        D3D12_SHADER_VARIABLE_DESC dirDesc{};
        D3D12_SHADER_VARIABLE_DESC animDesc{};
        D3D12_SHADER_VARIABLE_DESC setupDesc{};
        hr = dirVar->GetDesc(&dirDesc);
        if (FAILED(hr))
            return hr;
        hr = animVar->GetDesc(&animDesc);
        if (FAILED(hr))
            return hr;
        hr = setupVar->GetDesc(&setupDesc);
        if (FAILED(hr))
            return hr;
        if (dirDesc.StartOffset != 0 || dirDesc.Size != 16 ||
            animDesc.StartOffset != 16 || animDesc.Size != 16 ||
            setupDesc.StartOffset != 32 || setupDesc.Size != 16)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        return S_OK;
    }

    // Vertex stages, each pinned to its used subset: the 68-byte b0
    // cbuffer always; the trunk stage adds only the 48-byte b1 cbuffer
    // (sway math, no flow sampling); the branch stage adds one t1
    // Texture2D and one s0 sampler on top. The still stage declares no
    // wind bindings, so its used subset is b0 alone.
    static HRESULT reflectVertex(ID3DBlob* code,
        level_shadow::TreeMode kind)
    {
        if (code == nullptr)
            return E_INVALIDARG;
        if (kind != level_shadow::TreeMode::Trunk &&
            kind != level_shadow::TreeMode::Still &&
            kind != level_shadow::TreeMode::Branch)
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
        const UINT want = kind == level_shadow::TreeMode::Still ? 1u
            : kind == level_shadow::TreeMode::Trunk ? 2u : 4u;
        if (desc.BoundResources != want)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        if (kind == level_shadow::TreeMode::Still)
            return S_OK;
        hr = boundWind(refl.Get());
        if (FAILED(hr))
            return hr;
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
            else if (bind.Type == D3D_SIT_CBUFFER && bind.BindPoint == 1)
            {
                // TreeWind: validated by name, size and offsets above.
            }
            else if (bind.Type == D3D_SIT_TEXTURE &&
                bind.BindPoint == 1 &&
                bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D)
                texture = true;
            else if (bind.Type == D3D_SIT_SAMPLER && bind.BindPoint == 0)
                sampler = true;
            else
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        if (!cbuffer)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        if (kind == level_shadow::TreeMode::Branch &&
            (!texture || !sampler))
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        if (kind == level_shadow::TreeMode::Trunk && (texture || sampler))
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        return S_OK;
    }

    // Branch pixel stage: b0 cbuffer plus one t0 Texture2D and one s0.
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

        D3D12_DESCRIPTOR_RANGE windRange{};
        windRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        windRange.NumDescriptors = 1;
        windRange.BaseShaderRegister = 1;
        windRange.RegisterSpace = 0;
        windRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_ROOT_PARAMETER params[4]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.ShaderRegister = 0;
        params[0].Constants.RegisterSpace = 0;
        params[0].Constants.Num32BitValues = kTransformDwords;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable.NumDescriptorRanges = 1;
        params[1].DescriptorTable.pDescriptorRanges = &albedoRange;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[2].Constants.ShaderRegister = 1;
        params[2].Constants.RegisterSpace = 0;
        params[2].Constants.Num32BitValues = kWindDwords;
        params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[3].DescriptorTable.NumDescriptorRanges = 1;
        params[3].DescriptorTable.pDescriptorRanges = &windRange;
        params[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;

        // One wrap/trilinear sampler shared by the wind flow sampling
        // and the albedo alpha test: the R4 smp_linear2 and smp_linear
        // states carry identical words.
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
        versioned.Desc_1_0.NumParameters = 4;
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
        ID3DBlob* ps, level_shadow::TreeMode kind,
        Microsoft::WRL::ComPtr<ID3D12PipelineState>* out)
    {
        if (device == nullptr || vs == nullptr || out == nullptr)
            return E_INVALIDARG;
        const bool branch = kind == level_shadow::TreeMode::Branch;
        if (!branch && (kind != level_shadow::TreeMode::Trunk &&
                        kind != level_shadow::TreeMode::Still))
            return E_INVALIDARG;
        if ((ps == nullptr) != (!branch))
            return E_INVALIDARG;

        D3D12_INPUT_ELEMENT_DESC layout[6]{};
        layout[0].SemanticName = "POSITION";
        layout[0].SemanticIndex = 0;
        layout[0].Format = DXGI_FORMAT_R32G32B32_FLOAT;
        layout[0].InputSlot = 0;
        layout[0].AlignedByteOffset = 0;
        layout[0].InputSlotClass =
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
        layout[1].SemanticName = "TEXCOORD";
        layout[1].SemanticIndex = 0;
        layout[1].Format = DXGI_FORMAT_R16G16B16A16_SINT;
        layout[1].InputSlot = 0;
        layout[1].AlignedByteOffset = 24;
        layout[1].InputSlotClass =
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
        for (unsigned i = 0; i < 4; ++i)
        {
            layout[2 + i].SemanticName = "TEXCOORD";
            layout[2 + i].SemanticIndex = 1 + i;
            layout[2 + i].Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
            layout[2 + i].InputSlot = 1;
            layout[2 + i].AlignedByteOffset = 16 * i;
            layout[2 + i].InputSlotClass =
                D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA;
            layout[2 + i].InstanceDataStepRate = 1;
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
        desc.InputLayout.NumElements = 6;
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
    Microsoft::WRL::ComPtr<ID3D12PipelineState> psos_[3];
};

} // namespace r5::native
