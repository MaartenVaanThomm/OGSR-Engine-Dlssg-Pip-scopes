#pragma once

// r5_native_transparent_pipeline.h — N7 M4 native transparent PSOs.
//
// Standalone header-only unit, same contract style as
// r5_native_emissive_pipeline.h. Only the Windows SDK (d3d12.h,
// d3dcompiler.h), WRL and the C++ standard library are used, plus
// ../../Include/level_transparent_shader.h. C++20, NOMINMAX, namespace
// r5::native. CPU-side helpers only: no submits, no draws, no waits; no
// exceptions escape; no global state. Link d3d12.lib and d3dcompiler.lib.
//
// One TransparentPipeline owns one root signature and nine graphics PSOs,
// one per allowed (family, influence) pair: 1/0, 1/1, 2/0, 2/1, 3/0, 4/1,
// 5/0, 6/0 and 6/1. Depth is D32_FLOAT, LESS_EQUAL with writes disabled, no
// multisampling, triangle list, culling BACK with clockwise front faces
// (FrontCounterClockwise FALSE), depth clip on, zero depth bias, no stencil,
// all colour channels enabled. Families 1 and 4 blend SRC_ALPHA with ONE
// (additive); every other family blends SRC_ALPHA with INV_SRC_ALPHA; the
// alpha channel uses the same factors and ADD in all families. Families 1..5
// target R16G16B16A16_FLOAT, family 6 targets R8G8B8A8_UNORM. No jitter.
//
// Root signature (two static pixel samplers, no dynamic sampler in the pixel
// table beyond s0):
// * slot 0: root CBV b0 (TransparentConstants), visible to all stages;
// * slot 1: root CBV b1 (TransparentPalette, float4[384]), vertex stage only
//   (rigid variants never declare it);
// * slot 2: descriptor table with four contiguous pixel SRVs t0 base, t1
//   hemi, t2 lightmap (all Texture2D) and t3 environment (TextureCube);
// * slot 3: descriptor table with one pixel sampler s0 (the real level
//   sampler, bound by the backend). s1 (MIN_MAG_LINEAR_MIP_POINT clamp) and
//   s2 (trilinear wrap) are static pixel samplers.
//
// Input assembly:
// * Families 1..4 and 6, vertex slot 0 (stride 44, layout owned by the
//   caller): POSITION0 float3 at byte 0, TEXCOORD0 float2 at byte 12, and on
//   the one-bone PSOs BLENDINDICES0 uint16x4 at byte 20 (only joints.x is
//   read, with an implicit weight of 1); plus vertex slot 1 (stride 12):
//   NORMAL0 float3 at byte 0.
// * Family 5, single vertex slot 0 (stride 32): POSITION0 float3 at byte 0,
//   NORMAL0/TANGENT0/BINORMAL0 R8G8B8A8_UNORM at bytes 12/16/20,
//   TEXCOORD0/TEXCOORD1 R16G16_SINT short2 at bytes 24/28.
//
// HLSL is level_transparent_shader::source, compiled per family (plus once
// per influence count for the vertex stage) with strictness, O3 and warnings
// as errors. Every compiled stage is reflected before use and only its used
// subset may bind: reflection checks b0 size 336 and member offsets, b1 size
// 6144 on one-bone vertex stages, the per-family texture/sampler subsets,
// and the input layout widths. Any mismatch fails prepare(). Fail-closed: a
// prepare() on a different device is rejected with E_UNEXPECTED until
// reset(), and any failure releases every owned handle.
//
// Author - Muse Spark 1.3 (Meta MSL, T3 Code)

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "r5_native_sampler.h"
#include <windows.h>
#include <d3d12.h>
#include <d3d12shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cfloat>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../../Include/level_transparent_shader.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

class TransparentPipeline
{
public:
    TransparentPipeline() = default;
    TransparentPipeline(const TransparentPipeline&) = delete;
    TransparentPipeline& operator=(const TransparentPipeline&) = delete;
    TransparentPipeline(TransparentPipeline&&) noexcept = default;
    TransparentPipeline& operator=(TransparentPipeline&&) noexcept = default;
    ~TransparentPipeline() = default;

