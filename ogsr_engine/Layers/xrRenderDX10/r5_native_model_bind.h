#pragma once

// r5_native_model_bind.h — N7 M1 (K): deferred-only animated-model bind
// helper for the native D3D12 rigid and skin passes.
//
// Standalone header-only unit. No PCH, no engine includes — only the
// Windows SDK, WRL, the C++ standard library, the shared model shader,
// asset and surface headers plus the sibling model-cache, texture-table
// and reflection units. C++20, NOMINMAX, namespace r5::native. Single
// render thread; no exceptions escape.
//
// Worker K owns this file. It provides the deferred-model pieces both
// passes share, so the two passes stay behavior-identical: the 16-DWORD
// b2 root-constant fill from level_model_surface::Binding, the 20-DWORD
// b3 PN fill (pnProjection + tessFactor(tessLod), zero pad), the
// concatenated model-variant compile (level_gbuffer::source + "\n" +
// level_model_shader::source + "\n" + the rigid/skin deferredSource,
// entries VSDeferred/PSDeferred, strictness + O3) with CPU reflection
// validation (VS b0, skin b1, b2; PS b0, b2, modelTex0..5, modelSampler),
// the PN hull/domain compile (same concatenation + Worker C
// level_model_pn::source, entries HSModel/DSModel, strictness + O3)
// with CPU reflection validation (each stage exactly b3 LevelModelPN,
// 80 bytes, projection at 0, factor at 64), the per-instance model
// root signature (b0 CBV, skin b1 CBV vertex-only, 16 b2 inline DWORDs,
// six single-descriptor pixel SRV tables t0..t5, one pixel sampler
// table s0, 20 b3 PN inline DWORDs last), the matching deferred MRT
// pipeline description (triangle plus its PATCH twin) and input layout
// (legacy slot 0 plus the deferred-only slot-1
// TEXCOORD0/TANGENT0/BINORMAL0 elements, stride 32), and the
// per-stream/per-draw bind (one SetDescriptorHeaps from the resident
// ModelCache heap plus the existing sampler heap, per-draw lookups with
// the image0 fallback for unused stages, full row-count verification of
// the second buffer, per-draw PSO/topology selection on
// level_model_surface::isPN with changes only, slot-1
// IASetVertexBuffers alongside slot 0).
//
// Unused model texture slots bind the stage-0 image handle. No geometry
// uploads happen here: every lookup must already be resident (registered
// by LevelLive before the draws). Failure model: bad pointers report
// E_POINTER, malformed bindings or row counts report E_INVALIDARG,
// compile/reflect/root/PSO failures propagate.
//
// Author: Muse Spark (Meta, T3 Code).

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "r5_native_cull.h"
#include <windows.h>
#include <d3d11shader.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

#include "../../Include/level_gbuffer_shader.h"
#include "../../Include/level_model_assets.h"
#include "../../Include/level_model_pn_shader.h"
#include "../../Include/level_model_shader.h"
#include "../../Include/level_model_surface.h"
#include "../../Include/level_skin.h"
#include "../../Include/level_skin_shader.h"
#include "r5_native_models.h"
#include "r5_native_shader.h"
#include "r5_native_textures.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

// 16 inline root DWORDs: the LevelModelConstants cbuffer byte for byte
// (mode, material, scale, parallax, positive, negative, translation).
inline constexpr UINT kModelRootDwords = 16;
inline constexpr UINT kModelTextureCount = 6;

// The model variants reuse the deferred entries; Worker C keeps the
// legacy entries compiling byte-identically through the same names.
inline constexpr char kModelVsEntry[] = "VSDeferred";
inline constexpr char kModelPsEntry[] = "PSDeferred";
inline constexpr char kModelConstantsName[] = "LevelModelConstants";
inline constexpr char kModelSamplerName[] = "modelSampler";

// N7 M1 PN patch pieces (Workers C/D): the b3 LevelModelPN cbuffer byte
// for byte (row-major pnProjection, pnFactor, zero pad) is 20 inline
// root DWORDs / 80 bytes, visible to all stages as the last deferred-model
// root parameter. HSModel/DSModel are the Worker C entry points.
inline constexpr UINT kModelPnDwords = 20;
inline constexpr UINT kModelPnBytes = 80;
inline constexpr char kModelHsEntry[] = "HSModel";
inline constexpr char kModelDsEntry[] = "DSModel";
inline constexpr char kModelPnConstantsName[] = "LevelModelPN";
inline constexpr char kModelPnProjectionName[] = "pnProjection";
inline constexpr char kModelPnFactorName[] = "pnFactor";
inline constexpr UINT kModelPnProjectionOffset = 0;
inline constexpr UINT kModelPnFactorOffset = 64;

