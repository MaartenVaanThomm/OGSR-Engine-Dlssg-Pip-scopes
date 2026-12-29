#pragma once

// r5_native_emissive_pipeline.h — N7 M4 native emissive / lamp deferred PSOs.
//
// Standalone header-only unit, same contract style as
// r5_native_shadow_model_pipeline.h. Only the Windows SDK (d3d12.h,
// d3dcompiler.h), WRL and the C++ standard library are used, plus
// ../../Include/level_emissive_shader.h. C++20, NOMINMAX, namespace
// r5::native. CPU-side helpers only: no submits, no draws, no waits; no
// exceptions escape; no global state. Link d3d12.lib and d3dcompiler.lib.
//
// One EmissivePipeline owns one root signature and twelve graphics PSOs
// (four more for the elite detector pixel stage, PSDetector):
// rigid or skinned (1..4 influences), red (models_light_red, writes RGB only)
// or not, by bloom flag false (render
// target R16G16B16A16_FLOAT) or true (R8G8B8A8_UNORM). Depth is D32_FLOAT,
// LESS_EQUAL with writes disabled, no blending, all colour writes enabled,
// triangle list, culling BACK with clockwise front faces (FrontCounterClockwise
// FALSE), depth clip on, zero depth bias, no stencil, no multisampling.
//
// Root signature (no static samplers):
// * slot 0: 34 root DWORDs for b0 (EmissiveConstants), visible to all
//   stages: row-major world, row-major vp, uint mode, float affects;
// * slot 1: root CBV b1 (EmissivePalette, float4[384]), vertex stage only;
//   the rigid stage never declares it;
// * slot 2: descriptor table with one t0 Texture2D SRV, pixel stage only;
// * slot 3: descriptor table with one s0 sampler, pixel stage only. The
//   sampler is bound to the existing level sampler by the backend;
// * slot 4: root CBV b2 (DetectorConstants), pixel stage only;
// * slot 5: descriptor table with one t1 Texture2D SRV, pixel stage only.
//   Slots 4 and 5 are read by the detector PSOs only (Claude Sonnet 5.6).
//
// Input assembly, vertex slot 0 (stride 44, layout owned by the caller):
// POSITION0 float3 at byte 0, TEXCOORD0 float2 at byte 12, and on the
// skinned PSOs BLENDINDICES0 uint16x4 at byte 20 and BLENDWEIGHT0 float4 at
// byte 28. The skinned stage sums four weighted bones.
//
// HLSL is level_emissive_shader::source, compiled with strictness, O3 and
// warnings as errors. Every compiled stage is reflected before use and only
// its used subset may bind; reflection checks b0 size 144 and member offsets,
// b1 size 6144, and the used resource bindings. Any mismatch fails prepare().
// Fail-closed: a prepare() on a different device is rejected with E_UNEXPECTED
// until reset(), and any failure releases every owned handle.
//
// Author: Claude Haiku 5.5 (Anthropic, T3 Code)

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <d3d12shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cfloat>
#include <cstdint>
#include <cstring>

#include "../../Include/level_emissive.h"
#include "../../Include/level_emissive_shader.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

class EmissivePipeline
{
public:
    EmissivePipeline() = default;
    EmissivePipeline(const EmissivePipeline&) = delete;
    EmissivePipeline& operator=(const EmissivePipeline&) = delete;
    EmissivePipeline(EmissivePipeline&&) noexcept = default;
    EmissivePipeline& operator=(EmissivePipeline&&) noexcept = default;
    ~EmissivePipeline() = default;

    // Root slot indices in the shared signature.
    static constexpr UINT kRootConstants = 0;
    static constexpr UINT kRootPalette = 1;
    static constexpr UINT kTableAlbedo = 2;
    static constexpr UINT kTableSampler = 3;
    static constexpr UINT kRootDetector = 4;
    static constexpr UINT kTableNumbers = 5;

    // b0 root DWORDs: world (16), vp (16), mode (1), affects (1).
    static constexpr UINT kConstantDwords = 34;
    // Palette capacity: 384 float4s, three rows per bone, 128 bones.
    static constexpr UINT kPaletteRows = 384;
    static constexpr UINT kPaletteBones = 128;

    // Compiles the level_emissive_shader source for the rigid and one-bone
    // vertex stages plus the shared pixel stage, reflects every stage, and
    // creates the root signature and all eight PSOs. Idempotent on the same
    // device; a different device reports E_UNEXPECTED and leaves the owned
    // state untouched until reset(). Any other failure releases every owned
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

