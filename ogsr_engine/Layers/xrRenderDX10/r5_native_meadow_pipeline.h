#pragma once

// r5_native_meadow_pipeline.h — N7 meadow grass/LOD deferred PSOs.
//
// Standalone header-only unit. No PCH, no engine includes beyond
// ../../Include/level_meadow_shader.h (Constants, entries) and
// ../../Include/level_gbuffer_shader.h (PackPosition prepend) — only the
// Windows SDK (d3d12.h, d3dcompiler.h), WRL and the C++ standard library.
// C++20, NOMINMAX, namespace r5::native. CPU-side helpers only: no submits,
// no draws, no waits; no exceptions escape; no global state. Link
// d3d12.lib (root-signature serialization, PSO creation) and
// d3dcompiler.lib (D3DCompile, D3DReflect).
//
// One MeadowPipeline owns one root signature and two deferred G-buffer
// PSOs over the native level surfaces: grass (per-vertex tuft plus five
// per-instance float4s) and LOD quads (76-byte vertices with three packed
// R8G8B8A8_UNORM words). Every stage is compiled strict SM5 /O3 from
// level_gbuffer::source + "\n" + level_meadow_shader::source and reflected
// before use; only its used subset may bind, so a binding drift fails
// prepare() instead of drawing wrong. Fail-closed: a prepare() on a
// different device is rejected until reset(), and any failure releases
// every owned handle.
//
// Root signature, slots 0..5:
//
// * slot 0: root CBV b0, visible to all stages (800-byte MeadowConstants).
// * slot 1: 1 root DWORD for register b1, visible to the pixel stage only
//   (the per-draw id; reflection reports one 16-byte row while only the
//   first DWORD is ever read).
// * slot 2: pixel descriptor table with a single t0 Texture2D SRV (base).
// * slot 3: pixel descriptor table with a single t1 Texture2D SRV (hemi).
// * slot 4: vertex descriptor table with a single t2 Texture2D SRV (wind).
// * slot 5: pixel descriptor table with a single s0 sampler (level base).
// * one static s1 sampler, visible to all stages: linear min/mag/mip,
//   wrap, bias 0. It serves the wind flow sampling and the hemi lookup,
//   matching the R4 smp_linear2 and smp_linear states.
//
// Per-draw input assemblage, grass: vertex slot 0 carries float3 POSITION0
// at byte 0 plus float3 TEXCOORD0 at byte 12 (stride 24); instance slot 1
// carries five float4s as TEXCOORD1..5 at bytes 0/16/32/48/64 with step
// rate 1 (stride 80). LOD: single slot (stride 76) with float3 POSITION0
// at 0 and POSITION1 at 12, float3 NORMAL0 at 24 and NORMAL1 at 36,
// R8G8B8A8_UNORM COLOR0 at 48 (low byte first: alpha uA, two sun bytes,
// factor), float2 TEXCOORD0 at 52 and TEXCOORD1 at 60, R8G8B8A8_UNORM
// TEXCOORD2 at 68 and TEXCOORD3 at 72 (tint bytes plus hemi scale in the
// high byte, the only word the shader reads). The packed words are stored
// byte-for-byte as the engine ARGB32 words; the R4 .zyx swizzle is dropped
// and the LOD alpha is read from x, the low uA byte. Hull/domain/geometry
// stages are denied at the signature level
// and absent from every PSO; depth clip is enabled, depth bias is zero,
// depth tests LESS_EQUAL with writes ALL, stencil is disabled, blending is
// off, grass leaves culling off while LOD culls BACK with clockwise front
// faces. MRT 0/1/2 are the native deferred triple: R32_UINT draw id,
// R8G8B8A8_UNORM albedo/gloss, R16G16B16A16_FLOAT PackPosition plane; DSV
// is D32_FLOAT.
//
// Author -- Muse Spark 1.3 (T3 Code harness).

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
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include "r5_native_pipeline.h"
#include "../../Include/level_gbuffer_shader.h"
#include "../../Include/level_meadow_shader.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

class MeadowPipeline
{
public:
    MeadowPipeline() = default;
    MeadowPipeline(const MeadowPipeline&) = delete;
    MeadowPipeline& operator=(const MeadowPipeline&) = delete;
    MeadowPipeline(MeadowPipeline&&) noexcept = default;
    MeadowPipeline& operator=(MeadowPipeline&&) noexcept = default;
    ~MeadowPipeline() = default;

