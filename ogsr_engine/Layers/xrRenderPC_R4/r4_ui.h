#pragma once
// R4 D3D11 independent UI reference renderer (N6 M4 worker C).
// Included from xrRenderDX10/dx10HW.cpp (H) after stdafx.h and
// ../xrRender/HW.h, so the global CHW HW and Msg are already declared.
// H calls r4diag::ui::render after a successful CHW::Present for sampled
// frames only: the portable level_ui::Frame (frozen interface in
// Include/level_ui.h, B) plus the identical CPU 'before' pixels are rendered
// through an isolated deferred D3D11 context on the same HW device used by
// r4_level_diagnostic.h, with independent IA, resources and shaders compiled
// from the shared frozen source (Include/level_ui_shader.h, A). Both
// shader stages are reflected against the frozen contract before any draw.
// The command list is executed with RestoreContextState=TRUE so the
// immediate context state is deferred and restored, exactly like the N2
// control draw. The result is read back respecting the staging row pitch
// into Result::after; Result::before, ::issued and ::digest carry the input
// frame, the actual issued draw count and the issued-order digest. Identical
// images (same shared pointer) share one texture within a frame. No resource
// cache is kept: this runs for samples only. No exposure or colour
// transfer is applied. Uploads happen exclusively through initial data or
// WRITE_DISCARD maps; no mapped upload is ever read. Any inconsistency fails
// closed with a LEVELUI error line and false.
// Author (N6 M4 UI reference): Mistral Large 4 (T3 Code)

#include "../../Include/r5_audit.h"
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include "../../Include/level_ui.h"
#include "../../Include/level_ui_shader.h"
#include "../../Include/r5_shader.h"