    // Root slot indices in the shared signature.
    static constexpr UINT kRootConstants = 0;
    static constexpr UINT kRootPalette = 1;
    static constexpr UINT kTableSrv = 2;
    static constexpr UINT kTableSampler = 3;

    // Contiguous pixel SRV table: t0 base, t1 hemi, t2 lightmap, t3 env cube.
    static constexpr UINT kSrvCount = 4;
    // Palette capacity: 384 float4s, three rows per bone, 128 bones.
    static constexpr UINT kPaletteRows = 384;
    static constexpr UINT kPaletteBones = 128;

    // Whether (family, influences) names a real PSO. Families 1..6 only;
    // lightmap (5) is rigid only, every model family takes 0..4 influences.
    static bool allowed(UINT family, UINT influences) noexcept
    {
        switch (family)
        {
        case 1:
            return influences <= 4u;
        case 2:
        case 3:
            return influences <= 4u;
        case 4:
            return influences <= 4u;
        case 5:
            return influences == 0u;
        case 8:
            return influences <= 4u;
        case 6:
        case 9:
        case 10:
        case 11:
        case 12:
        case 13:
        case 14:
            return influences <= 4u;
        case 15: // PDA screen: closed rigid (0), held device skinned (1..2)
            return influences <= 2u;
        default:
            return false;
        }
    }

    // Compiles the level_transparent_shader source for every allowed
    // (family, influence) vertex stage plus the six shared pixel stages,
    // reflects every stage, and creates the root signature and all nine
    // PSOs. Idempotent on the same device; a different device reports
    // E_UNEXPECTED and leaves the owned state untouched until reset(). Any
    // other failure releases every owned handle (root() and pso() read
    // null after).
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

        Microsoft::WRL::ComPtr<ID3DBlob> vs[16][2];
        for (UINT family = 1; family <= 15; ++family)
        {
            for (UINT influences = 0; influences < 2; ++influences)
            {
                if (!allowed(family, influences))
                    continue;
                char familyText[3]{};
                char influenceText[2]{};
                std::snprintf(familyText, sizeof(familyText), "%u", family);
                std::snprintf(
                    influenceText, sizeof(influenceText), "%u", influences);
                const D3D_SHADER_MACRO defines[] = {
                    {level_transparent_shader::familyDefine, familyText},
                    {level_transparent_shader::influencesDefine,
                        influenceText},
                    {nullptr, nullptr}};
                HRESULT hr = compileStage(
                    level_transparent_shader::source,
                    level_transparent_shader::vsEntry,
                    level_transparent_shader::vsProfile, defines, 2u,
                    &vs[family][influences]);
                if (FAILED(hr))
                    return fail(hr);
                hr = reflectVertex(
                    vs[family][influences].Get(), family, influences);
                if (FAILED(hr))
                    return fail(hr);
            }
        }

        Microsoft::WRL::ComPtr<ID3DBlob> ps[16];
        for (UINT family = 1; family <= 15; ++family)
        {
            if (family == 7u)
                continue;
            char familyText[3]{};
            std::snprintf(familyText, sizeof(familyText), "%u", family);
            const D3D_SHADER_MACRO defines[] = {
                {level_transparent_shader::familyDefine, familyText},
                {level_transparent_shader::influencesDefine, "0"},
                {nullptr, nullptr}};
            HRESULT hr = compileStage(level_transparent_shader::source,
                level_transparent_shader::psEntry,
                level_transparent_shader::psProfile, defines, 2u,
                &ps[family]);
            if (FAILED(hr))
                return fail(hr);
            hr = reflectPixel(ps[family].Get(), family);
            if (FAILED(hr))
                return fail(hr);
        }

        HRESULT hr = createRoot(device);
        if (FAILED(hr))
            return fail(hr);
        for (UINT family = 1; family <= 15; ++family)
        {
            for (UINT influences = 0; influences < 2; ++influences)
            {
                if (!allowed(family, influences))
                    continue;
                hr = createPso(device, vs[family][influences].Get(),
                    ps[family].Get(), family, influences,
                    &psos_[family][influences]);
                if (FAILED(hr))
                    return fail(hr);
            }
        }