    // Compiles the meadow sources for both variants, reflects the used
    // subset of every stage, and creates the root signature plus both
    // PSOs. Idempotent on the same device; a different device reports
    // E_UNEXPECTED and leaves the owned state untouched until reset().
    // Any other failure releases every owned handle (root() and pso()
    // read null after).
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

        const std::string full = std::string(level_gbuffer::source) + "\n" +
            level_meadow_shader::source;
        Microsoft::WRL::ComPtr<ID3DBlob> grassVS;
        Microsoft::WRL::ComPtr<ID3DBlob> grassPS;
        Microsoft::WRL::ComPtr<ID3DBlob> lodVS;
        Microsoft::WRL::ComPtr<ID3DBlob> lodPS;
        HRESULT hr = compileStage(full.c_str(), level_meadow_shader::vsGrassEntry,
            level_meadow_shader::vsProfile, &grassVS);
        if (FAILED(hr))
            return fail(hr);
        hr = compileStage(full.c_str(), level_meadow_shader::psGrassEntry,
            level_meadow_shader::psProfile, &grassPS);
        if (FAILED(hr))
            return fail(hr);
        hr = compileStage(full.c_str(), level_meadow_shader::vsLodEntry,
            level_meadow_shader::vsProfile, &lodVS);
        if (FAILED(hr))
            return fail(hr);
        hr = compileStage(full.c_str(), level_meadow_shader::psLodEntry,
            level_meadow_shader::psProfile, &lodPS);
        if (FAILED(hr))
            return fail(hr);

        hr = reflectGrassVS(grassVS.Get());
        if (FAILED(hr))
            return fail(hr);
        hr = reflectGrassPS(grassPS.Get());
        if (FAILED(hr))
            return fail(hr);
        hr = reflectLodVS(lodVS.Get());
        if (FAILED(hr))
            return fail(hr);
        hr = reflectLodPS(lodPS.Get());
        if (FAILED(hr))
            return fail(hr);

        hr = createRoot(device);
        if (FAILED(hr))
            return fail(hr);
        hr = createGrass(device, grassVS.Get(), grassPS.Get(), &psos_[0]);
        if (FAILED(hr))
            return fail(hr);
        hr = createLod(device, lodVS.Get(), lodPS.Get(), &psos_[1]);
        if (FAILED(hr))
            return fail(hr);

        device_ = device;
        return S_OK;
    }

    // Releases every owned handle. Call only while the queue is idle for
    // this instance. Idempotent.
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

    // True selects grass, false selects LOD; an unprepared pipeline reads
    // null either way.
    ID3D12PipelineState* pso(bool grass) const noexcept
    {
        if (!root_)
            return nullptr;
        return grass ? psos_[0].Get() : psos_[1].Get();
    }

