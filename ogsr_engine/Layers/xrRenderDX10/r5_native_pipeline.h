#pragma once
#include "../../Include/r5_diag_gate.h"

// r5_native_pipeline.h — fixed-root-signature graphics PSO cache ("r5 native").
//
// Standalone header-only unit. No PCH, no engine includes — only the
// Windows SDK, WRL and the C++ standard library. C++20, NOMINMAX,
// namespace r5::native. Single render thread; no exceptions escape.
// Link d3d12.lib (D3D12SerializeRootSignature, PSO creation);
// r5_native_shader.h needs d3dcompiler.lib for D3DReflect.
//
// One PipelineCache owns exactly one fixed root signature, built once
// by init():
// * parameter 0: root CBV for register b0, visible to all stages;
// * parameter 1: descriptor table with a single SRV range for register
//   t0, pixel-shader only;
// * one static point-clamp sampler for register s0, pixel-shader only
//   (opaque-black border, comparison ALWAYS, LOD range [0, FLT_MAX]).
// Hull/domain/geometry stages are denied at the signature level, and
// input-assembler input layouts are allowed.
//
// A cached pipeline must fit that signature exactly:
// * VS and PS bytecode are required, nonempty and SM5.0 (checked by
//   reflection); GS/HS/DS must be absent;
// * each stage may use at most one cbuffer (b0); the single Texture2D
//   SRV (t0, exactly one descriptor) and sampler (s0, exactly one) are
//   pixel-shader only, matching root visibility, so a vertex shader
//   declaring either is rejected; anything else (other slots/counts/
//   dimensions, extra bindings) reports
//   HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
// * a b0 used by both stages must share name and byte size, since one
//   root CBV serves both stages;
// * empty caller binding vectors are accepted only when the shader
//   reflects no bindings.
//
// Failure model: init() reports E_INVALIDARG for a null device or zero
// capacity and E_UNEXPECTED when called twice; get() reports
// E_UNEXPECTED before init, E_INVALIDARG for a null `borrowed` out
// pointer, a foreign root signature, empty VS/PS bytecode, present
// GS/HS/DS, StreamOutput, CachedPSO, a nonzero node mask, non-NONE
// flags, inconsistent input layouts, unknown active formats, missing
// targets, invalid sample counts, non-finite rasterizer state,
// out-of-range counts or invalid topology/strip-cut values, and
// binding mismatches (checked on hits too); HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED) for shaders or
// bindings the fixed signature cannot represent; E_OUTOFMEMORY when a
// miss finds the cache full (no eviction). Reflection failures
// propagate the reflectShader status; failed creations propagate the
// device status, preferring GetDeviceRemovedReason when the device is
// gone. Failed get() calls store nothing and leave *borrowed null.
//
// The key compares every supported field plus the raw bytecode and
// owned copies of the input semantic strings — no pointers, no struct
// padding, no digest-only equivalence. Linear search is used (the
// cache is small). Hits allocate nothing and run no reflection. Every
// validation runs before any device work. Borrowed PSOs stay valid
// until reset(); the borrowed root stays valid for the cache lifetime.
// reset() releases every PSO and zeroes size/hits but keeps the root
// signature; call it after GPU idle only.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <shellapi.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <string>
#include <utility>
#include <vector>

#include "r5_native_shader.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

// N8 M1 FP16 fix: the live colour target format for this process,
// chosen by the exact -level_grade_present token (FP16) or the
// historical RGBA8. PSO RTV formats that write the colour target
// must use this so they can never disagree with the target the
// backend created.
inline DXGI_FORMAT liveColorFormat()
{
    static const bool grade = [] {
        int argc = 0;
        LPWSTR* const argv = r5_diag_gate::argv(&argc);
        if (!argv)
            return false;
        bool found = false;
        for (int i = 1; i < argc; ++i)
            if (std::wcscmp(argv[i], L"-level_grade_present") == 0)
                found = true;
        LocalFree(argv);
        return found;
    }();
    return grade ? DXGI_FORMAT_R16G16B16A16_FLOAT
                 : DXGI_FORMAT_R8G8B8A8_UNORM;
}

class PipelineCache
{
public:
    PipelineCache() = default;
    ~PipelineCache() { reset(); }