        Microsoft::WRL::ComPtr<ID3DBlob> vs[2];
        for (unsigned influences = 0; influences < 2; ++influences)
        {
            const D3D_SHADER_MACRO defines[] = {
                {level_emissive_shader::influencesDefine,
                    influences == 0u ? "0" : "1"},
                {nullptr, nullptr}};
            HRESULT hr = compileStage(level_emissive_shader::source,
                level_emissive_shader::vsEntry,
                level_emissive_shader::vsProfile, defines, 1u, &vs[influences]);
            if (FAILED(hr))
                return fail(hr);
            hr = reflectVertex(vs[influences].Get(), influences);
            if (FAILED(hr))
                return fail(hr);
        }

        Microsoft::WRL::ComPtr<ID3DBlob> ps;
        {
            const D3D_SHADER_MACRO defines[] = {{nullptr, nullptr}};
            HRESULT hr = compileStage(level_emissive_shader::source,
                level_emissive_shader::psEntry,
                level_emissive_shader::psProfile, defines, 0u, &ps);
            if (FAILED(hr))
                return fail(hr);
            hr = reflectPixel(ps.Get());
            if (FAILED(hr))
                return fail(hr);
        }

        Microsoft::WRL::ComPtr<ID3DBlob> detectorPs;
        {
            const D3D_SHADER_MACRO defines[] = {{nullptr, nullptr}};
            HRESULT hr = compileStage(level_emissive_shader::source,
                level_emissive_shader::psDetectorEntry,
                level_emissive_shader::psProfile, defines, 0u, &detectorPs);
            if (FAILED(hr))
                return fail(hr);
            hr = reflectDetector(detectorPs.Get());
            if (FAILED(hr))
                return fail(hr);
        }