inline const char* modelTextureName(UINT index) noexcept
{
    static constexpr const char* kNames[kModelTextureCount] = {
        "modelTex0", "modelTex1", "modelTex2",
        "modelTex3", "modelTex4", "modelTex5",
    };
    return index < kModelTextureCount ? kNames[index] : "";
}

// Root parameter assignment. Rigid has no b1 (10 parameters: b0, b2,
// six SRV tables, sampler, b3 PN); skin carries the palette CBV at 1
// (11 parameters). Everything else shares indices only through this
// struct, never by magic number. b3 is always last.
struct ModelRootLayout
{
    UINT b0 = 0;
    UINT b1 = 0;
    bool hasB1 = false;
    UINT b2 = 0;
    UINT srvFirst = 0; // t0; t1..t5 follow densely
    UINT sampler = 0;  // s0
    UINT b3 = 0;       // LevelModelPN, 20 DWORDs
};

// Headroom for the current 10/11 parameters plus the bound check below.
inline constexpr UINT kModelRootMaxParams = 12;

inline constexpr ModelRootLayout kRigidModelRoot{ 0, 0, false, 1, 2, 8, 9 };
inline constexpr ModelRootLayout kSkinModelRoot{ 0, 1, true, 2, 3, 9, 10 };

static_assert(kRigidModelRoot.b3 < kModelRootMaxParams,
    "rigid b3 must fit the root parameter array");
static_assert(kSkinModelRoot.b3 < kModelRootMaxParams,
    "skin b3 must fit the root parameter array");

// C++ mirror of the b2 LevelModelConstants block, filled from the draw
// Binding in declaration order (no C++ mirror comes from Worker C).
struct ModelRootConstants
{
    std::uint32_t mode = 0;
    float material = 0.0f;
    float scale = 0.0f;
    float parallax = 0.0f;
    float positive[4]{};
    float negative[4]{};
    float translation[4]{};
};

static_assert(sizeof(ModelRootConstants) == 64,
    "ModelRootConstants must be 64 bytes (16 root DWORDs)");
static_assert(offsetof(ModelRootConstants, mode) == 0,
    "mode must start at 0");
static_assert(offsetof(ModelRootConstants, material) == 4,
    "material must start at 4");
static_assert(offsetof(ModelRootConstants, positive) == 16,
    "positive must start at 16");
static_assert(offsetof(ModelRootConstants, negative) == 32,
    "negative must start at 32");
static_assert(offsetof(ModelRootConstants, translation) == 48,
    "translation must start at 48");

// Fills the 16 b2 DWORDs from one accepted Binding: numeric mode word,
// material/scale/parallax as validated, hemi XYZ with binding.alphaRef in
// positive.w and the deferredView[12..14] translation (zero on hands).
// Negative.w and translation.w hold gloss and wetness for ArefFoliage
// and zero for every other mode.
inline void fillModelRootConstants(ModelRootConstants& out,
    const level_model_surface::Binding& binding, const float* deferredView,
    bool hands) noexcept
{
    out.mode = static_cast<std::uint32_t>(binding.mode);
    out.material = binding.material;
    out.scale = binding.scale;
    out.parallax = binding.parallax;
    out.positive[0] = binding.positive[0];
    out.positive[1] = binding.positive[1];
    out.positive[2] = binding.positive[2];
    out.positive[3] = binding.alphaRef;
    out.negative[0] = binding.negative[0];
    out.negative[1] = binding.negative[1];
    out.negative[2] = binding.negative[2];
    out.negative[3] = binding.foliageGloss; // Preview foliage by GPT-6.3 Astra (Codex)
    if (level_model_surface::hudParticle(binding.mode))
    {
        // model_distort uses fog and L_hotness instead of hemisphere weights.
        std::memcpy(out.positive, binding.hudFogPlane, sizeof(binding.hudFogPlane));
        out.negative[0] = binding.hotness;
        out.negative[1] = binding.transparency;
    }
    if (!hands && deferredView != nullptr)
    {
        out.translation[0] = deferredView[12];
        out.translation[1] = deferredView[13];
        out.translation[2] = deferredView[14];
    }
    else
    {
        out.translation[0] = 0.0f;
        out.translation[1] = 0.0f;
        out.translation[2] = 0.0f;
    }
    out.translation[3] = binding.wetness;
}