private:
    static constexpr UINT kMeadowBytes = 800;
    static constexpr UINT kMeadowVariables = 10;

    HRESULT fail(HRESULT hr) noexcept
    {
        reset();
        return FAILED(hr) ? hr : E_FAIL;
    }

    static HRESULT compileStage(const char* source, const char* entry,
        const char* profile, Microsoft::WRL::ComPtr<ID3DBlob>* out)
    {
        if (source == nullptr || entry == nullptr || profile == nullptr ||
            out == nullptr)
            return E_INVALIDARG;
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS |
            D3DCOMPILE_OPTIMIZATION_LEVEL3 |
            D3DCOMPILE_WARNINGS_ARE_ERRORS;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        const HRESULT hr = r5_shader::compile(source, std::strlen(source), nullptr,
            nullptr, nullptr, entry, profile, flags, 0, &*out, &errors);
        if (FAILED(hr) || !*out || (*out)->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    struct MemberCheck
    {
        const char* name;
        UINT offset;
        UINT size;
    };

    // HLSL packs cbuffer members into 16-byte rows, so the 200-DWORD b0
    // block reflects whole: 48 floats of matrices, six float4s, then the
    // 32 bender float4s. Offsets pin the accessed range.
    static HRESULT checkMeadow(ID3D12ShaderReflection* refl)
    {
        if (refl == nullptr)
            return E_INVALIDARG;
        ID3D12ShaderReflectionConstantBuffer* cb =
            refl->GetConstantBufferByName(level_meadow_shader::constantsName);
        if (cb == nullptr)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        D3D12_SHADER_BUFFER_DESC buffer{};
        HRESULT hr = cb->GetDesc(&buffer);
        if (FAILED(hr))
            return hr;
        if (buffer.Size != kMeadowBytes || buffer.Variables != kMeadowVariables)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        static constexpr MemberCheck kMembers[kMeadowVariables] = {
            {"vp", 0, 64},
            {"view", 64, 64},
            {"projection", 128, 64},
            {"grass", 192, 16},
            {"setup", 208, 16},
            {"params", 224, 16},
            {"wind", 240, 16},
            {"anim", 256, 16},
            {"screen", 272, 16},
            {"benders", 288, 512},
        };
        for (const MemberCheck& want : kMembers)
        {
            ID3D12ShaderReflectionVariable* var = cb->GetVariableByName(want.name);
            if (var == nullptr)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            D3D12_SHADER_VARIABLE_DESC desc{};
            hr = var->GetDesc(&desc);
            if (FAILED(hr))
                return hr;
            if (desc.StartOffset != want.offset || desc.Size != want.size)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        return S_OK;
    }

    // The draw id rides a 1-DWORD pixel root constant; reflection reports
    // one 16-byte row while only drawId is ever read.
    static HRESULT checkDraw(ID3D12ShaderReflection* refl)
    {
        if (refl == nullptr)
            return E_INVALIDARG;
        ID3D12ShaderReflectionConstantBuffer* cb =
            refl->GetConstantBufferByName(level_meadow_shader::drawName);
        if (cb == nullptr)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        D3D12_SHADER_BUFFER_DESC buffer{};
        HRESULT hr = cb->GetDesc(&buffer);
        if (FAILED(hr))
            return hr;
        if (buffer.Size != 16 || buffer.Variables != 1)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        ID3D12ShaderReflectionVariable* var = cb->GetVariableByName("drawId");
        if (var == nullptr)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        D3D12_SHADER_VARIABLE_DESC desc{};
        hr = var->GetDesc(&desc);
        if (FAILED(hr))
            return hr;
        if (desc.StartOffset != 0 || desc.Size != 4)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        return S_OK;
    }

    struct BindingCheck
    {
        D3D_SHADER_INPUT_TYPE type;
        UINT point;
        const char* name;
        D3D_SRV_DIMENSION dimension;
    };

    // Order-independent used-subset match: reflection sorts bound resources
    // by kind, not by declaration order, so each wanted binding is searched
    // across the whole table and the total must match exactly.
    static HRESULT checkSet(ID3D12ShaderReflection* refl,
        const BindingCheck* want, UINT wantCount)
    {
        if (refl == nullptr || (want == nullptr && wantCount != 0))
            return E_INVALIDARG;
        D3D12_SHADER_DESC desc{};
        HRESULT hr = refl->GetDesc(&desc);
        if (FAILED(hr))
            return hr;
        if (desc.BoundResources != wantCount)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        for (UINT w = 0; w < wantCount; ++w)
        {
            bool found = false;
            for (UINT i = 0; i < desc.BoundResources && !found; ++i)
            {
                D3D12_SHADER_INPUT_BIND_DESC bind{};
                hr = refl->GetResourceBindingDesc(i, &bind);
                if (FAILED(hr))
                    return hr;
                if (bind.Type == want[w].type && bind.BindPoint == want[w].point &&
                    bind.BindCount == 1 && bind.Space == 0 &&
                    std::strcmp(bind.Name, want[w].name) == 0 &&
                    (want[w].type != D3D_SIT_TEXTURE ||
                        bind.Dimension == want[w].dimension))
                    found = true;
            }
            if (!found)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        return S_OK;
    }

    static HRESULT reflectBlob(ID3DBlob* code,
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection>& refl)
    {
        if (code == nullptr)
            return E_INVALIDARG;
        HRESULT hr = D3DReflect(code->GetBufferPointer(), code->GetBufferSize(),
            IID_PPV_ARGS(&refl));
        if (FAILED(hr) || !refl)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    // Grass vertex: b0 constants plus the wind flow map and its sampler.
    static HRESULT reflectGrassVS(ID3DBlob* code)
    {
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection> refl;
        HRESULT hr = reflectBlob(code, refl);
        if (FAILED(hr))
            return hr;
        hr = checkMeadow(refl.Get());
        if (FAILED(hr))
            return hr;
        static constexpr BindingCheck kWant[] = {
            {D3D_SIT_CBUFFER, 0, level_meadow_shader::constantsName,
                D3D_SRV_DIMENSION_UNKNOWN},
            {D3D_SIT_TEXTURE, 2, level_meadow_shader::wavesName,
                D3D_SRV_DIMENSION_TEXTURE2D},
            {D3D_SIT_SAMPLER, 1, level_meadow_shader::linearName,
                D3D_SRV_DIMENSION_UNKNOWN},
        };
        return checkSet(refl.Get(), kWant, 3);
    }

    // Grass pixel: both constants plus the base map and its sampler.
    static HRESULT reflectGrassPS(ID3DBlob* code)
    {
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection> refl;
        HRESULT hr = reflectBlob(code, refl);
        if (FAILED(hr))
            return hr;
        hr = checkMeadow(refl.Get());
        if (FAILED(hr))
            return hr;
        hr = checkDraw(refl.Get());
        if (FAILED(hr))
            return hr;
        static constexpr BindingCheck kWant[] = {
            {D3D_SIT_CBUFFER, 0, level_meadow_shader::constantsName,
                D3D_SRV_DIMENSION_UNKNOWN},
            {D3D_SIT_CBUFFER, 1, level_meadow_shader::drawName,
                D3D_SRV_DIMENSION_UNKNOWN},
            {D3D_SIT_TEXTURE, 0, level_meadow_shader::baseName,
                D3D_SRV_DIMENSION_TEXTURE2D},
            {D3D_SIT_SAMPLER, 0, level_meadow_shader::samplerName,
                D3D_SRV_DIMENSION_UNKNOWN},
        };
        return checkSet(refl.Get(), kWant, 4);
    }

    // LOD vertex: constants only; every blend word arrives interpolated.
    static HRESULT reflectLodVS(ID3DBlob* code)
    {
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection> refl;
        HRESULT hr = reflectBlob(code, refl);
        if (FAILED(hr))
            return hr;
        hr = checkMeadow(refl.Get());
        if (FAILED(hr))
            return hr;
        static constexpr BindingCheck kWant[] = {
            {D3D_SIT_CBUFFER, 0, level_meadow_shader::constantsName,
                D3D_SRV_DIMENSION_UNKNOWN},
        };
        return checkSet(refl.Get(), kWant, 1);
    }

    // LOD pixel: no b0 (every value is interpolated or R4-fixed); draw id,
    // both maps, the level sampler for albedo and the static linear
    // sampler for hemi.
    static HRESULT reflectLodPS(ID3DBlob* code)
    {
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection> refl;
        HRESULT hr = reflectBlob(code, refl);
        if (FAILED(hr))
            return hr;
        hr = checkDraw(refl.Get());
        if (FAILED(hr))
            return hr;
        static constexpr BindingCheck kWant[] = {
            {D3D_SIT_CBUFFER, 1, level_meadow_shader::drawName,
                D3D_SRV_DIMENSION_UNKNOWN},
            {D3D_SIT_TEXTURE, 0, level_meadow_shader::baseName,
                D3D_SRV_DIMENSION_TEXTURE2D},
            {D3D_SIT_TEXTURE, 1, level_meadow_shader::hemiName,
                D3D_SRV_DIMENSION_TEXTURE2D},
            {D3D_SIT_SAMPLER, 0, level_meadow_shader::samplerName,
                D3D_SRV_DIMENSION_UNKNOWN},
            {D3D_SIT_SAMPLER, 1, level_meadow_shader::linearName,
                D3D_SRV_DIMENSION_UNKNOWN},
        };
        return checkSet(refl.Get(), kWant, 5);
    }

    HRESULT createRoot(ID3D12Device* device)
    {
        D3D12_DESCRIPTOR_RANGE baseRange{};
        baseRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        baseRange.NumDescriptors = 1;
        baseRange.BaseShaderRegister = 0;
        baseRange.RegisterSpace = 0;
        baseRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_DESCRIPTOR_RANGE hemiRange{};
        hemiRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        hemiRange.NumDescriptors = 1;
        hemiRange.BaseShaderRegister = 1;
        hemiRange.RegisterSpace = 0;
        hemiRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_DESCRIPTOR_RANGE windRange{};
        windRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        windRange.NumDescriptors = 1;
        windRange.BaseShaderRegister = 2;
        windRange.RegisterSpace = 0;
        windRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_DESCRIPTOR_RANGE samplerRange{};
        samplerRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
        samplerRange.NumDescriptors = 1;
        samplerRange.BaseShaderRegister = 0;
        samplerRange.RegisterSpace = 0;
        samplerRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_ROOT_PARAMETER params[6]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[0].Descriptor.ShaderRegister = 0;
        params[0].Descriptor.RegisterSpace = 0;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[1].Constants.ShaderRegister = 1;
        params[1].Constants.RegisterSpace = 0;
        params[1].Constants.Num32BitValues = 1;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[2].DescriptorTable.NumDescriptorRanges = 1;
        params[2].DescriptorTable.pDescriptorRanges = &baseRange;
        params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[3].DescriptorTable.NumDescriptorRanges = 1;
        params[3].DescriptorTable.pDescriptorRanges = &hemiRange;
        params[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[4].DescriptorTable.NumDescriptorRanges = 1;
        params[4].DescriptorTable.pDescriptorRanges = &windRange;
        params[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        params[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[5].DescriptorTable.NumDescriptorRanges = 1;
        params[5].DescriptorTable.pDescriptorRanges = &samplerRange;
        params[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        // Wrap/trilinear static sampler shared by the wind flow sampling
        // and the hemi lookup: the R4 smp_linear2 and smp_linear states
        // carry identical words.
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        sampler.MipLODBias = r5_sampler::mainMipBias();
        sampler.MaxAnisotropy = 1;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK;
        sampler.MinLOD = 0.0f;
        sampler.MaxLOD = FLT_MAX;
        sampler.ShaderRegister = 1;
        sampler.RegisterSpace = 0;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        D3D12_VERSIONED_ROOT_SIGNATURE_DESC versioned{};
        versioned.Version = D3D_ROOT_SIGNATURE_VERSION_1_0;
        versioned.Desc_1_0.NumParameters = 6;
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

    void fillDeferred(D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc,
        ID3DBlob* vs, ID3DBlob* ps,
        const D3D12_INPUT_ELEMENT_DESC* layout, UINT count,
        D3D12_CULL_MODE cull) const
    {
        desc.pRootSignature = root_.Get();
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
        desc.RasterizerState.CullMode = cull;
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
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        desc.DepthStencilState.StencilEnable = FALSE;
        desc.DepthStencilState.StencilReadMask = 0xff;
        desc.DepthStencilState.StencilWriteMask = 0xff;
        desc.DepthStencilState.FrontFace.StencilFailOp = D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilPassOp = D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        desc.DepthStencilState.BackFace = desc.DepthStencilState.FrontFace;
        desc.InputLayout.pInputElementDescs = layout;
        desc.InputLayout.NumElements = count;
        desc.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 3;
        desc.RTVFormats[0] = DXGI_FORMAT_R32_UINT;
        desc.RTVFormats[1] = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.RTVFormats[2] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.SampleDesc.Quality = 0;
        desc.NodeMask = 0;
        desc.Flags = D3D12_PIPELINE_STATE_FLAG_NONE;
    }

    HRESULT createGrass(ID3D12Device* device, ID3DBlob* vs, ID3DBlob* ps,
        Microsoft::WRL::ComPtr<ID3D12PipelineState>* out)
    {
        if (device == nullptr || vs == nullptr || ps == nullptr || out == nullptr)
            return E_INVALIDARG;
        static const D3D12_INPUT_ELEMENT_DESC layout[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0,
                D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1},
            {"TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16,
                D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1},
            {"TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32,
                D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1},
            {"TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48,
                D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1},
            {"TEXCOORD", 5, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 64,
                D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1},
        };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        fillDeferred(desc, vs, ps, layout, 7, D3D12_CULL_MODE_NONE);
        const HRESULT hr = r5_shader::graphicsPipeline(device, &desc,
            IID_PPV_ARGS(&*out));
        if (FAILED(hr) || !*out)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    HRESULT createLod(ID3D12Device* device, ID3DBlob* vs, ID3DBlob* ps,
        Microsoft::WRL::ComPtr<ID3D12PipelineState>* out)
    {
        if (device == nullptr || vs == nullptr || ps == nullptr || out == nullptr)
            return E_INVALIDARG;
        static const D3D12_INPUT_ELEMENT_DESC layout[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"POSITION", 1, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"NORMAL", 1, DXGI_FORMAT_R32G32B32_FLOAT, 0, 36,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 48,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 52,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, 60,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 2, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 68,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 3, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 72,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        fillDeferred(desc, vs, ps, layout, 9, D3D12_CULL_MODE_BACK);
        const HRESULT hr = r5_shader::graphicsPipeline(device, &desc,
            IID_PPV_ARGS(&*out));
        if (FAILED(hr) || !*out)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    ID3D12Device* device_ = nullptr;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> psos_[2];
};

} // namespace r5::native