        HRESULT hr = createRoot(device);
        if (FAILED(hr))
            return fail(hr);
        for (unsigned influences = 0; influences < 2; ++influences)
        {
            for (unsigned bloom = 0; bloom < 2; ++bloom)
            {
                for (unsigned red = 0; red < 2; ++red)
                {
                    hr = createPso(device, vs[influences].Get(), ps.Get(),
                        influences, bloom != 0u, red != 0u,
                        &psos_[influences][bloom][red]);
                    if (FAILED(hr))
                        return fail(hr);
                }
                hr = createPso(device, vs[influences].Get(), detectorPs.Get(),
                    influences, bloom != 0u, false, &detectorPsos_[influences][bloom]);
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
        for (auto& row : psos_)
            for (auto& pair : row)
                for (auto& pso : pair)
                    pso.Reset();
        for (auto& pair : detectorPsos_)
            for (auto& pso : pair)
                pso.Reset();
        root_.Reset();
        device_ = nullptr;
    }

    ID3D12RootSignature* root() const noexcept
    {
        return root_.Get();
    }

    // influences 0 (rigid) or 1..4 (one skinned stage); bloom false selects the
    // R16G16B16A16_FLOAT target, true selects R8G8B8A8_UNORM; red keeps alpha
    // (models_light_red.s). Anything else (or an unprepared pipeline) reads null.
    ID3D12PipelineState* pso(std::uint32_t influences, bool bloom, bool red = false,
        bool detector = false) const noexcept
    {
        if (!root_ || influences > 4u)
            return nullptr;
        if (detector)
            return detectorPsos_[influences != 0u ? 1u : 0u][bloom ? 1u : 0u].Get();
        return psos_[influences != 0u ? 1u : 0u][bloom ? 1u : 0u][red ? 1u : 0u].Get();
    }

private:
    static constexpr UINT kReflectedB0Bytes = 144;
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

    // b0 EmissiveConstants: 144 reflected bytes, four members at the exact
    // offsets the root constants fill (world, vp, mode, affects).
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
            refl->GetConstantBufferByName("EmissiveConstants");
        if (cb == nullptr)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        D3D12_SHADER_BUFFER_DESC buffer{};
        hr = cb->GetDesc(&buffer);
        if (FAILED(hr))
            return hr;
        // HLSL pads the cbuffer to 16-byte rows: the 136 declared bytes
        // reflect as 144. Only the 136 root bytes are ever read.
        if (buffer.Size != kReflectedB0Bytes || buffer.Variables != 4)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        struct Expect
        {
            const char* name;
            UINT offset;
            UINT size;
        };
        const Expect expect[] = {
            {"world", 0, 64},
            {"vp", 64, 64},
            {"mode", 128, 4},
            {"affects", 132, 4},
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

    // b1 EmissivePalette: float4[384] packed with no padding, one-bone stage
    // only.
    static HRESULT boundPalette(ID3D12ShaderReflection* refl)
    {
        if (refl == nullptr)
            return E_INVALIDARG;
        ID3D12ShaderReflectionConstantBuffer* cb =
            refl->GetConstantBufferByName("EmissivePalette");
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

    // Vertex stages, each pinned to its used subset: rigid binds b0 only;
    // one-bone binds b0 plus the b1 palette. No texture or sampler may bind.
    static HRESULT reflectVertex(ID3DBlob* code, unsigned influences)
    {
        if (code == nullptr || influences > 1u)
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
        if (influences == 0u)
        {
            if (desc.BoundResources != 1)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            D3D12_SHADER_INPUT_BIND_DESC bind{};
            hr = refl->GetResourceBindingDesc(0, &bind);
            if (FAILED(hr))
                return hr;
            if (bind.Type != D3D_SIT_CBUFFER || bind.BindPoint != 0 ||
                bind.BindCount != 1 || bind.Space != 0)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            return S_OK;
        }
        if (desc.BoundResources != 2)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        hr = boundPalette(refl.Get());
        if (FAILED(hr))
            return hr;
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
            else if (bind.Type == D3D_SIT_CBUFFER && bind.BindPoint == 1)
                palette = true;
            else
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        if (!constants || !palette)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        return S_OK;
    }

    // Pixel stage: b0 (mode, affects), one t0 Texture2D, one s0 sampler.
    static HRESULT reflectPixel(ID3DBlob* code)
    {
        if (code == nullptr)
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
        if (desc.BoundResources != 3)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        bool constants = false;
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
                constants = true;
            else if (bind.Type == D3D_SIT_TEXTURE && bind.BindPoint == 0 &&
                bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D)
                texture = true;
            else if (bind.Type == D3D_SIT_SAMPLER && bind.BindPoint == 0)
                sampler = true;
            else
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        if (!constants || !texture || !sampler)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        return S_OK;
    }

    // PSDetector: b0 (affects), b2 (400 bytes), t0, t1 and s0.
    static HRESULT reflectDetector(ID3DBlob* code)
    {
        if (code == nullptr)
            return E_INVALIDARG;
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection> refl;
        HRESULT hr = D3DReflect(code->GetBufferPointer(),
            code->GetBufferSize(), IID_PPV_ARGS(&refl));
        if (FAILED(hr) || !refl)
            return FAILED(hr) ? hr : E_FAIL;
        hr = boundConstants(refl.Get());
        if (FAILED(hr))
            return hr;
        ID3D12ShaderReflectionConstantBuffer* cb =
            refl->GetConstantBufferByName("DetectorConstants");
        if (cb == nullptr)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        D3D12_SHADER_BUFFER_DESC buffer{};
        hr = cb->GetDesc(&buffer);
        if (FAILED(hr))
            return hr;
        if (buffer.Size != sizeof(level_emissive::Detector) || buffer.Variables != 3)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        D3D12_SHADER_DESC desc{};
        hr = refl->GetDesc(&desc);
        if (FAILED(hr))
            return hr;
        if (desc.BoundResources != 5)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        unsigned found = 0;
        for (UINT i = 0; i < desc.BoundResources; ++i)
        {
            D3D12_SHADER_INPUT_BIND_DESC bind{};
            hr = refl->GetResourceBindingDesc(i, &bind);
            if (FAILED(hr))
                return hr;
            if (bind.BindCount != 1 || bind.Space != 0)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            if (bind.Type == D3D_SIT_CBUFFER && bind.BindPoint == 0)
                found |= 1u;
            else if (bind.Type == D3D_SIT_CBUFFER && bind.BindPoint == 2)
                found |= 2u;
            else if (bind.Type == D3D_SIT_TEXTURE && bind.BindPoint == 0)
                found |= 4u;
            else if (bind.Type == D3D_SIT_TEXTURE && bind.BindPoint == 1)
                found |= 8u;
            else if (bind.Type == D3D_SIT_SAMPLER && bind.BindPoint == 0)
                found |= 16u;
            else
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        return found == 31u ? S_OK : HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    }

    // Builds and serializes the 6-slot signature. Split out so the CPU-side
    // description can be checked without a device.
    static HRESULT serializeRoot(ID3DBlob** blob)
    {
        if (blob == nullptr)
            return E_INVALIDARG;
        D3D12_DESCRIPTOR_RANGE albedoRange{};
        albedoRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        albedoRange.NumDescriptors = 1;
        albedoRange.BaseShaderRegister = 0;
        albedoRange.RegisterSpace = 0;
        albedoRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_DESCRIPTOR_RANGE samplerRange{};
        samplerRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
        samplerRange.NumDescriptors = 1;
        samplerRange.BaseShaderRegister = 0;
        samplerRange.RegisterSpace = 0;
        samplerRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_DESCRIPTOR_RANGE numbersRange = albedoRange;
        numbersRange.BaseShaderRegister = 1;

        D3D12_ROOT_PARAMETER params[6]{};
        params[kRootConstants].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[kRootConstants].Constants.ShaderRegister = 0;
        params[kRootConstants].Constants.RegisterSpace = 0;
        params[kRootConstants].Constants.Num32BitValues = kConstantDwords;
        params[kRootConstants].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        params[kRootPalette].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[kRootPalette].Descriptor.ShaderRegister = 1;
        params[kRootPalette].Descriptor.RegisterSpace = 0;
        params[kRootPalette].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        params[kTableAlbedo].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[kTableAlbedo].DescriptorTable.NumDescriptorRanges = 1;
        params[kTableAlbedo].DescriptorTable.pDescriptorRanges = &albedoRange;
        params[kTableAlbedo].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[kTableSampler].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[kTableSampler].DescriptorTable.NumDescriptorRanges = 1;
        params[kTableSampler].DescriptorTable.pDescriptorRanges = &samplerRange;
        params[kTableSampler].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[kRootDetector].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[kRootDetector].Descriptor.ShaderRegister = 2;
        params[kRootDetector].Descriptor.RegisterSpace = 0;
        params[kRootDetector].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[kTableNumbers].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[kTableNumbers].DescriptorTable.NumDescriptorRanges = 1;
        params[kTableNumbers].DescriptorTable.pDescriptorRanges = &numbersRange;
        params[kTableNumbers].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_VERSIONED_ROOT_SIGNATURE_DESC versioned{};
        versioned.Version = D3D_ROOT_SIGNATURE_VERSION_1_0;
        versioned.Desc_1_0.NumParameters = 6;
        versioned.Desc_1_0.pParameters = params;
        versioned.Desc_1_0.NumStaticSamplers = 0;
        versioned.Desc_1_0.pStaticSamplers = nullptr;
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

    // Input layout for one vertex slot: POSITION0 and TEXCOORD0 always,
    // BLENDINDICES0 (uint16x4 at byte 20) on the one-bone variant only.
    static HRESULT buildLayout(unsigned influences,
        D3D12_INPUT_ELEMENT_DESC (&layout)[4], UINT& count)
    {
        if (influences > 1u)
            return E_INVALIDARG;
        count = 0;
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
        return S_OK;
    }

    // Fills the complete PSO description. Caller owns layout storage.
    static HRESULT fillDesc(D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc,
        ID3D12RootSignature* root, ID3DBlob* vs, ID3DBlob* ps,
        const D3D12_INPUT_ELEMENT_DESC* layout, UINT elements, bool bloom)
    {
        if (root == nullptr || vs == nullptr || ps == nullptr ||
            layout == nullptr || elements == 0)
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
        desc.RTVFormats[0] = bloom ? DXGI_FORMAT_R8G8B8A8_UNORM
                                   : DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.SampleDesc.Quality = 0;
        desc.NodeMask = 0;
        desc.Flags = D3D12_PIPELINE_STATE_FLAG_NONE;
        return S_OK;
    }

    HRESULT createPso(ID3D12Device* device, ID3DBlob* vs, ID3DBlob* ps,
        unsigned influences, bool bloom, bool red,
        Microsoft::WRL::ComPtr<ID3D12PipelineState>* out)
    {
        if (device == nullptr || vs == nullptr || ps == nullptr ||
            out == nullptr || influences > 1u)
            return E_INVALIDARG;
        D3D12_INPUT_ELEMENT_DESC layout[4]{};
        UINT elements = 0;
        HRESULT hr = buildLayout(influences, layout, elements);
        if (FAILED(hr))
            return hr;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        hr = fillDesc(desc, root_.Get(), vs, ps, layout, elements, bloom);
        if (FAILED(hr))
            return hr;
        if (red)
            for (auto& target : desc.BlendState.RenderTarget)
                target.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_RED |
                    D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE;
        hr = r5_shader::graphicsPipeline(device, &desc,
            IID_PPV_ARGS(out->ReleaseAndGetAddressOf()));
        if (FAILED(hr) || !*out)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    ID3D12Device* device_ = nullptr;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> psos_[2][2][2];
    Microsoft::WRL::ComPtr<ID3D12PipelineState> detectorPsos_[2][2];
};

} // namespace r5::native
