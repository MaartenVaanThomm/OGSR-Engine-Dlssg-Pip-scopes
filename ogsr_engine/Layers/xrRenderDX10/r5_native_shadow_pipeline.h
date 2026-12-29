#pragma once

// r5_native_shadow_pipeline.h — N7 M2 C shared static-depth PSOs.
//
// Standalone header-only unit. No PCH, no engine includes beyond
// ../../Include/level_shadow_shader.h — only the Windows SDK
// (d3d12.h, d3dcompiler.h), WRL and the C++ standard library. C++20,
// NOMINMAX, namespace r5::native. CPU-side helpers only: no submits,
// no draws, no waits; no exceptions escape; no global state. Link
// d3d12.lib (root-signature serialization, PSO creation) and
// d3dcompiler.lib (D3DCompile, D3DReflect).
//
// One ShadowPipeline owns one root signature and three depth-only PSOs
// over the D24_UNORM_S8_UINT shadow maps from r5_native_shadow_targets.h:
// opaque (uvOffset 0, no pixel shader, no culling) and two cutout
// variants (uvOffset 24/28, BACK cull, clockwise front, alpha-tested
// against the stage-0 albedo). A fourth local-light opaque PSO (uvOffset
// 0, same opaque VS/layout/root/depth, BACK cull, clockwise front) is
// created lazily by prepareLocal() for the recordLocal path, matching
// the pinned stock local-light front (BACK, clockwise). All PSOs share
// one signature:
// * slot 0: 17 root DWORDs for register b0, visible to all stages
//   (16 row-major transform words, then the alpha threshold);
// * slot 1: pixel descriptor table with a single t0 Texture2D SRV;
// * one static s0 sampler, pixel only: linear min/mag/mip, wrap,
//   bias 0 (opaque shaders declare no table bindings).
// Hull/domain/geometry stages are denied at the signature level and
// absent from every PSO; depth clip is enabled, depth bias is zero,
// depth tests LESS_EQUAL with writes ALL, stencil is disabled, and
// blending/rasterizer state is otherwise default.
//
// HLSL is the original level_shadow text (entries VSMain/PSMain, SM5,
// strict + O3, warnings as errors); every compiled stage is reflected
// before use, so a binding drift fails prepare() instead of drawing
// wrong. Fail-closed: a prepare() on a different device is rejected
// until reset(), and any failure releases every owned handle.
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

#include "../../Include/level_shadow_shader.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

class ShadowPipeline
{
public:
    ShadowPipeline() = default;
    ShadowPipeline(const ShadowPipeline&) = delete;
    ShadowPipeline& operator=(const ShadowPipeline&) = delete;
    ShadowPipeline(ShadowPipeline&&) noexcept = default;
    ShadowPipeline& operator=(ShadowPipeline&&) noexcept = default;
    ~ShadowPipeline() = default;

    // Compiles the level_shadow sources, reflects every stage, and
    // creates the root signature plus all three PSOs. Idempotent on the
    // same device; a different device reports E_UNEXPECTED and leaves
    // the owned state untouched until reset(). Any other failure
    // releases every owned handle (root() and pso() read null after).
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

        Microsoft::WRL::ComPtr<ID3DBlob> opaqueVS;
        Microsoft::WRL::ComPtr<ID3DBlob> cutoutVS;
        Microsoft::WRL::ComPtr<ID3DBlob> cutoutPS;
        HRESULT hr = compileStage(level_shadow::opaqueVS,
            level_shadow::vsEntry, level_shadow::vsProfile, &opaqueVS);
        if (FAILED(hr))
            return fail(hr);
        hr = compileStage(level_shadow::cutoutVS,
            level_shadow::vsEntry, level_shadow::vsProfile, &cutoutVS);
        if (FAILED(hr))
            return fail(hr);
        hr = compileStage(level_shadow::cutoutPS,
            level_shadow::psEntry, level_shadow::psProfile, &cutoutPS);
        if (FAILED(hr))
            return fail(hr);

        hr = reflectVertex(opaqueVS.Get());
        if (FAILED(hr))
            return fail(hr);
        hr = reflectVertex(cutoutVS.Get());
        if (FAILED(hr))
            return fail(hr);
        hr = reflectPixel(cutoutPS.Get());
        if (FAILED(hr))
            return fail(hr);