        device_ = device;
        return S_OK;
    }

    // Releases every owned handle. Call only while the queue is idle for
    // this instance. Idempotent.
    void reset() noexcept
    {
        for (auto& pipeline : heat_)
            pipeline.Reset();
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

    // Returns the PSO for an allowed (family, influences) pair after a
    // successful prepare(), or null for any invalid pair or before prepare()
    // (family 1..6 with influences per allowed()).
    ID3D12PipelineState* pso(UINT family, UINT influences) const noexcept
    {
        // One skinned stage serves 1..4 influences.
        if (!allowed(family, influences) || family > 15u ||
            !root_)
            return nullptr;
        return psos_[family][influences != 0u ? 1u : 0u].Get();
    }

    HRESULT heatPso(UINT influences, ID3D12PipelineState*& result) {
        const UINT index = influences != 0 ? 1 : 0;
        auto& pipeline = heat_[index];
        if (!pipeline) {
            Microsoft::WRL::ComPtr<ID3DBlob> vs, ps;
            const D3D_SHADER_MACRO defs[] = {
                {level_transparent_shader::familyDefine,"8"},
                {level_transparent_shader::influencesDefine,influences ? "1" : "0"},
                {nullptr,nullptr}};
            HRESULT hr = compileStage(level_transparent_shader::source,level_transparent_shader::vsEntry,
                level_transparent_shader::vsProfile,defs,2,&vs);
            if (FAILED(hr)) return hr;
            hr = compileStage(level_transparent_shader::source,"PSHeat",level_transparent_shader::psProfile,defs,2,&ps);
            if (FAILED(hr)) return hr;
            hr = createPso(device_,vs.Get(),ps.Get(),8,influences ? 1 : 0,&pipeline,true);
            if (FAILED(hr)) return hr;
        }
        result = pipeline.Get();
        return S_OK;
    }
private:
    static constexpr UINT kReflectedB0Bytes = 416;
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
            defines, nullptr, entry, profile, flags, 0, out->GetAddressOf(),
            &errors);
        if (FAILED(hr) || !*out || (*out)->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    // b0 TransparentConstants: 336 reflected bytes, twelve members at the
    // exact offsets the CBV upload fills.
    static HRESULT boundConstants(ID3D12ShaderReflection* refl)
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
            refl->GetConstantBufferByName("TransparentConstants");
        if (cb == nullptr)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        D3D12_SHADER_BUFFER_DESC buffer{};
        hr = cb->GetDesc(&buffer);
        if (FAILED(hr))
            return hr;
        if (buffer.Size != kReflectedB0Bytes || buffer.Variables != 17)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        struct Expect
        {
            const char* name;
            UINT offset;
            UINT size;
        };
        const Expect expect[] = {
            {"viewProjection", 0, 64},
            {"ambient", 64, 16},
            {"hemi", 80, 16},
            {"sunDirection", 96, 16},
            {"sunColor", 112, 16},
            {"fogPlane", 128, 16},
            {"fogColor", 144, 16},
            {"flags", 160, 16},
            {"world", 176, 64},
            {"view", 240, 64},
            {"eyeTime", 304, 16},
            {"material", 320, 16},
            {"actorParams", 336, 16},
            {"affectParams", 352, 16},
            {"hudParams", 368, 16},
            {"hudDrops", 384, 16},
            {"screen", 400, 16},
        };
        for (const Expect& e : expect)
        {
            ID3D12ShaderReflectionVariable* var = cb->GetVariableByName(e.name);
            if (var == nullptr)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            D3D12_SHADER_VARIABLE_DESC varDesc{};
            hr = var->GetDesc(&varDesc);
            if (FAILED(hr))
                return hr;
            if (varDesc.StartOffset != e.offset || varDesc.Size != e.size)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        return S_OK;
    }

    // b1 TransparentPalette: float4 boneRows[384] packed with no padding,
    // one-bone vertex stages only.
    static HRESULT boundPalette(ID3D12ShaderReflection* refl)
    {
        if (refl == nullptr)
            return E_INVALIDARG;
        ID3D12ShaderReflectionConstantBuffer* cb =
            refl->GetConstantBufferByName("TransparentPalette");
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

    // Vertex stages, each pinned to its used subset: every variant binds b0;
    // one-bone variants add the b1 palette. No texture or sampler may bind.
    // Input widths: family 5 reads six level vertex fields; every other
    // family reads POSITION0, TEXCOORD0 and slot-1 NORMAL0, plus
    // BLENDINDICES0 on the one-bone variant.
    static HRESULT reflectVertex(ID3DBlob* code, UINT family, UINT influences)
    {
        if (code == nullptr || !allowed(family, influences))
            return E_INVALIDARG;
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection> refl;
        HRESULT hr = D3DReflect(code->GetBufferPointer(),
            code->GetBufferSize(), IID_PPV_ARGS(&refl));
        if (FAILED(hr) || !refl)
            return FAILED(hr) ? hr : E_FAIL;
        hr = boundConstants(refl.Get());
        if (FAILED(hr))
            return hr;
        D3D12_SHADER_DESC desc{};
        hr = refl->GetDesc(&desc);
        if (FAILED(hr))
            return hr;
        const bool skinned = influences == 1u;
        const UINT wantInputs = family == 5u ? 6u : (skinned ? 5u : 3u);
        if (family == 5u)
        {
            if (desc.InputParameters != wantInputs)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        else if (desc.InputParameters != wantInputs)
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        if (skinned)
        {
            if (desc.BoundResources != 2)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            hr = boundPalette(refl.Get());
            if (FAILED(hr))
                return hr;
        }
        else if (desc.BoundResources != 1)
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        bool constants = false;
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
                constants = true;
            else if (bind.Type == D3D_SIT_CBUFFER && bind.BindPoint == 1 &&
                skinned)
                palette = true;
            else
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        if (!constants || (skinned && !palette))
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        return S_OK;
    }

    // Pixel stage per family, pinned to its used texture/sampler subset.
    // b0 is required wherever the measured math reads it and merely allowed
    // where the stage optimizes it out; t0 is always required.
    static HRESULT reflectPixel(ID3DBlob* code, UINT family)
    {
        if (code == nullptr || family < 1u || family > 15u)
            return E_INVALIDARG;
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection> refl;
        HRESULT hr = D3DReflect(code->GetBufferPointer(),
            code->GetBufferSize(), IID_PPV_ARGS(&refl));
        if (FAILED(hr) || !refl)
            return FAILED(hr) ? hr : E_FAIL;
        D3D12_SHADER_DESC desc{};
        hr = refl->GetDesc(&desc);
        if (FAILED(hr))
            return hr;
        // Required 2D textures (t3, when used, is the environment cube).
        bool need2d[4]{};
        bool needCube = false;
        bool needS0 = false;
        bool needS1 = false;
        bool needS2 = false;
        switch (family)
        {
        case 1:
        case 3:
        case 4:
            need2d[0] = true;
            needS0 = true;
            break;
        case 2:
            need2d[0] = true;
            needCube = true;
            needS0 = true;
            needS1 = true;
            break;
        case 5:
            need2d[0] = need2d[1] = need2d[2] = true;
            needCube = true;
            needS0 = true;
            needS1 = true;
            break;
        case 6:
        case 9:
        case 10:
            need2d[0] = true;
            needS2 = true;
            break;
        case 8:
        case 11:
        case 12:
        case 14:
            need2d[0] = true;
            needS0 = true;
            break;
        case 15: // PDA screen: drops (t0) and the offscreen UI (t1)
            need2d[0] = need2d[1] = true;
            needS0 = true;
            break;
        case 13:
            need2d[0] = true;
            break;
        default:
            return E_INVALIDARG;
        }
        bool constants = false;
        bool seen2d[4]{};
        bool seenCube = false;
        bool seenS[3]{};
        for (UINT i = 0; i < desc.BoundResources; ++i)
        {
            D3D12_SHADER_INPUT_BIND_DESC bind{};
            hr = refl->GetResourceBindingDesc(i, &bind);
            if (FAILED(hr))
                return hr;
            if (bind.BindCount != 1 || bind.Space != 0)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            if (bind.Type == D3D_SIT_CBUFFER && bind.BindPoint == 0)
            {
                if (constants)
                    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
                constants = true;
                hr = boundConstants(refl.Get());
                if (FAILED(hr))
                    return hr;
            }
            else if (bind.Type == D3D_SIT_TEXTURE && bind.BindPoint <= 2 &&
                bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D)
            {
                if (seen2d[bind.BindPoint])
                    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
                seen2d[bind.BindPoint] = true;
            }
            else if (bind.Type == D3D_SIT_TEXTURE && bind.BindPoint == 3 &&
                bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE)
            {
                if (seenCube)
                    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
                seenCube = true;
            }
            else if (bind.Type == D3D_SIT_SAMPLER && bind.BindPoint <= 2)
            {
                if (seenS[bind.BindPoint])
                    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
                seenS[bind.BindPoint] = true;
            }
            else
            {
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            }
        }
        for (UINT t = 0; t < 4; ++t)
        {
            if (need2d[t] && !seen2d[t])
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            if (!need2d[t] && seen2d[t])
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        if (needCube != seenCube || needS0 != seenS[0] ||
            needS1 != seenS[1] || needS2 != seenS[2])
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        return S_OK;
    }

    // Builds and serializes the 4-slot signature with the s1/s2 static pixel
    // samplers. Split out so the CPU-side description can be checked without
    // a device.
    static HRESULT serializeRoot(ID3DBlob** blob)
    {
        if (blob == nullptr)
            return E_INVALIDARG;
        D3D12_DESCRIPTOR_RANGE srvRange{};
        srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRange.NumDescriptors = kSrvCount;
        srvRange.BaseShaderRegister = 0;
        srvRange.RegisterSpace = 0;
        srvRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_DESCRIPTOR_RANGE samplerRange{};
        samplerRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
        samplerRange.NumDescriptors = 1;
        samplerRange.BaseShaderRegister = 0;
        samplerRange.RegisterSpace = 0;
        samplerRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_ROOT_PARAMETER params[4]{};
        params[kRootConstants].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[kRootConstants].Descriptor.ShaderRegister = 0;
        params[kRootConstants].Descriptor.RegisterSpace = 0;
        params[kRootConstants].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        params[kRootPalette].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[kRootPalette].Descriptor.ShaderRegister = 1;
        params[kRootPalette].Descriptor.RegisterSpace = 0;
        params[kRootPalette].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        params[kTableSrv].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[kTableSrv].DescriptorTable.NumDescriptorRanges = 1;
        params[kTableSrv].DescriptorTable.pDescriptorRanges = &srvRange;
        params[kTableSrv].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[kTableSampler].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[kTableSampler].DescriptorTable.NumDescriptorRanges = 1;
        params[kTableSampler].DescriptorTable.pDescriptorRanges =
            &samplerRange;
        params[kTableSampler].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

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
            statics[i].RegisterSpace = 0;
            statics[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        }
        statics[0].Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        statics[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        statics[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        statics[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        statics[0].ShaderRegister = 1;
        statics[1].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        statics[1].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        statics[1].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        statics[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        statics[1].ShaderRegister = 2;

        D3D12_VERSIONED_ROOT_SIGNATURE_DESC versioned{};
        versioned.Version = D3D_ROOT_SIGNATURE_VERSION_1_0;
        versioned.Desc_1_0.NumParameters = 4;
        versioned.Desc_1_0.pParameters = params;
        versioned.Desc_1_0.NumStaticSamplers = 2;
        versioned.Desc_1_0.pStaticSamplers = statics;
        versioned.Desc_1_0.Flags =
            D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;

        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = D3D12SerializeVersionedRootSignature(&versioned, blob,
            &errors);
        if (FAILED(hr) || !*blob || (*blob)->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    HRESULT createRoot(ID3D12Device* device)
    {
        Microsoft::WRL::ComPtr<ID3DBlob> blob;
        HRESULT hr = serializeRoot(&blob);
        if (FAILED(hr))
            return hr;
        hr = device->CreateRootSignature(0, blob->GetBufferPointer(),
            blob->GetBufferSize(), IID_PPV_ARGS(&root_));
        if (FAILED(hr) || !root_)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    // Input layout per allowed pair. Families 1..4 and 6: POSITION0 and
    // TEXCOORD0 in slot 0 (plus BLENDINDICES0 uint16x4 on the one-bone
    // variant) with NORMAL0 float3 in slot 1. Family 5: one slot with
    // POSITION0, NORMAL0/TANGENT0/BINORMAL0 and two short2 TEXCOORDs.
    static HRESULT buildLayout(UINT family, UINT influences,
        D3D12_INPUT_ELEMENT_DESC (&layout)[7], UINT& count)
    {
        if (!allowed(family, influences))
            return E_INVALIDARG;
        count = 0;
        if (family == 5u)
        {
            layout[count++] = D3D12_INPUT_ELEMENT_DESC{"POSITION", 0,
                DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
            layout[count++] = D3D12_INPUT_ELEMENT_DESC{"NORMAL", 0,
                DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
            layout[count++] = D3D12_INPUT_ELEMENT_DESC{"TANGENT", 0,
                DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
            layout[count++] = D3D12_INPUT_ELEMENT_DESC{"BINORMAL", 0,
                DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
            layout[count++] = D3D12_INPUT_ELEMENT_DESC{"TEXCOORD", 0,
                DXGI_FORMAT_R16G16_SINT, 0, 24,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
            layout[count++] = D3D12_INPUT_ELEMENT_DESC{"TEXCOORD", 1,
                DXGI_FORMAT_R16G16_SINT, 0, 28,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
            return S_OK;
        }
        layout[count++] = D3D12_INPUT_ELEMENT_DESC{"POSITION", 0,
            DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
        layout[count++] = D3D12_INPUT_ELEMENT_DESC{"TEXCOORD", 0,
            DXGI_FORMAT_R32G32_FLOAT, 0, 12,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
        if (influences == 1u)
        {
            layout[count++] = D3D12_INPUT_ELEMENT_DESC{"BLENDINDICES", 0,
                DXGI_FORMAT_R16G16B16A16_UINT, 0, 20,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
            layout[count++] = D3D12_INPUT_ELEMENT_DESC{"BLENDWEIGHT", 0,
                DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 28,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
        }
        layout[count++] = D3D12_INPUT_ELEMENT_DESC{"NORMAL", 0,
            DXGI_FORMAT_R32G32B32_FLOAT, 1, 0,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
        return S_OK;
    }

    // Fills the complete PSO description. Families 1 and 4 use additive
    // blending; the rest use source-alpha blending with the same factors on
    // the alpha channel. Families 1..5 target FP16 RGBA, family 6 UNORM
    // RGBA. Caller owns layout storage.
    static HRESULT fillDesc(D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc,
        ID3D12RootSignature* root, ID3DBlob* vs, ID3DBlob* ps,
        const D3D12_INPUT_ELEMENT_DESC* layout, UINT elements, UINT family)
    {
        if (root == nullptr || vs == nullptr || ps == nullptr ||
            layout == nullptr || elements == 0 || family < 1u || family > 15u)
            return E_INVALIDARG;
        desc = D3D12_GRAPHICS_PIPELINE_STATE_DESC{};
        desc.pRootSignature = root;
        desc.VS.pShaderBytecode = vs->GetBufferPointer();
        desc.VS.BytecodeLength = vs->GetBufferSize();
        desc.PS.pShaderBytecode = ps->GetBufferPointer();
        desc.PS.BytecodeLength = ps->GetBufferSize();
        desc.BlendState.AlphaToCoverageEnable = FALSE;
        desc.BlendState.IndependentBlendEnable = FALSE;
        for (unsigned i = 0; i < 8; ++i)
        {
            desc.BlendState.RenderTarget[i].BlendEnable = FALSE;
            desc.BlendState.RenderTarget[i].LogicOpEnable = FALSE;
            desc.BlendState.RenderTarget[i].SrcBlend = D3D12_BLEND_ONE;
            desc.BlendState.RenderTarget[i].DestBlend = D3D12_BLEND_ZERO;
            desc.BlendState.RenderTarget[i].BlendOp = D3D12_BLEND_OP_ADD;
            desc.BlendState.RenderTarget[i].SrcBlendAlpha = D3D12_BLEND_ONE;
            desc.BlendState.RenderTarget[i].DestBlendAlpha = D3D12_BLEND_ZERO;
            desc.BlendState.RenderTarget[i].BlendOpAlpha = D3D12_BLEND_OP_ADD;
            desc.BlendState.RenderTarget[i].LogicOp = D3D12_LOGIC_OP_NOOP;
            desc.BlendState.RenderTarget[i].RenderTargetWriteMask =
                D3D12_COLOR_WRITE_ENABLE_ALL;
        }
        D3D12_RENDER_TARGET_BLEND_DESC& blend =
            desc.BlendState.RenderTarget[0];
        blend.BlendEnable = TRUE;
        blend.BlendOp = D3D12_BLEND_OP_ADD;
        blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        blend.SrcBlendAlpha = D3D12_BLEND_SRC_ALPHA;
        if (family == 1u || family == 4u || family == 11u || family == 14u)
        {
            blend.DestBlend = D3D12_BLEND_ONE;
            blend.DestBlendAlpha = D3D12_BLEND_ONE;
        }
        else
        {
            blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
            blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        }
        if (family == 9u)
            blend.SrcBlend = D3D12_BLEND_SRC_COLOR; // R4 l_special of the distort models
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
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        desc.DepthStencilState.StencilEnable = FALSE;
        desc.DepthStencilState.StencilReadMask = 0xff;
        desc.DepthStencilState.StencilWriteMask = 0xff;
        desc.DepthStencilState.FrontFace.StencilFailOp = D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilDepthFailOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilPassOp = D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilFunc =
            D3D12_COMPARISON_FUNC_ALWAYS;
        desc.DepthStencilState.BackFace = desc.DepthStencilState.FrontFace;
        desc.InputLayout.pInputElementDescs = layout;
        desc.InputLayout.NumElements = elements;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = family == 6u || family == 9u || family == 10u ? DXGI_FORMAT_R8G8B8A8_UNORM
                                          : DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.SampleDesc.Quality = 0;
        desc.NodeMask = 0;
        desc.Flags = D3D12_PIPELINE_STATE_FLAG_NONE;
        return S_OK;
    }

    HRESULT createPso(ID3D12Device* device, ID3DBlob* vs, ID3DBlob* ps,
        UINT family, UINT influences,
        Microsoft::WRL::ComPtr<ID3D12PipelineState>* out, bool thermal = false)
    {
        if (device == nullptr || vs == nullptr || ps == nullptr ||
            out == nullptr || !allowed(family, influences))
            return E_INVALIDARG;
        D3D12_INPUT_ELEMENT_DESC layout[7]{};
        UINT elements = 0;
        HRESULT hr = buildLayout(family, influences, layout, elements);
        if (FAILED(hr))
            return hr;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        hr = fillDesc(desc, root_.Get(), vs, ps, layout, elements, family);
        if (FAILED(hr))
            return hr;
        if (thermal) {
            desc.NumRenderTargets = 2;
            desc.RTVFormats[1] = DXGI_FORMAT_R8G8B8A8_UNORM;
        }
        hr = r5_shader::graphicsPipeline(device, &desc,
            IID_PPV_ARGS(out->ReleaseAndGetAddressOf()));
        if (FAILED(hr) || !*out)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    ID3D12Device* device_ = nullptr;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> heat_[2];
    Microsoft::WRL::ComPtr<ID3D12PipelineState> psos_[16][2];
};

} // namespace r5::native