// Compiles one deferred-model variant and validates its exact resource
// contract on the CPU: tailSource is the rigid/skin deferredSource,
// b0Name/b0Bytes describe its b0 (LevelRigidConstants/LevelSkinConstants,
// both 256 bytes), skin selects the extra b1 LevelSkinPalettes VS cbuffer.
// VS must bind exactly b0 (+b1) + b2; PS exactly b0 + b2 + modelTex0..5
// (Texture2D, one descriptor each) + modelSampler. Anything else fails
// closed. No GPU or device work.
inline HRESULT compileModelVariant(const char* tailSource, const char* tailName,
    const char* b0Name, UINT b0Bytes, bool skin,
    Microsoft::WRL::ComPtr<ID3DBlob>& vsOut,
    Microsoft::WRL::ComPtr<ID3DBlob>& psOut)
{
    vsOut.Reset();
    psOut.Reset();
    if (tailSource == nullptr || tailName == nullptr || b0Name == nullptr)
        return E_POINTER;
    if (b0Bytes == 0 || (b0Bytes % 16) != 0)
        return E_INVALIDARG;
    std::string full;
    try
    {
        full.reserve(sizeof(level_gbuffer::source) +
            sizeof(level_model_shader::source) + 2);
        full += level_gbuffer::source;
        full += "\n";
        full += level_model_shader::source;
        full += "\n";
        full += tailSource;
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
    constexpr UINT flags =
        D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    HRESULT hr = r5_shader::compile(full.c_str(), full.size(), tailName, nullptr,
        nullptr, kModelVsEntry, "vs_5_0", flags, 0, &vsOut, &errors);
    if (FAILED(hr) || !vsOut || vsOut->GetBufferSize() == 0)
        return FAILED(hr) ? hr : E_FAIL;
    errors.Reset();
    hr = r5_shader::compile(full.c_str(), full.size(), tailName, nullptr, nullptr,
        kModelPsEntry, "ps_5_0", flags, 0, &psOut, &errors);
    if (FAILED(hr) || !psOut || psOut->GetBufferSize() == 0)
    {
        vsOut.Reset();
        return FAILED(hr) ? hr : E_FAIL;
    }

    std::vector<ShaderBinding> vsBindings;
    try
    {
        vsBindings.reserve(skin ? 3 : 2);
        vsBindings.push_back(
            { b0Name, D3D_SIT_CBUFFER, 0, 1, 0, b0Bytes });
        if (skin)
        {
            vsBindings.push_back({ "LevelSkinPalettes", D3D_SIT_CBUFFER,
                1, 1, 0,
                static_cast<UINT>(sizeof(level_skin::Palettes)) });
        }
        vsBindings.push_back({ kModelConstantsName, D3D_SIT_CBUFFER,
            2, 1, 0, static_cast<UINT>(sizeof(ModelRootConstants)) });
    }
    catch (...)
    {
        vsOut.Reset();
        psOut.Reset();
        return E_OUTOFMEMORY;
    }
    ShaderInfo vsInfo{};
    hr = reflectShader(vsOut->GetBufferPointer(), vsOut->GetBufferSize(),
        static_cast<UINT>(ShaderStage::Vertex), vsInfo);
    if (FAILED(hr))
    {
        vsOut.Reset();
        psOut.Reset();
        return hr;
    }
    hr = validateBindings(vsInfo, vsBindings);
    if (FAILED(hr))
    {
        vsOut.Reset();
        psOut.Reset();
        return hr;
    }

    std::vector<ShaderBinding> psBindings;
    try
    {
        psBindings.reserve(9);
        psBindings.push_back(
            { b0Name, D3D_SIT_CBUFFER, 0, 1, 0, b0Bytes });
        psBindings.push_back({ kModelConstantsName, D3D_SIT_CBUFFER,
            2, 1, 0, static_cast<UINT>(sizeof(ModelRootConstants)) });
        for (UINT i = 0; i < kModelTextureCount; ++i)
        {
            psBindings.push_back({ modelTextureName(i), D3D_SIT_TEXTURE,
                i, 1, D3D_SRV_DIMENSION_TEXTURE2D, 0 });
        }
        psBindings.push_back({ kModelSamplerName, D3D_SIT_SAMPLER,
            0, 1, 0, 0 });
    }
    catch (...)
    {
        vsOut.Reset();
        psOut.Reset();
        return E_OUTOFMEMORY;
    }
    ShaderInfo psInfo{};
    hr = reflectShader(psOut->GetBufferPointer(), psOut->GetBufferSize(),
        static_cast<UINT>(ShaderStage::Pixel), psInfo);
    if (FAILED(hr))
    {
        vsOut.Reset();
        psOut.Reset();
        return hr;
    }
    hr = validateBindings(psInfo, psBindings);
    if (FAILED(hr))
    {
        vsOut.Reset();
        psOut.Reset();
        return hr;
    }
    return S_OK;
}

// C++ mirror of the b3 LevelModelPN block, filled from the draw
// Binding: tessProjection in declaration order, tessFactor(tessLod),
// zero pad. Fully assigned on every model draw — no uninitialized bytes
// reach SetGraphicsRoot32BitConstants, on PN or triangle draws alike.
struct ModelPnConstants
{
    float projection[16]{};
    float factor = 0.0f;
    float pad[3]{};
};

static_assert(sizeof(ModelPnConstants) == kModelPnBytes,
    "ModelPnConstants must be 80 bytes (20 root DWORDs)");
static_assert(offsetof(ModelPnConstants, projection) == kModelPnProjectionOffset,
    "pnProjection must start at 0");
static_assert(offsetof(ModelPnConstants, factor) == kModelPnFactorOffset,
    "pnFactor must start at 64");

inline void fillModelPnConstants(ModelPnConstants& out,
    const level_model_surface::Binding& binding) noexcept
{
    static_assert(sizeof(out.projection) == sizeof(binding.tessProjection),
        "Binding::tessProjection must be 16 floats");
    std::memcpy(out.projection, binding.tessProjection, sizeof out.projection);
    out.factor = level_model_surface::tessFactor(binding.tessLod);
    out.pad[0] = 0.0f;
    out.pad[1] = 0.0f;
    out.pad[2] = 0.0f;
}

// Validates one compiled PN stage on the CPU: exactly the b3
// LevelModelPN cbuffer (80 bytes), with pnProjection at byte 0 and
// pnFactor at byte 64. Anything else fails closed. No GPU or device work.
inline HRESULT validatePnStage(const void* code, SIZE_T size, UINT expectedStage)
{
    if (code == nullptr || size == 0)
        return E_INVALIDARG;
    ShaderInfo info{};
    HRESULT hr = reflectShader(code, size, expectedStage, info);
    if (FAILED(hr))
        return hr;
    const std::vector<ShaderBinding> want = {
        { kModelPnConstantsName, D3D_SIT_CBUFFER, 3, 1, 0, kModelPnBytes },
    };
    hr = validateBindings(info, want);
    if (FAILED(hr))
        return hr;
    Microsoft::WRL::ComPtr<ID3D11ShaderReflection> reflection;
    hr = D3DReflect(code, size, IID_PPV_ARGS(&reflection));
    if (FAILED(hr) || !reflection)
        return FAILED(hr) ? hr : E_FAIL;
    ID3D11ShaderReflectionConstantBuffer* buffer =
        reflection->GetConstantBufferByName(kModelPnConstantsName);
    if (buffer == nullptr)
        return E_FAIL;
    ID3D11ShaderReflectionVariable* projectionVar =
        buffer->GetVariableByName(kModelPnProjectionName);
    ID3D11ShaderReflectionVariable* factorVar =
        buffer->GetVariableByName(kModelPnFactorName);
    if (projectionVar == nullptr || factorVar == nullptr)
        return E_FAIL;
    D3D11_SHADER_VARIABLE_DESC projectionDesc{};
    D3D11_SHADER_VARIABLE_DESC factorDesc{};
    hr = projectionVar->GetDesc(&projectionDesc);
    if (FAILED(hr))
        return hr;
    hr = factorVar->GetDesc(&factorDesc);
    if (FAILED(hr))
        return hr;
    if (projectionDesc.StartOffset != kModelPnProjectionOffset ||
        factorDesc.StartOffset != kModelPnFactorOffset)
        return E_INVALIDARG;
    return S_OK;
}

// Compiles one deferred-model PN hull/domain pair and validates its exact
// resource contract on the CPU: the full Worker C concatenation
// (level_gbuffer::source + level_model_shader::source + the rigid/skin
// deferredSource + level_model_pn::source), entries HSModel/DSModel,
// strictness + O3. Each stage must bind exactly b3 LevelModelPN
// (80 bytes, projection at 0, factor at 64) and nothing else.
// No GPU or device work.
inline HRESULT compileModelPatchStages(const char* tailSource, const char* tailName,
    Microsoft::WRL::ComPtr<ID3DBlob>& hsOut,
    Microsoft::WRL::ComPtr<ID3DBlob>& dsOut)
{
    hsOut.Reset();
    dsOut.Reset();
    if (tailSource == nullptr || tailName == nullptr)
        return E_POINTER;
    std::string full;
    try
    {
        full.reserve(sizeof(level_gbuffer::source) +
            sizeof(level_model_shader::source) +
            sizeof(level_model_pn::source) + 4);
        full += level_gbuffer::source;
        full += "\n";
        full += level_model_shader::source;
        full += "\n";
        full += tailSource;
        full += "\n";
        full += level_model_pn::source;
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
    constexpr UINT flags =
        D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    HRESULT hr = r5_shader::compile(full.c_str(), full.size(), tailName, nullptr,
        nullptr, kModelHsEntry, "hs_5_0", flags, 0, &hsOut, &errors);
    if (FAILED(hr) || !hsOut || hsOut->GetBufferSize() == 0)
        return FAILED(hr) ? hr : E_FAIL;
    hr = validatePnStage(hsOut->GetBufferPointer(), hsOut->GetBufferSize(),
        static_cast<UINT>(ShaderStage::Hull));
    if (FAILED(hr))
    {
        hsOut.Reset();
        return hr;
    }
    errors.Reset();
    hr = r5_shader::compile(full.c_str(), full.size(), tailName, nullptr, nullptr,
        kModelDsEntry, "ds_5_0", flags, 0, &dsOut, &errors);
    if (FAILED(hr) || !dsOut || dsOut->GetBufferSize() == 0)
    {
        hsOut.Reset();
        return FAILED(hr) ? hr : E_FAIL;
    }
    hr = validatePnStage(dsOut->GetBufferPointer(), dsOut->GetBufferSize(),
        static_cast<UINT>(ShaderStage::Domain));
    if (FAILED(hr))
    {
        hsOut.Reset();
        dsOut.Reset();
        return hr;
    }
    return S_OK;
}

// Builds the model root signature for one layout: b0 CBV (all), skin b1
// CBV (vertex only), b2 inline constants (all), six one-descriptor pixel
// SRV tables (t0..t5), one pixel sampler table (s0), b3 PN inline
// constants (all, last). Only the geometry stage is denied — hull and
// domain must see b3 — input-assembler layouts allowed, same discipline
// as the sibling passes otherwise.
inline HRESULT createModelRootSignature(ID3D12Device* device,
    const ModelRootLayout& layout, ID3D12RootSignature** out)
{
    if (out == nullptr)
        return E_POINTER;
    *out = nullptr;
    if (device == nullptr)
        return E_POINTER;
    if (layout.srvFirst + kModelTextureCount <= layout.srvFirst)
        return E_INVALIDARG;

    D3D12_DESCRIPTOR_RANGE srvRanges[kModelTextureCount]{};
    for (UINT i = 0; i < kModelTextureCount; ++i)
    {
        srvRanges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRanges[i].NumDescriptors = 1;
        srvRanges[i].BaseShaderRegister = i;
        srvRanges[i].RegisterSpace = 0;
        srvRanges[i].OffsetInDescriptorsFromTableStart = 0;
    }
    D3D12_DESCRIPTOR_RANGE samplerRange{};
    samplerRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
    samplerRange.NumDescriptors = 1;
    samplerRange.BaseShaderRegister = 0;
    samplerRange.RegisterSpace = 0;
    samplerRange.OffsetInDescriptorsFromTableStart = 0;

    D3D12_ROOT_PARAMETER params[kModelRootMaxParams]{};
    UINT count = 0;
    params[count].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[count].Descriptor.ShaderRegister = 0;
    params[count].Descriptor.RegisterSpace = 0;
    params[count].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    if (layout.b0 != count)
        return E_INVALIDARG;
    ++count;
    if (layout.hasB1)
    {
        params[count].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[count].Descriptor.ShaderRegister = 1;
        params[count].Descriptor.RegisterSpace = 0;
        params[count].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        if (layout.b1 != count)
            return E_INVALIDARG;
        ++count;
    }
    params[count].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[count].Constants.ShaderRegister = 2;
    params[count].Constants.RegisterSpace = 0;
    params[count].Constants.Num32BitValues = kModelRootDwords;
    params[count].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    if (layout.b2 != count)
        return E_INVALIDARG;
    ++count;
    for (UINT i = 0; i < kModelTextureCount; ++i)
    {
        params[count].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[count].DescriptorTable.NumDescriptorRanges = 1;
        params[count].DescriptorTable.pDescriptorRanges = &srvRanges[i];
        params[count].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        if (layout.srvFirst + i != count)
            return E_INVALIDARG;
        ++count;
    }
    params[count].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[count].DescriptorTable.NumDescriptorRanges = 1;
    params[count].DescriptorTable.pDescriptorRanges = &samplerRange;
    params[count].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    if (layout.sampler != count)
        return E_INVALIDARG;
    ++count;
    // PN constants last: 20 b3 DWORDs, visible to all stages so the
    // hull/domain pair of the patch PSO can read them.
    if (layout.b3 != count || count >= kModelRootMaxParams)
        return E_INVALIDARG;
    params[count].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[count].Constants.ShaderRegister = 3;
    params[count].Constants.RegisterSpace = 0;
    params[count].Constants.Num32BitValues = kModelPnDwords;
    params[count].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    ++count;
    if (count > kModelRootMaxParams)
        return E_INVALIDARG;

    D3D12_ROOT_SIGNATURE_DESC rsDesc{};
    rsDesc.NumParameters = count;
    rsDesc.pParameters = params;
    rsDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
                   D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;
    Microsoft::WRL::ComPtr<ID3DBlob> serialized;
    Microsoft::WRL::ComPtr<ID3DBlob> serializeErrors;
    HRESULT hr = D3D12SerializeRootSignature(&rsDesc,
        D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &serializeErrors);
    if (FAILED(hr) || !serialized || serialized->GetBufferSize() == 0)
        return FAILED(hr) ? hr : E_FAIL;
    hr = device->CreateRootSignature(0, serialized->GetBufferPointer(),
        serialized->GetBufferSize(), IID_PPV_ARGS(out));
    if (FAILED(hr) || *out == nullptr)
    {
        const HRESULT removed = device->GetDeviceRemovedReason();
        return FAILED(removed) ? removed : (FAILED(hr) ? hr : E_FAIL);
    }
    return S_OK;
}

// Deferred-model input elements: the legacy slot-0 position/normal pair
// is owned by each pass; these are the appended deferred-only slot-1
// elements (uv float2 @0, tangent float3 @8, binormal float3 @20,
// per-vertex, stride 32 via the cache vertex-buffer view).
inline constexpr D3D12_INPUT_ELEMENT_DESC kModelSlot1Elements[3] = {
    { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 1, 0,
        D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    { "TANGENT", 0, DXGI_FORMAT_R32G32B32_FLOAT, 1, 8,
        D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    { "BINORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 1, 20,
        D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
};

static_assert(sizeof(level_model_surface::Vertex) == 32,
    "model slot-1 stride must be 32 bytes");
static_assert(offsetof(level_model_surface::Vertex, uv) == 0,
    "model uv must sit at byte 0");
static_assert(offsetof(level_model_surface::Vertex, tangent) == 8,
    "model tangent must sit at byte 8");
static_assert(offsetof(level_model_surface::Vertex, binormal) == 20,
    "model binormal must sit at byte 20");

// Full deferred-model input layouts: the legacy slot-0 elements plus the
// deferred-only slot-1 model elements above. Returned storage is static.
struct ModelInputLayout
{
    const D3D12_INPUT_ELEMENT_DESC* elements = nullptr;
    UINT count = 0;
};

inline ModelInputLayout rigidModelInputLayout() noexcept
{
    static constexpr D3D12_INPUT_ELEMENT_DESC kInput[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 1, 0,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TANGENT", 0, DXGI_FORMAT_R32G32B32_FLOAT, 1, 8,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "BINORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 1, 20,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };
    return { kInput, static_cast<UINT>(std::size(kInput)) };
}

inline ModelInputLayout skinModelInputLayout() noexcept
{
    static constexpr D3D12_INPUT_ELEMENT_DESC kInput[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "BLENDINDICES", 0, DXGI_FORMAT_R16G16B16A16_UINT, 0, 24,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 1, 0,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TANGENT", 0, DXGI_FORMAT_R32G32B32_FLOAT, 1, 8,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "BINORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 1, 20,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };
    return { kInput, static_cast<UINT>(std::size(kInput)) };
}

// Same MRT/depth/rasterizer contract as the deferred passes: id R32_UINT,
// albedo/gloss RGBA8, PackPosition RGBA16F, D32_FLOAT depth LESS-write,
// one viewport/scissor, solid fill, no culling.
inline void fillModelPipelineDesc(D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc,
    ID3D12RootSignature* root, ID3DBlob* vs, ID3DBlob* ps,
    const D3D12_INPUT_ELEMENT_DESC* input, UINT inputCount)
{
    desc.pRootSignature = root;
    desc.VS.pShaderBytecode =
        vs != nullptr ? vs->GetBufferPointer() : nullptr;
    desc.VS.BytecodeLength = vs != nullptr ? vs->GetBufferSize() : 0;
    desc.PS.pShaderBytecode =
        ps != nullptr ? ps->GetBufferPointer() : nullptr;
    desc.PS.BytecodeLength = ps != nullptr ? ps->GetBufferSize() : 0;
    desc.InputLayout.pInputElementDescs = input;
    desc.InputLayout.NumElements = inputCount;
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
    desc.RasterizerState.CullMode = r5::sceneCullMode();
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.DepthStencilState.DepthEnable = TRUE;
    desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    desc.DepthStencilState.StencilReadMask = D3D12_DEFAULT_STENCIL_READ_MASK;
    desc.DepthStencilState.StencilWriteMask = D3D12_DEFAULT_STENCIL_WRITE_MASK;
    for (D3D12_DEPTH_STENCILOP_DESC* face : {
            &desc.DepthStencilState.FrontFace, &desc.DepthStencilState.BackFace })
    {
        face->StencilFailOp = D3D12_STENCIL_OP_KEEP;
        face->StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
        face->StencilPassOp = D3D12_STENCIL_OP_KEEP;
        face->StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    }
    desc.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = 3;
    desc.RTVFormats[0] = DXGI_FORMAT_R32_UINT;
    desc.RTVFormats[1] = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.RTVFormats[2] = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    desc.SampleDesc.Count = 1;
}

// Turns one deferred-model triangle description into its PN patch twin:
// same root, VS/PS, states and buffers, but PATCH topology with the
// compiled hull/domain pair. The caller fills the triangle description
// first with fillModelPipelineDesc.
inline void fillModelPatchDesc(D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc,
    ID3DBlob* hs, ID3DBlob* ds)
{
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH;
    desc.HS.pShaderBytecode = hs != nullptr ? hs->GetBufferPointer() : nullptr;
    desc.HS.BytecodeLength = hs != nullptr ? hs->GetBufferSize() : 0;
    desc.DS.pShaderBytecode = ds != nullptr ? ds->GetBufferPointer() : nullptr;
    desc.DS.BytecodeLength = ds != nullptr ? ds->GetBufferSize() : 0;
}

// Selects the per-draw pipeline and topology from the PN mode: the patch
// PSO with 3-control-point patch lists on PN bindings, the triangle PSO
// with triangle lists otherwise. Issues the API calls only when the
// selection changes (always on the first draw), so alternating PN and
// triangle draws share one root signature and one heap binding with no
// per-draw churn. Fail-closed on bad pointers.
inline HRESULT selectModelPso(ID3D12GraphicsCommandList* list, bool pn,
    ID3D12PipelineState* trianglePso, ID3D12PipelineState* patchPso,
    bool& currentPatch, bool& haveCurrent)
{
    if (list == nullptr || trianglePso == nullptr || patchPso == nullptr)
        return E_POINTER;
    if (!haveCurrent || pn != currentPatch)
    {
        list->SetPipelineState(pn ? patchPso : trianglePso);
        list->IASetPrimitiveTopology(pn ?
            D3D_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST :
            D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        currentPatch = pn;
        haveCurrent = true;
    }
    return S_OK;
}

// Heaps bound once per non-empty model stream: the resident ModelCache
// SRV heap plus the existing sampler heap. The sampler table handle is
// captured here so per-draw binds only touch the six model SRV tables.
struct ModelStreamBind
{
    ID3D12DescriptorHeap* heaps[2]{};
    D3D12_GPU_DESCRIPTOR_HANDLE sampler{};
};

inline HRESULT beginModelStream(ID3D12GraphicsCommandList* list,
    const ModelRootLayout& layout, ModelCache* models, ModelStreamBind& out)
{
    out = ModelStreamBind{};
    if (list == nullptr || models == nullptr)
        return E_POINTER;
    ID3D12DescriptorHeap* textures = nullptr;
    ID3D12DescriptorHeap* samplers = nullptr;
    HRESULT hr = textureTables(&textures, &samplers);
    if (FAILED(hr))
        return hr;
    if (samplers == nullptr)
        return E_FAIL;
    ID3D12DescriptorHeap* modelHeap = models->heap();
    if (modelHeap == nullptr)
        return R5_UNEXPECTED;
    out.heaps[0] = modelHeap;
    out.heaps[1] = samplers;
    list->SetDescriptorHeaps(2, out.heaps);
    out.sampler = samplers->GetGPUDescriptorHandleForHeapStart();
    list->SetGraphicsRootDescriptorTable(layout.sampler, out.sampler);
    return S_OK;
}

// Resolved per-draw model state: the 16 b2 DWORDs, the 20 b3 PN
// DWORDs, the six t0..t5 table handles and the verified slot-1 vertex
// view. Runs no uploads: every handle must already be resident. Unused
// stages bind the stage-0 image.
struct ModelDrawBind
{
    ModelRootConstants constants{};
    ModelPnConstants pn{};
    D3D12_GPU_DESCRIPTOR_HANDLE srvTables[kModelTextureCount]{};
    D3D12_VERTEX_BUFFER_VIEW modelVb{};
};

inline HRESULT resolveModelDraw(ModelCache* models,
    const level_model_surface::Binding& binding, bool hands,
    const float* deferredView, std::size_t replicaRows, ModelDrawBind& out,
    bool equipment = false)
{
    out = ModelDrawBind{};
    if (models == nullptr || deferredView == nullptr)
        return E_POINTER;
    // OGSR equipment uses the HUD camera even with ordinary model textures.
    // Keep the zero translation independent of the material (GPT-6.3 Astra).
    const bool hudMaterial = hands && (!equipment || binding.mode == level_model_surface::Mode::Hud);
    if (!level_model_surface::validateBinding(
            binding, hudMaterial, replicaRows, false))
        return E_INVALIDARG;
    fillModelRootConstants(out.constants, binding, deferredView, hands);
    fillModelPnConstants(out.pn, binding);

    D3D12_VERTEX_BUFFER_VIEW vbv{};
    HRESULT hr = models->lookup(binding.geometry.get(), vbv);
    if (FAILED(hr))
        return hr;
    constexpr std::uint64_t kStride =
        sizeof(level_model_surface::Vertex);
    if (vbv.StrideInBytes != kStride)
        return E_INVALIDARG;
    if (replicaRows == 0 ||
        replicaRows > (std::numeric_limits<UINT>::max)() / kStride)
        return E_INVALIDARG;
    if (vbv.SizeInBytes !=
        static_cast<UINT>(static_cast<std::uint64_t>(replicaRows) * kStride))
        return E_INVALIDARG;
    out.modelVb = vbv;

    const std::uint32_t stages =
        level_model_surface::stageCount(binding.mode);
    D3D12_GPU_DESCRIPTOR_HANDLE image0{};
    hr = models->lookup(binding.images[0].get(), image0);
    if (FAILED(hr))
        return hr;
    out.srvTables[0] = image0;
    for (UINT i = 1; i < kModelTextureCount; ++i)
    {
        if (i < stages)
        {
            hr = models->lookup(binding.images[i].get(), out.srvTables[i]);
            if (FAILED(hr))
                return hr;
        }
        else
        {
            out.srvTables[i] = image0;
        }
    }
    return S_OK;
}

// Issues the per-draw model state: b0 (+b1 on skin), the 16 b2 DWORDs,
// the 20 b3 PN DWORDs, the six SRV tables and the slot-1 model vertex
// buffer alongside the caller-bound slot 0. The sampler table was set
// once per stream.
inline void applyModelDraw(ID3D12GraphicsCommandList* list,
    const ModelRootLayout& layout, const ModelDrawBind& bind,
    D3D12_GPU_VIRTUAL_ADDRESS b0, D3D12_GPU_VIRTUAL_ADDRESS b1)
{
    list->SetGraphicsRootConstantBufferView(layout.b0, b0);
    if (layout.hasB1)
        list->SetGraphicsRootConstantBufferView(layout.b1, b1);
    list->SetGraphicsRoot32BitConstants(layout.b2, kModelRootDwords,
        &bind.constants, 0);
    list->SetGraphicsRoot32BitConstants(layout.b3, kModelPnDwords,
        &bind.pn, 0);
    for (UINT i = 0; i < kModelTextureCount; ++i)
    {
        list->SetGraphicsRootDescriptorTable(
            layout.srvFirst + i, bind.srvTables[i]);
    }
    list->IASetVertexBuffers(1, 1, &bind.modelVb);
}

} // namespace r5::native