        hr = createRoot(device);
        if (FAILED(hr))
            return fail(hr);
        hr = createDepthOnly(device, opaqueVS.Get(), nullptr,
            kUvOpaque, &psos_[0]);
        if (FAILED(hr))
            return fail(hr);
        opaqueVS_ = opaqueVS;
        hr = createDepthOnly(device, cutoutVS.Get(), cutoutPS.Get(),
            kUvCutout0, &psos_[1]);
        if (FAILED(hr))
            return fail(hr);
        hr = createDepthOnly(device, cutoutVS.Get(), cutoutPS.Get(),
            kUvCutout1, &psos_[2]);
        if (FAILED(hr))
            return fail(hr);

        device_ = device;
        return S_OK;
    }

    // Creates the local-light opaque PSO (uvOffset 0, same compiled
    // opaque VS, layout, root and depth as the sun opaque PSO, except
    // BACK cull with a clockwise front) once the common prepare() has
    // succeeded. Idempotent on the same device; a different device or a
    // missing common prepare() reports E_UNEXPECTED. Compiles nothing:
    // reuses the retained opaque VS, so there is no per-light compile.
    // A failure leaves the three shared PSOs untouched (only the local
    // PSO stays null) so in-flight sun work keeps drawing. Call only
    // while the queue is idle for this instance.
    HRESULT prepareLocal(ID3D12Device* device) noexcept
    {
        if (device == nullptr)
            return E_INVALIDARG;
        if (!root_ || device_ == nullptr)
            return R5_UNEXPECTED;
        if (device != device_)
            return R5_UNEXPECTED;
        if (localOpaque_)
            return S_OK;
        if (!opaqueVS_ || opaqueVS_->GetBufferSize() == 0)
            return R5_UNEXPECTED;
        const HRESULT hr = createDepthOnly(device, opaqueVS_.Get(), nullptr,
            kUvOpaque, &localOpaque_, D3D12_CULL_MODE_BACK);
        if (FAILED(hr) || !localOpaque_)
        {
            localOpaque_.Reset();
            return FAILED(hr) ? hr : E_FAIL;
        }
        return S_OK;
    }

    // Releases every owned handle. Call only while the queue is idle
    // for this instance. Idempotent.
    void reset() noexcept
    {
        for (auto& pso : psos_)
            pso.Reset();
        localOpaque_.Reset();
        opaqueVS_.Reset();
        root_.Reset();
        device_ = nullptr;
    }

    ID3D12RootSignature* root() const noexcept
    {
        return root_.Get();
    }

    // 0 selects opaque, 24/28 the matching cutout PSO; anything else
    // (or an unprepared pipeline) reads null.
    ID3D12PipelineState* pso(UINT uvOffset) const noexcept
    {
        return pso(uvOffset, false);
    }

    // Local-light selector: opaque (uvOffset 0) reads the BACK-culled
    // local PSO once prepareLocal() succeeded, else null; cutout
    // (uvOffset 24/28) always reads the shared BACK cutout PSO on either
    // path. Anything else (or an unprepared pipeline) reads null.
    ID3D12PipelineState* pso(UINT uvOffset, bool local) const noexcept
    {
        if (!root_)
            return nullptr;
        if (uvOffset == kUvOpaque)
            return local ? localOpaque_.Get() : psos_[0].Get();
        if (uvOffset == kUvCutout0)
            return psos_[1].Get();
        if (uvOffset == kUvCutout1)
            return psos_[2].Get();
        return nullptr;
    }