namespace r4diag {
namespace ui {
namespace detail {

using Microsoft::WRL::ComPtr;

static_assert(sizeof(level_ui::Vertex) == 20u, "level_ui::Vertex must be the packed 20-byte TL layout");

// FXC does not guarantee semantic-name casing (e.g. SV_Target), so compare
// case-insensitively and rely on SystemValueType for system semantics.
inline bool semanticNameEquals(const char* a, const char* b) {
    if (!a || !b) {
        return false;
    }
    while (*a && *b) {
        char ca = *a >= 'A' && *a <= 'Z' ? static_cast<char>(*a - 'A' + 'a') : *a;
        char cb = *b >= 'A' && *b <= 'Z' ? static_cast<char>(*b - 'A' + 'a') : *b;
        if (ca != cb) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == *b;
}

struct UiConstants {
    float invSize[2];
    uint32_t role;
    uint32_t pad;
};
static_assert(sizeof(UiConstants) == 16u, "UiConstants must match the frozen 16-byte b0");

struct ImageGpu {
    ComPtr<ID3D11Texture2D> tex;
    ComPtr<ID3D11ShaderResourceView> srv;
};

inline bool reflectConstants(ID3D11ShaderReflection* refl, const char* stage) {
    D3D11_SHADER_DESC desc{};
    if (FAILED(refl->GetDesc(&desc))) {
        Msg("LEVELUI error r4ui_reflect_desc_%s", stage);
        return false;
    }
    ID3D11ShaderReflectionConstantBuffer* cb = nullptr;
    for (UINT i = 0u; i < desc.ConstantBuffers; ++i) {
        ID3D11ShaderReflectionConstantBuffer* candidate = refl->GetConstantBufferByIndex(i);
        if (!candidate) {
            continue;
        }
        D3D11_SHADER_BUFFER_DESC cbd{};
        if (FAILED(candidate->GetDesc(&cbd)) || !cbd.Name) {
            continue;
        }
        D3D11_SHADER_INPUT_BIND_DESC bind{};
        if (SUCCEEDED(refl->GetResourceBindingDescByName(cbd.Name, &bind)) &&
            bind.Type == D3D_SIT_CBUFFER && bind.BindPoint == 0u && bind.BindCount == 1u) {
            cb = candidate;
            break;
        }
    }
    if (!cb) {
        Msg("LEVELUI error r4ui_reflect_cbuffer_b0_%s", stage);
        return false;
    }
    D3D11_SHADER_BUFFER_DESC cbDesc{};
    if (FAILED(cb->GetDesc(&cbDesc)) || cbDesc.Size != 16u) {
        Msg("LEVELUI error r4ui_reflect_cbuffer_size_%s", stage);
        return false;
    }
    auto checkVar = [&](const char* name, UINT offset, UINT size) {
        ID3D11ShaderReflectionVariable* var = cb->GetVariableByName(name);
        if (!var) {
            Msg("LEVELUI error r4ui_reflect_missing_var_%s_%s", stage, name);
            return false;
        }
        D3D11_SHADER_VARIABLE_DESC vd{};
        if (FAILED(var->GetDesc(&vd)) || vd.StartOffset != offset || vd.Size != size) {
            Msg("LEVELUI error r4ui_reflect_var_mismatch_%s_%s", stage, name);
            return false;
        }
        return true;
    };
    return checkVar("invSize", 0u, 8u) && checkVar("role", 8u, 4u) && checkVar("pad", 12u, 4u);
}

inline bool reflectVs(ID3DBlob* vsBlob) {
    ComPtr<ID3D11ShaderReflection> refl;
    HRESULT hr = D3DReflect(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), IID_PPV_ARGS(&refl));
    if (FAILED(hr) || !refl) {
        Msg("LEVELUI error r4ui_vs_reflect_failed_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    D3D11_SHADER_DESC desc{};
    if (FAILED(refl->GetDesc(&desc)) || desc.InputParameters != 3u) {
        Msg("LEVELUI error r4ui_vs_input_count");
        return false;
    }
    // Frozen IA contract: POSITION0 float2 @0, COLOR0 R8G8B8A8_UNORM @8,
    // TEXCOORD0 float2 @12. Check semantic, register, component type and
    // component masks, not just names.
    const char* names[3]{ "POSITION", "COLOR", "TEXCOORD" };
    const UINT8 masks[3]{ 0x3u, 0xFu, 0x3u }; // float2, rgba8, float2
    for (UINT i = 0u; i < 3u; ++i) {
        D3D11_SIGNATURE_PARAMETER_DESC pd{};
        if (FAILED(refl->GetInputParameterDesc(i, &pd)) || !pd.SemanticName ||
            !semanticNameEquals(pd.SemanticName, names[i]) || pd.SemanticIndex != 0u ||
            pd.Register != i || pd.ComponentType != D3D_REGISTER_COMPONENT_FLOAT32 ||
            pd.Mask != masks[i] || pd.ReadWriteMask != masks[i]) {
            Msg("LEVELUI error r4ui_vs_input_%u", i);
            return false;
        }
    }
    return reflectConstants(refl.Get(), "vs");
}

inline bool reflectPs(ID3DBlob* psBlob) {
    ComPtr<ID3D11ShaderReflection> refl;
    HRESULT hr = D3DReflect(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), IID_PPV_ARGS(&refl));
    if (FAILED(hr) || !refl) {
        Msg("LEVELUI error r4ui_ps_reflect_failed_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    // Frozen PS contract: exactly one Texture2D at slot t0 and one sampler
    // at slot s0. "t0"/"s0" are binding registers, not guaranteed variable
    // names, so enumerate the actually bound resources by index and require
    // the correct type, slot and bind count.
    D3D11_SHADER_DESC desc{};
    if (FAILED(refl->GetDesc(&desc))) {
        Msg("LEVELUI error r4ui_ps_reflect_desc");
        return false;
    }
    bool foundTexture = false;
    bool foundSampler = false;
    for (UINT i = 0u; i < desc.BoundResources; ++i) {
        D3D11_SHADER_INPUT_BIND_DESC bind{};
        if (FAILED(refl->GetResourceBindingDesc(i, &bind))) {
            Msg("LEVELUI error r4ui_ps_bind_desc_%u", i);
            return false;
        }
        if (bind.BindPoint == 0u && bind.BindCount == 1u) {
            if (bind.Type == D3D_SIT_CBUFFER) {
                continue; // frozen b0; verified separately by reflectConstants
            }
            if (bind.Type == D3D_SIT_TEXTURE && !foundTexture) {
                foundTexture = true;
            } else if (bind.Type == D3D_SIT_SAMPLER && !foundSampler) {
                foundSampler = true;
            } else {
                Msg("LEVELUI error r4ui_ps_bind_slot0_conflict_%u", i);
                return false;
            }
        }
    }
    if (!foundTexture) {
        Msg("LEVELUI error r4ui_ps_texture_binding");
        return false;
    }
    if (!foundSampler) {
        Msg("LEVELUI error r4ui_ps_sampler_binding");
        return false;
    }
    // Frozen PS output contract: single SV_TARGET0 float4 @0.
    if (desc.OutputParameters != 1u) {
        Msg("LEVELUI error r4ui_ps_output_count");
        return false;
    }
    D3D11_SIGNATURE_PARAMETER_DESC outPd{};
    if (FAILED(refl->GetOutputParameterDesc(0u, &outPd)) || !outPd.SemanticName ||
        outPd.SystemValueType != D3D_NAME_TARGET ||
        !semanticNameEquals(outPd.SemanticName, "SV_TARGET") || outPd.SemanticIndex != 0u ||
        outPd.Register != 0u || outPd.ComponentType != D3D_REGISTER_COMPONENT_FLOAT32 ||
        outPd.Mask != 0xFu) {
        Msg("LEVELUI error r4ui_ps_output_0");
        return false;
    }
    return reflectConstants(refl.Get(), "ps");
}

inline bool compileShaders(ID3D11Device* device, ComPtr<ID3D11VertexShader>& vs,
    ComPtr<ID3D11PixelShader>& ps, ComPtr<ID3D11InputLayout>& layout) {
    constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
    const size_t sourceLen = sizeof(level_ui::source) - 1u;

    ComPtr<ID3DBlob> vsBlob;
    ComPtr<ID3DBlob> psBlob;
    ComPtr<ID3DBlob> errBlob;

    HRESULT hr = r5_shader::compile(level_ui::source, sourceLen, "level_ui_shader.hlsl",
        nullptr, nullptr, "VSMain", "vs_5_0", flags, 0u, &vsBlob, &errBlob);
    if (FAILED(hr) || !vsBlob) {
        Msg("LEVELUI error r4ui_compile_vs_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    errBlob.Reset();
    hr = r5_shader::compile(level_ui::source, sourceLen, "level_ui_shader.hlsl",
        nullptr, nullptr, "PSMain", "ps_5_0", flags, 0u, &psBlob, &errBlob);
    if (FAILED(hr) || !psBlob) {
        Msg("LEVELUI error r4ui_compile_ps_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    if (!reflectVs(vsBlob.Get()) || !reflectPs(psBlob.Get())) {
        return false;
    }

    hr = device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vs);
    if (FAILED(hr) || !vs) {
        Msg("LEVELUI error r4ui_create_vs_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    hr = device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &ps);
    if (FAILED(hr) || !ps) {
        Msg("LEVELUI error r4ui_create_ps_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    const D3D11_INPUT_ELEMENT_DESC elems[3]{
        { "POSITION", 0u, DXGI_FORMAT_R32G32_FLOAT, 0u, 0u, D3D11_INPUT_PER_VERTEX_DATA, 0u },
        { "COLOR", 0u, DXGI_FORMAT_R8G8B8A8_UNORM, 0u, 8u, D3D11_INPUT_PER_VERTEX_DATA, 0u },
        { "TEXCOORD", 0u, DXGI_FORMAT_R32G32_FLOAT, 0u, 12u, D3D11_INPUT_PER_VERTEX_DATA, 0u },
    };
    hr = device->CreateInputLayout(elems, 3u, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &layout);
    if (FAILED(hr) || !layout) {
        Msg("LEVELUI error r4ui_create_input_layout_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    return true;
}

// The DEFAULT / BIND_RENDER_TARGET target is initialized directly from the
// exact CPU 'before' input bytes through initial data; no separate immutable
// upload texture and no CopyResource exist (D3D11On12 rejects the latter with
// E_INVALIDARG).
inline bool makeTarget(ID3D11Device* device, uint32_t width, uint32_t height,
    const std::vector<uint8_t>& before,
    ComPtr<ID3D11Texture2D>& rt, ComPtr<ID3D11RenderTargetView>& rtv,
    ComPtr<ID3D11Texture2D>& staging) {
    if (before.size() != static_cast<size_t>(width) * height * 4u) {
        Msg("LEVELUI error r4ui_before_size");
        return false;
    }
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1u;
    desc.ArraySize = 1u;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1u;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    D3D11_SUBRESOURCE_DATA init{};
    init.pSysMem = before.data();
    init.SysMemPitch = width * 4u;
    init.SysMemSlicePitch = width * height * 4u;
    HRESULT hr = device->CreateTexture2D(&desc, &init, &rt);
    if (FAILED(hr) || !rt) {
        Msg("LEVELUI error r4ui_create_rt_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    hr = device->CreateRenderTargetView(rt.Get(), nullptr, &rtv);
    if (FAILED(hr) || !rtv) {
        Msg("LEVELUI error r4ui_create_rtv_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0u;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = device->CreateTexture2D(&desc, nullptr, &staging);
    if (FAILED(hr) || !staging) {
        Msg("LEVELUI error r4ui_create_staging_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    return true;
}

// One texture per distinct image pointer within the frame; identical images
// are reused instead of re-uploaded.
inline bool resolveImage(ID3D11Device* device, const level_ui::Image& image,
    std::unordered_map<const level_ui::Image*, ImageGpu>& cache, ImageGpu& out) {
    auto it = cache.find(&image);
    if (it != cache.end()) {
        out = it->second;
        return true;
    }
    const size_t expected = static_cast<size_t>(image.width) * image.height * 4u;
    if (image.rgba.size() != expected) {
        Msg("LEVELUI error r4ui_image_size");
        return false;
    }
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = image.width;
    desc.Height = image.height;
    desc.MipLevels = 1u;
    desc.ArraySize = 1u;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1u;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    desc.CPUAccessFlags = 0u;
    D3D11_SUBRESOURCE_DATA init{};
    init.pSysMem = image.rgba.data();
    init.SysMemPitch = image.width * 4u;
    ImageGpu gpu;
    HRESULT hr = device->CreateTexture2D(&desc, &init, &gpu.tex);
    if (FAILED(hr) || !gpu.tex) {
        Msg("LEVELUI error r4ui_create_image_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = desc.Format;
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = 1u;
    hr = device->CreateShaderResourceView(gpu.tex.Get(), &srvDesc, &gpu.srv);
    if (FAILED(hr) || !gpu.srv) {
        Msg("LEVELUI error r4ui_create_image_srv_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    cache.emplace(&image, gpu);
    out = gpu;
    return true;
}

inline bool makeWhiteDummy(ID3D11Device* device, ImageGpu& out) {
    const uint8_t white[4]{ 255u, 255u, 255u, 255u };
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = 1u;
    desc.Height = 1u;
    desc.MipLevels = 1u;
    desc.ArraySize = 1u;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1u;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init{};
    init.pSysMem = white;
    init.SysMemPitch = 4u;
    HRESULT hr = device->CreateTexture2D(&desc, &init, &out.tex);
    if (FAILED(hr) || !out.tex) {
        Msg("LEVELUI error r4ui_create_white_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = desc.Format;
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = 1u;
    hr = device->CreateShaderResourceView(out.tex.Get(), &srvDesc, &out.srv);
    if (FAILED(hr) || !out.srv) {
        Msg("LEVELUI error r4ui_create_white_srv_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    return true;
}

} // namespace detail

// Independent D3D11 reference render of one sampled UI frame. Fails closed.
inline bool render(const level_ui::Frame& frame, const std::vector<uint8_t>& before, level_ui::Result& out) {
    out = level_ui::Result{};

    if (!level_ui::validate(frame)) {
        Msg("LEVELUI error r4ui_frame_validate");
        return false;
    }
    const size_t expectedBefore = static_cast<size_t>(frame.width) * frame.height * 4u;
    if (before.size() != expectedBefore) {
        Msg("LEVELUI error r4ui_before_size");
        return false;
    }

    ID3D11Device* device = HW.pDevice;
    ID3D11DeviceContext* immCtx = HW.get_context(CHW::IMM_CTX_ID);
    if (!device || !immCtx) {
        Msg("LEVELUI error r4ui_missing_d3d11_device");
        return false;
    }

    detail::ComPtr<ID3D11VertexShader> vs;
    detail::ComPtr<ID3D11PixelShader> ps;
    detail::ComPtr<ID3D11InputLayout> layout;
    if (!detail::compileShaders(device, vs, ps, layout)) {
        return false;
    }

    D3D11_RASTERIZER_DESC rsDesc{};
    rsDesc.FillMode = D3D11_FILL_SOLID;
    rsDesc.CullMode = D3D11_CULL_NONE;
    rsDesc.FrontCounterClockwise = FALSE;
    rsDesc.DepthClipEnable = FALSE;
    rsDesc.ScissorEnable = TRUE;
    detail::ComPtr<ID3D11RasterizerState> rasterizer;
    HRESULT hr = device->CreateRasterizerState(&rsDesc, &rasterizer);
    if (FAILED(hr) || !rasterizer) {
        Msg("LEVELUI error r4ui_create_rs_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    D3D11_DEPTH_STENCIL_DESC dsDesc{};
    dsDesc.DepthEnable = FALSE;
    dsDesc.StencilEnable = FALSE;
    detail::ComPtr<ID3D11DepthStencilState> depthStencil;
    hr = device->CreateDepthStencilState(&dsDesc, &depthStencil);
    if (FAILED(hr) || !depthStencil) {
        Msg("LEVELUI error r4ui_create_dss_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    // RGB straight SRC_ALPHA/INV_SRC_ALPHA ADD, alpha ONE/INV_SRC_ALPHA ADD.
    D3D11_BLEND_DESC bsDesc{};
    bsDesc.AlphaToCoverageEnable = FALSE;
    bsDesc.IndependentBlendEnable = FALSE;
    bsDesc.RenderTarget[0].BlendEnable = TRUE;
    bsDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bsDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bsDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bsDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bsDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bsDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bsDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    detail::ComPtr<ID3D11BlendState> blend;
    hr = device->CreateBlendState(&bsDesc, &blend);
    if (FAILED(hr) || !blend) {
        Msg("LEVELUI error r4ui_create_bs_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    D3D11_SAMPLER_DESC sampDesc{};
    sampDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    // Explicit safe values for a non-comparison linear clamp sampler:
    // ComparisonFunc is only meaningful for comparison filters, NEVER is the
    // safe explicit value; MaxAnisotropy must be in [1,16], 1 disables aniso.
    sampDesc.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sampDesc.MaxAnisotropy = 1u;
    sampDesc.MaxLOD = 0.0f; // mip0
    detail::ComPtr<ID3D11SamplerState> sampler;
    hr = device->CreateSamplerState(&sampDesc, &sampler);
    if (FAILED(hr) || !sampler) {
        Msg("LEVELUI error r4ui_create_sampler_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.ByteWidth = sizeof(detail::UiConstants);
    cbDesc.Usage = D3D11_USAGE_DYNAMIC;
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    detail::ComPtr<ID3D11Buffer> constantBuffer;
    hr = device->CreateBuffer(&cbDesc, nullptr, &constantBuffer);
    if (FAILED(hr) || !constantBuffer) {
        Msg("LEVELUI error r4ui_create_cb_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    detail::ComPtr<ID3D11Texture2D> rt;
    detail::ComPtr<ID3D11RenderTargetView> rtv;
    detail::ComPtr<ID3D11Texture2D> staging;
    if (!detail::makeTarget(device, frame.width, frame.height, before, rt, rtv, staging)) {
        return false;
    }
    detail::ImageGpu whiteDummy;
    if (!detail::makeWhiteDummy(device, whiteDummy)) {
        return false;
    }

    detail::ComPtr<ID3D11DeviceContext> deferred;
    hr = device->CreateDeferredContext(0u, &deferred);
    if (FAILED(hr) || !deferred) {
        Msg("LEVELUI error r4ui_create_deferred_ctx_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    const r5_audit::DiagnosticContextScope auditCapture(deferred.Get()); // released before the ComPtr

    // The target already holds the identical CPU 'before' pixels from initial
    // data; composite directly over them.
    ID3D11RenderTargetView* rtvPtr = rtv.Get();
    deferred->OMSetRenderTargets(1u, &rtvPtr, nullptr);
    deferred->OMSetDepthStencilState(depthStencil.Get(), 0u);
    deferred->OMSetBlendState(blend.Get(), nullptr, 0xFFFFFFFFu);
    deferred->RSSetState(rasterizer.Get());
    const D3D11_VIEWPORT vp{
        0.0f, 0.0f, static_cast<float>(frame.width), static_cast<float>(frame.height), 0.0f, 1.0f
    };
    deferred->RSSetViewports(1u, &vp);
    const D3D11_RECT fullScissor{ 0, 0, static_cast<LONG>(frame.width), static_cast<LONG>(frame.height) };
    deferred->RSSetScissorRects(1u, &fullScissor);
    deferred->IASetInputLayout(layout.Get());
    deferred->VSSetShader(vs.Get(), nullptr, 0u);
    deferred->PSSetShader(ps.Get(), nullptr, 0u);
    ID3D11Buffer* cbPtr = constantBuffer.Get();
    deferred->VSSetConstantBuffers(0u, 1u, &cbPtr);
    deferred->PSSetConstantBuffers(0u, 1u, &cbPtr);
    ID3D11SamplerState* sampPtr = sampler.Get();
    deferred->PSSetSamplers(0u, 1u, &sampPtr);

    std::unordered_map<const level_ui::Image*, detail::ImageGpu> imageCache;
    std::vector<detail::ComPtr<ID3D11Buffer>> vertexBuffers;
    vertexBuffers.reserve(frame.draws.size());

    // Assemble the actually issued Frame in draw order; each Draw is appended
    // immediately after its deferred->Draw so the hashed sequence is the real
    // issued order, not the input frame.
    level_ui::Frame issuedFrame{};
    issuedFrame.deviceFrame = frame.deviceFrame;
    issuedFrame.width = frame.width;
    issuedFrame.height = frame.height;
    issuedFrame.menu = frame.menu;
    issuedFrame.sample = frame.sample;
    issuedFrame.draws.reserve(frame.draws.size());

    uint32_t issued = 0u;
    for (const level_ui::Draw& draw : frame.draws) {
        if (draw.vertices.empty()) {
            Msg("LEVELUI error r4ui_empty_draw");
            return false;
        }

        D3D11_MAPPED_SUBRESOURCE mapped{};
        hr = deferred->Map(constantBuffer.Get(), 0u, D3D11_MAP_WRITE_DISCARD, 0u, &mapped);
        if (FAILED(hr) || !mapped.pData) {
            Msg("LEVELUI error r4ui_map_cb_0x%08x", static_cast<unsigned>(hr));
            return false;
        }
        auto* constants = static_cast<detail::UiConstants*>(mapped.pData);
        constants->invSize[0] = 1.0f / static_cast<float>(frame.width);
        constants->invSize[1] = 1.0f / static_cast<float>(frame.height);
        constants->role = static_cast<uint32_t>(draw.role);
        constants->pad = 0u;
        deferred->Unmap(constantBuffer.Get(), 0u);

        ID3D11ShaderResourceView* srvPtr = whiteDummy.srv.Get();
        if (draw.role != level_ui::Role::Reticle) {
            if (!draw.image) {
                Msg("LEVELUI error r4ui_missing_image");
                return false;
            }
            detail::ImageGpu gpu;
            if (!detail::resolveImage(device, *draw.image, imageCache, gpu)) {
                return false;
            }
            srvPtr = gpu.srv.Get();
        }
        deferred->PSSetShaderResources(0u, 1u, &srvPtr);

        D3D11_BUFFER_DESC vbDesc{};
        vbDesc.ByteWidth = static_cast<UINT>(draw.vertices.size() * sizeof(level_ui::Vertex));
        vbDesc.Usage = D3D11_USAGE_IMMUTABLE;
        vbDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        vbDesc.CPUAccessFlags = 0u; // never mappable: no upload readback path exists
        D3D11_SUBRESOURCE_DATA vbInit{};
        vbInit.pSysMem = draw.vertices.data();
        detail::ComPtr<ID3D11Buffer> vb;
        hr = device->CreateBuffer(&vbDesc, &vbInit, &vb);
        if (FAILED(hr) || !vb) {
            Msg("LEVELUI error r4ui_create_vb_0x%08x", static_cast<unsigned>(hr));
            return false;
        }
        vertexBuffers.push_back(vb);

        const UINT stride = sizeof(level_ui::Vertex);
        const UINT offset = 0u;
        ID3D11Buffer* vbPtr = vb.Get();
        deferred->IASetVertexBuffers(0u, 1u, &vbPtr, &stride, &offset);
        deferred->IASetPrimitiveTopology(
            draw.role == level_ui::Role::Reticle
                ? D3D11_PRIMITIVE_TOPOLOGY_LINELIST
                : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        const D3D11_RECT clip{
            static_cast<LONG>(draw.clip[0]), static_cast<LONG>(draw.clip[1]),
            static_cast<LONG>(draw.clip[2]), static_cast<LONG>(draw.clip[3])
        };
        deferred->RSSetScissorRects(1u, &clip);
        deferred->Draw(static_cast<UINT>(draw.vertices.size()), 0u);
        issuedFrame.draws.push_back(draw);
        ++issued;
    }
    if (issued != frame.draws.size() || issuedFrame.draws.size() != frame.draws.size()) {
        Msg("LEVELUI error r4ui_issued_count_mismatch");
        return false;
    }

    detail::ComPtr<ID3D11CommandList> cmdList;
    hr = deferred->FinishCommandList(FALSE, &cmdList);
    if (FAILED(hr) || !cmdList) {
        Msg("LEVELUI error r4ui_finish_cmdlist_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    // RestoreContextState=TRUE defers and restores the immediate context
    // state around the executed list, leaving no diagnostic state behind.
    immCtx->ExecuteCommandList(cmdList.Get(), TRUE);

    immCtx->CopyResource(staging.Get(), rt.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    hr = immCtx->Map(staging.Get(), 0u, D3D11_MAP_READ, 0u, &mapped);
    if (FAILED(hr) || !mapped.pData) {
        Msg("LEVELUI error r4ui_map_staging_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    const size_t rowBytes = static_cast<size_t>(frame.width) * 4u;
    if (static_cast<size_t>(mapped.RowPitch) < rowBytes) {
        immCtx->Unmap(staging.Get(), 0u);
        Msg("LEVELUI error r4ui_row_pitch_too_small");
        return false;
    }
    out.after.resize(rowBytes * static_cast<size_t>(frame.height));
    const auto* srcRows = static_cast<const uint8_t*>(mapped.pData);
    for (uint32_t y = 0u; y < frame.height; ++y) {
        std::memcpy(
            out.after.data() + static_cast<size_t>(y) * rowBytes,
            srcRows + static_cast<size_t>(y) * static_cast<size_t>(mapped.RowPitch),
            rowBytes);
    }
    immCtx->Unmap(staging.Get(), 0u);

    out.before = before;
    out.issued = issued;
    out.digest = level_ui::digest(issuedFrame);
    return true;
}

} // namespace ui
} // namespace r4diag