    PipelineCache(const PipelineCache&) = delete;
    PipelineCache& operator=(const PipelineCache&) = delete;

    PipelineCache(PipelineCache&&) = delete;
    PipelineCache& operator=(PipelineCache&&) = delete;

    // Builds the fixed root signature once and reserves `capacity` PSO
    // slots. Rejects re-init while live; reset() first is not enough —
    // init() is single-shot and the root signature is never rebuilt.
    HRESULT init(ID3D12Device* device, UINT capacity)
    {
        if (initialized_)
            return R5_UNEXPECTED;
        if (device == nullptr || capacity == 0)
            return E_INVALIDARG;
        try
        {
            D3D12_DESCRIPTOR_RANGE srvRange{};
            srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            srvRange.NumDescriptors = 1;
            srvRange.BaseShaderRegister = 0;
            srvRange.RegisterSpace = 0;
            srvRange.OffsetInDescriptorsFromTableStart = 0;

            D3D12_ROOT_PARAMETER params[2]{};
            params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            params[0].Descriptor.ShaderRegister = 0;
            params[0].Descriptor.RegisterSpace = 0;
            params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
            params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            params[1].DescriptorTable.NumDescriptorRanges = 1;
            params[1].DescriptorTable.pDescriptorRanges = &srvRange;
            params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

            D3D12_STATIC_SAMPLER_DESC sampler{};
            sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
            sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            sampler.MipLODBias = 0.0f;
            sampler.MaxAnisotropy = 1;
            sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
            sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK;
            sampler.MinLOD = 0.0f;
            sampler.MaxLOD = D3D12_FLOAT32_MAX;
            sampler.ShaderRegister = 0;
            sampler.RegisterSpace = 0;
            sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

            D3D12_ROOT_SIGNATURE_DESC rsDesc{};
            rsDesc.NumParameters = 2;
            rsDesc.pParameters = params;
            rsDesc.NumStaticSamplers = 1;
            rsDesc.pStaticSamplers = &sampler;
            rsDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
                           D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
                           D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
                           D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;

            Microsoft::WRL::ComPtr<ID3DBlob> blob;
            Microsoft::WRL::ComPtr<ID3DBlob> errors;
            HRESULT hr = D3D12SerializeRootSignature(&rsDesc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors);
            if (FAILED(hr) || !blob || blob->GetBufferSize() == 0)
                return FAILED(hr) ? hr : E_FAIL;

            Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
            hr = device->CreateRootSignature(
                0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root));
            if (FAILED(hr) || !root)
            {
                const HRESULT removed = device->GetDeviceRemovedReason();
                return FAILED(removed) ? removed : (FAILED(hr) ? hr : E_FAIL);
            }

            entries_.reserve(capacity);
            device_ = device;
            root_ = root;
            capacity_ = capacity;
            initialized_ = true;
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            return E_OUTOFMEMORY;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    // Borrowed root signature; valid for the cache lifetime (reset()
    // keeps it). Null before init().
    ID3D12RootSignature* root() const { return root_.Get(); }

    // Returns the PSO for an exact key match (hit) or reflects,
    // validates, creates and stores it (miss). Supplied named bindings
    // are checked against stored reflection on hits too. The returned
    // pointer is borrowed: no AddRef, valid until reset().
    HRESULT get(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc, const std::vector<ShaderBinding>& vs,
        const std::vector<ShaderBinding>& ps, ID3D12PipelineState** borrowed)
    {
        if (borrowed == nullptr)
            return E_INVALIDARG;
        *borrowed = nullptr;
        if (!initialized_ || !device_ || !root_)
            return R5_UNEXPECTED;
        HRESULT hr = ValidateDesc(desc, root_.Get());
        if (FAILED(hr))
            return hr;

        for (Entry& e : entries_)
        {
            if (!Matches(e.key, desc))
                continue;
            hr = validateBindings(e.vsInfo, vs);
            if (FAILED(hr))
                return hr;
            hr = validateBindings(e.psInfo, ps);
            if (FAILED(hr))
                return hr;
            ++hits_;
            *borrowed = e.pso.Get();
            return S_OK;
        }

        try
        {
            ShaderInfo vsInfo;
            hr = reflectShader(desc.VS.pShaderBytecode, desc.VS.BytecodeLength,
                static_cast<UINT>(ShaderStage::Vertex), vsInfo);
            if (FAILED(hr))
                return hr;
            hr = validateBindings(vsInfo, vs);
            if (FAILED(hr))
                return hr;
            hr = EnforceStageSignature(vsInfo, false);
            if (FAILED(hr))
                return hr;

            ShaderInfo psInfo;
            hr = reflectShader(desc.PS.pShaderBytecode, desc.PS.BytecodeLength,
                static_cast<UINT>(ShaderStage::Pixel), psInfo);
            if (FAILED(hr))
                return hr;
            hr = validateBindings(psInfo, ps);
            if (FAILED(hr))
                return hr;
            hr = EnforceStageSignature(psInfo, true);
            if (FAILED(hr))
                return hr;
            hr = EnforceSharedCBuffer(vsInfo, psInfo);
            if (FAILED(hr))
                return hr;

            if (entries_.size() >= capacity_)
                return E_OUTOFMEMORY;

            PipelineKey key;
            BuildKey(desc, key);

            Microsoft::WRL::ComPtr<ID3D12PipelineState> pso;
            hr = r5_shader::graphicsPipeline(device_.Get(), &desc, IID_PPV_ARGS(&pso));
            if (FAILED(hr) || !pso)
            {
                const HRESULT removed = device_->GetDeviceRemovedReason();
                return FAILED(removed) ? removed : (FAILED(hr) ? hr : E_FAIL);
            }

            ID3D12PipelineState* raw = pso.Get();
            Entry e;
            e.key = std::move(key);
            e.vsInfo = std::move(vsInfo);
            e.psInfo = std::move(psInfo);
            e.pso = pso;
            entries_.push_back(std::move(e));
            *borrowed = raw;
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            return E_OUTOFMEMORY;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    UINT size() const { return static_cast<UINT>(entries_.size()); }
    UINT64 hits() const { return hits_; }

    // Releases every PSO and zeroes size/hits; keeps the root
    // signature. Call after GPU idle only: borrowed PSOs dangle.
    void reset()
    {
        try
        {
            entries_.clear();
            hits_ = 0;
        }
        catch (...)
        {
        }
    }

private:
    struct InputElementKey
    {
        std::string semantic;
        UINT semanticIndex = 0;
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        UINT inputSlot = 0;
        UINT alignedByteOffset = 0;
        D3D12_INPUT_CLASSIFICATION slotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
        UINT instanceDataStepRate = 0;
    };

    struct PipelineKey
    {
        std::vector<std::uint8_t> vsBytes;
        std::vector<std::uint8_t> psBytes;
        std::vector<InputElementKey> inputs;
        D3D12_BLEND_DESC blend{};
        D3D12_RASTERIZER_DESC rasterizer{};
        D3D12_DEPTH_STENCIL_DESC depthStencil{};
        UINT sampleMask = 0;
        D3D12_INDEX_BUFFER_STRIP_CUT_VALUE stripCut = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
        D3D12_PRIMITIVE_TOPOLOGY_TYPE topology = D3D12_PRIMITIVE_TOPOLOGY_TYPE_UNDEFINED;
        UINT numRenderTargets = 0;
        DXGI_FORMAT rtvFormats[D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
        DXGI_FORMAT dsvFormat = DXGI_FORMAT_UNKNOWN;
        DXGI_SAMPLE_DESC sampleDesc{};
    };

    struct Entry
    {
        PipelineKey key;
        ShaderInfo vsInfo;
        ShaderInfo psInfo;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> pso;
    };

    // Rejects everything the fixed signature cannot represent, before
    // any device work. E_INVALIDARG for malformed input, never a
    // default substitution: the caller owns every field.
    static HRESULT ValidateDesc(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc, ID3D12RootSignature* root)
    {
        if (root == nullptr || desc.pRootSignature != root)
            return E_INVALIDARG;
        if (desc.VS.pShaderBytecode == nullptr || desc.VS.BytecodeLength == 0)
            return E_INVALIDARG;
        if (desc.PS.pShaderBytecode == nullptr || desc.PS.BytecodeLength == 0)
            return E_INVALIDARG;
        if (desc.DS.pShaderBytecode != nullptr || desc.DS.BytecodeLength != 0)
            return E_INVALIDARG;
        if (desc.HS.pShaderBytecode != nullptr || desc.HS.BytecodeLength != 0)
            return E_INVALIDARG;
        if (desc.GS.pShaderBytecode != nullptr || desc.GS.BytecodeLength != 0)
            return E_INVALIDARG;
        if (desc.StreamOutput.pSODeclaration != nullptr || desc.StreamOutput.NumEntries != 0 ||
            desc.StreamOutput.pBufferStrides != nullptr || desc.StreamOutput.NumStrides != 0 ||
            desc.StreamOutput.RasterizedStream != 0)
            return E_INVALIDARG;
        if (desc.CachedPSO.pCachedBlob != nullptr || desc.CachedPSO.CachedBlobSizeInBytes != 0)
            return E_INVALIDARG;
        if (desc.NodeMask != 0)
            return E_INVALIDARG;
        if (desc.Flags != D3D12_PIPELINE_STATE_FLAG_NONE)
            return E_INVALIDARG;
        if (desc.InputLayout.NumElements > D3D12_IA_VERTEX_INPUT_STRUCTURE_ELEMENT_COUNT)
            return E_INVALIDARG;
        if (desc.InputLayout.NumElements > 0)
        {
            if (desc.InputLayout.pInputElementDescs == nullptr)
                return E_INVALIDARG;
            for (UINT i = 0; i < desc.InputLayout.NumElements; ++i)
            {
                const D3D12_INPUT_ELEMENT_DESC& e = desc.InputLayout.pInputElementDescs[i];
                if (e.SemanticName == nullptr || e.SemanticName[0] == '\0')
                    return E_INVALIDARG;
                if (e.InputSlot >= D3D12_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT)
                    return E_INVALIDARG;
                if (e.InputSlotClass != D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA &&
                    e.InputSlotClass != D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA)
                    return E_INVALIDARG;
            }
        }
        if (desc.NumRenderTargets > D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT)
            return E_INVALIDARG;
        for (UINT i = 0; i < desc.NumRenderTargets; ++i)
            if (desc.RTVFormats[i] == DXGI_FORMAT_UNKNOWN)
                return E_INVALIDARG;
        if (desc.NumRenderTargets == 0 && desc.DSVFormat == DXGI_FORMAT_UNKNOWN)
            return E_INVALIDARG;
        if (desc.SampleDesc.Count != 1 && desc.SampleDesc.Count != 2 && desc.SampleDesc.Count != 4 &&
            desc.SampleDesc.Count != 8 && desc.SampleDesc.Count != 16 && desc.SampleDesc.Count != 32)
            return E_INVALIDARG;
        if (desc.PrimitiveTopologyType != D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT &&
            desc.PrimitiveTopologyType != D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE &&
            desc.PrimitiveTopologyType != D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE)
            return E_INVALIDARG;
        if (desc.IBStripCutValue != D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED &&
            desc.IBStripCutValue != D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_0xFFFF &&
            desc.IBStripCutValue != D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_0xFFFFFFFF)
            return E_INVALIDARG;
        if (!std::isfinite(desc.RasterizerState.DepthBiasClamp) ||
            !std::isfinite(desc.RasterizerState.SlopeScaledDepthBias))
            return E_INVALIDARG;
        if (desc.RasterizerState.ForcedSampleCount != 0 && desc.RasterizerState.ForcedSampleCount != 1 &&
            desc.RasterizerState.ForcedSampleCount != 2 && desc.RasterizerState.ForcedSampleCount != 4 &&
            desc.RasterizerState.ForcedSampleCount != 8 && desc.RasterizerState.ForcedSampleCount != 16)
            return E_INVALIDARG;
        return S_OK;
    }

    // One cbuffer (b0) at most per stage, plus — pixel-shader only,
    // matching root visibility — one Texture2D SRV (t0, single
    // descriptor) and one sampler (s0, single). Anything else is not
    // representable with the fixed signature.
    static HRESULT EnforceStageSignature(const ShaderInfo& info, bool isPixelStage)
    {
        bool hasCBuffer = false;
        bool hasSrv = false;
        bool hasSampler = false;
        for (const ShaderBinding& b : info.bindings)
        {
            if (b.type == D3D_SIT_CBUFFER)
            {
                if (hasCBuffer || b.slot != 0 || b.count != 1)
                    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
                hasCBuffer = true;
            }
            else if (b.type == D3D_SIT_TEXTURE)
            {
                if (!isPixelStage || hasSrv || b.dimension != D3D_SRV_DIMENSION_TEXTURE2D || b.slot != 0 ||
                    b.count != 1)
                    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
                hasSrv = true;
            }
            else if (b.type == D3D_SIT_SAMPLER)
            {
                if (!isPixelStage || hasSampler || b.slot != 0 || b.count != 1)
                    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
                hasSampler = true;
            }
            else
            {
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            }
        }
        return S_OK;
    }

    // One root CBV serves both stages: a b0 used on both sides must
    // name the same buffer with the same size.
    static HRESULT EnforceSharedCBuffer(const ShaderInfo& vsInfo, const ShaderInfo& psInfo)
    {
        const ShaderBinding* vsCb = nullptr;
        const ShaderBinding* psCb = nullptr;
        for (const ShaderBinding& b : vsInfo.bindings)
            if (b.type == D3D_SIT_CBUFFER)
                vsCb = &b;
        for (const ShaderBinding& b : psInfo.bindings)
            if (b.type == D3D_SIT_CBUFFER)
                psCb = &b;
        if (vsCb != nullptr && psCb != nullptr)
            if (vsCb->name != psCb->name || vsCb->bytes != psCb->bytes)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        return S_OK;
    }

    static void BuildKey(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc, PipelineKey& key)
    {
        const auto* vsBegin = static_cast<const std::uint8_t*>(desc.VS.pShaderBytecode);
        key.vsBytes.assign(vsBegin, vsBegin + desc.VS.BytecodeLength);
        const auto* psBegin = static_cast<const std::uint8_t*>(desc.PS.pShaderBytecode);
        key.psBytes.assign(psBegin, psBegin + desc.PS.BytecodeLength);
        key.inputs.clear();
        key.inputs.reserve(desc.InputLayout.NumElements);
        for (UINT i = 0; i < desc.InputLayout.NumElements; ++i)
        {
            const D3D12_INPUT_ELEMENT_DESC& src = desc.InputLayout.pInputElementDescs[i];
            InputElementKey dst;
            dst.semantic = src.SemanticName;
            dst.semanticIndex = src.SemanticIndex;
            dst.format = src.Format;
            dst.inputSlot = src.InputSlot;
            dst.alignedByteOffset = src.AlignedByteOffset;
            dst.slotClass = src.InputSlotClass;
            dst.instanceDataStepRate = src.InstanceDataStepRate;
            key.inputs.push_back(std::move(dst));
        }
        key.blend = desc.BlendState;
        key.rasterizer = desc.RasterizerState;
        key.depthStencil = desc.DepthStencilState;
        key.sampleMask = desc.SampleMask;
        key.stripCut = desc.IBStripCutValue;
        key.topology = desc.PrimitiveTopologyType;
        key.numRenderTargets = desc.NumRenderTargets;
        for (UINT i = 0; i < D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
            key.rtvFormats[i] = desc.RTVFormats[i];
        key.dsvFormat = desc.DSVFormat;
        key.sampleDesc = desc.SampleDesc;
    }

    static bool SameBytes(const std::vector<std::uint8_t>& stored, const void* data, SIZE_T size)
    {
        if (stored.size() != size || data == nullptr)
            return stored.empty() && size == 0;
        return size == 0 || std::memcmp(stored.data(), data, size) == 0;
    }

    static bool SameTarget(const D3D12_RENDER_TARGET_BLEND_DESC& a, const D3D12_RENDER_TARGET_BLEND_DESC& b)
    {
        return a.BlendEnable == b.BlendEnable && a.LogicOpEnable == b.LogicOpEnable &&
               a.SrcBlend == b.SrcBlend && a.DestBlend == b.DestBlend && a.BlendOp == b.BlendOp &&
               a.SrcBlendAlpha == b.SrcBlendAlpha && a.DestBlendAlpha == b.DestBlendAlpha &&
               a.BlendOpAlpha == b.BlendOpAlpha && a.LogicOp == b.LogicOp &&
               a.RenderTargetWriteMask == b.RenderTargetWriteMask;
    }

    static bool SameBlend(const D3D12_BLEND_DESC& a, const D3D12_BLEND_DESC& b)
    {
        if (a.AlphaToCoverageEnable != b.AlphaToCoverageEnable ||
            a.IndependentBlendEnable != b.IndependentBlendEnable)
            return false;
        for (UINT i = 0; i < D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
            if (!SameTarget(a.RenderTarget[i], b.RenderTarget[i]))
                return false;
        return true;
    }

    static bool SameRasterizer(const D3D12_RASTERIZER_DESC& a, const D3D12_RASTERIZER_DESC& b)
    {
        return a.FillMode == b.FillMode && a.CullMode == b.CullMode &&
               a.FrontCounterClockwise == b.FrontCounterClockwise && a.DepthBias == b.DepthBias &&
               a.DepthBiasClamp == b.DepthBiasClamp && a.SlopeScaledDepthBias == b.SlopeScaledDepthBias &&
               a.DepthClipEnable == b.DepthClipEnable && a.MultisampleEnable == b.MultisampleEnable &&
               a.AntialiasedLineEnable == b.AntialiasedLineEnable &&
               a.ForcedSampleCount == b.ForcedSampleCount && a.ConservativeRaster == b.ConservativeRaster;
    }

    static bool SameDepthStencilOp(const D3D12_DEPTH_STENCILOP_DESC& a, const D3D12_DEPTH_STENCILOP_DESC& b)
    {
        return a.StencilFailOp == b.StencilFailOp && a.StencilDepthFailOp == b.StencilDepthFailOp &&
               a.StencilPassOp == b.StencilPassOp && a.StencilFunc == b.StencilFunc;
    }

    static bool SameDepthStencil(const D3D12_DEPTH_STENCIL_DESC& a, const D3D12_DEPTH_STENCIL_DESC& b)
    {
        return a.DepthEnable == b.DepthEnable && a.DepthWriteMask == b.DepthWriteMask &&
               a.DepthFunc == b.DepthFunc && a.StencilEnable == b.StencilEnable &&
               a.StencilReadMask == b.StencilReadMask && a.StencilWriteMask == b.StencilWriteMask &&
               SameDepthStencilOp(a.FrontFace, b.FrontFace) &&
               SameDepthStencilOp(a.BackFace, b.BackFace);
    }

    // Exact match on every supported field and byte. Precondition: desc
    // already passed ValidateDesc (non-null bytecode and semantics).
    static bool Matches(const PipelineKey& key, const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc)
    {
        if (!SameBytes(key.vsBytes, desc.VS.pShaderBytecode, desc.VS.BytecodeLength) ||
            !SameBytes(key.psBytes, desc.PS.pShaderBytecode, desc.PS.BytecodeLength))
            return false;
        if (!SameBlend(key.blend, desc.BlendState) || !SameRasterizer(key.rasterizer, desc.RasterizerState) ||
            !SameDepthStencil(key.depthStencil, desc.DepthStencilState))
            return false;
        if (key.sampleMask != desc.SampleMask || key.stripCut != desc.IBStripCutValue ||
            key.topology != desc.PrimitiveTopologyType || key.numRenderTargets != desc.NumRenderTargets)
            return false;
        for (UINT i = 0; i < D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
            if (key.rtvFormats[i] != desc.RTVFormats[i])
                return false;
        if (key.dsvFormat != desc.DSVFormat || key.sampleDesc.Count != desc.SampleDesc.Count ||
            key.sampleDesc.Quality != desc.SampleDesc.Quality)
            return false;
        if (key.inputs.size() != desc.InputLayout.NumElements)
            return false;
        for (size_t i = 0; i < key.inputs.size(); ++i)
        {
            const InputElementKey& want = key.inputs[i];
            const D3D12_INPUT_ELEMENT_DESC& have = desc.InputLayout.pInputElementDescs[i];
            if (want.semantic != have.SemanticName || want.semanticIndex != have.SemanticIndex ||
                want.format != have.Format || want.inputSlot != have.InputSlot ||
                want.alignedByteOffset != have.AlignedByteOffset || want.slotClass != have.InputSlotClass ||
                want.instanceDataStepRate != have.InstanceDataStepRate)
                return false;
        }
        return true;
    }

    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    std::vector<Entry> entries_;
    UINT capacity_ = 0;
    UINT64 hits_ = 0;
    bool initialized_ = false;
};

} // namespace r5::native