private:
    static constexpr UINT kUvOpaque = 0;
    static constexpr UINT kUvCutout0 = 24;
    static constexpr UINT kUvCutout1 = 28;
    static constexpr UINT kConstDwords = 17;
    static constexpr UINT kReflectedBytes = 80;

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

    static HRESULT boundCBuffer(ID3D12ShaderReflection* refl)
    {
        if (refl == nullptr)
            return E_INVALIDARG;
        D3D12_SHADER_DESC desc{};
        HRESULT hr = refl->GetDesc(&desc);
        if (FAILED(hr))
            return hr;
        if (desc.ConstantBuffers != 1)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        ID3D12ShaderReflectionConstantBuffer* cb =
            refl->GetConstantBufferByIndex(0);
        if (cb == nullptr)
            return R5_UNEXPECTED;
        D3D12_SHADER_BUFFER_DESC buffer{};
        hr = cb->GetDesc(&buffer);
        if (FAILED(hr))
            return hr;
        if (buffer.Name == nullptr ||
            std::strcmp(buffer.Name, "ShadowConstants") != 0)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        // HLSL packs cbuffer members into 16-byte rows: the 64-byte
        // matrix fills 4 rows and the trailing float takes a fifth, so
        // reflection reports 80 bytes while only 68 are ever read. The
        // 17-DWORD root contract is unchanged; the variable offsets
        // below pin the accessed range.
        if (buffer.Size != kReflectedBytes || buffer.Variables != 2)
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

    // Vertex stages: exactly the 68-byte b0 cbuffer, nothing else.
    static HRESULT reflectVertex(ID3DBlob* code)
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
        D3D12_DESCRIPTOR_RANGE srvRange{};
        srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRange.NumDescriptors = 1;
        srvRange.BaseShaderRegister = 0;
        srvRange.RegisterSpace = 0;
        srvRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.ShaderRegister = 0;
        params[0].Constants.RegisterSpace = 0;
        params[0].Constants.Num32BitValues = kConstDwords;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable.NumDescriptorRanges = 1;
        params[1].DescriptorTable.pDescriptorRanges = &srvRange;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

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
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_VERSIONED_ROOT_SIGNATURE_DESC versioned{};
        versioned.Version = D3D_ROOT_SIGNATURE_VERSION_1_0;
        versioned.Desc_1_0.NumParameters = 2;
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
        ID3DBlob* ps, UINT uvOffset,
        Microsoft::WRL::ComPtr<ID3D12PipelineState>* out,
        D3D12_CULL_MODE opaqueCull = D3D12_CULL_MODE_NONE)
    {
        if (device == nullptr || vs == nullptr || out == nullptr)
            return E_INVALIDARG;
        if (ps == nullptr && uvOffset != kUvOpaque)
            return E_INVALIDARG;
        if (ps != nullptr &&
            uvOffset != kUvCutout0 && uvOffset != kUvCutout1)
            return E_INVALIDARG;
        if (ps == nullptr && opaqueCull != D3D12_CULL_MODE_NONE &&
            opaqueCull != D3D12_CULL_MODE_BACK)
            return E_INVALIDARG;

        D3D12_INPUT_ELEMENT_DESC layout[4]{};
        layout[0].SemanticName = "POSITION";
        layout[0].SemanticIndex = 0;
        layout[0].Format = DXGI_FORMAT_R32G32B32_FLOAT;
        layout[0].InputSlot = 0;
        layout[0].AlignedByteOffset = 0;
        layout[0].InputSlotClass =
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
        UINT elementCount = 1;
        if (ps != nullptr)
        {
            layout[1].SemanticName = "TANGENT";
            layout[1].SemanticIndex = 0;
            layout[1].Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            layout[1].InputSlot = 0;
            layout[1].AlignedByteOffset = 16;
            layout[1].InputSlotClass =
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
            layout[2].SemanticName = "BINORMAL";
            layout[2].SemanticIndex = 0;
            layout[2].Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            layout[2].InputSlot = 0;
            layout[2].AlignedByteOffset = 20;
            layout[2].InputSlotClass =
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
            layout[3].SemanticName = "TEXCOORD";
            layout[3].SemanticIndex = 0;
            layout[3].Format = DXGI_FORMAT_R16G16_SINT;
            layout[3].InputSlot = 0;
            layout[3].AlignedByteOffset = uvOffset;
            layout[3].InputSlotClass =
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
            elementCount = 4;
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
        desc.RasterizerState.CullMode = (ps != nullptr)
            ? D3D12_CULL_MODE_BACK
            : opaqueCull;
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
        desc.InputLayout.NumElements = elementCount;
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
    Microsoft::WRL::ComPtr<ID3DBlob> opaqueVS_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> localOpaque_;
};

} // namespace r5::native
