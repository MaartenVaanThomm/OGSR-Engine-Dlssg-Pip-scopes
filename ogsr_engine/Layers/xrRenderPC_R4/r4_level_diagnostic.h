#pragma once
// R4 D3D11 reference level diagnostic backend (N2 M2/M3).
// Included in engine PCH context (r4_R_render.cpp via level_view_bridge.h after r4.h).
// N4 M2 adds the surface mode: when level_surface::instance() is ready (the
// R4 live_control -level_surface load completed cleanly), submit() renders
// the view through the shared reduced surface shader (level_surface_shader.h,
// the exact source and both UV-offset input layouts of the native adapter)
// instead of the N2 material diagnostic: per draw it resolves the binding,
// binds the six control SRVs from the r4surface factory, the wrap aniso
// sampler, the 176-byte (N4 M4) constants and the typed MRT pair. Draw order, the
// ten-word issued receipt, target formats, readback and file paths are
// unchanged. The deferred context plus ExecuteCommandList(RestoreContextState)
// follow the existing isolated N2 control draw, so no control resource leaks
// into the normal path. Levels without the surface catalog keep the exact
// legacy path below.
// N4 M3 adds the foliage mode on top of the surface path: when a view carries
// level_view::View::foliage, its tree draws (visual types 7/11, bijective with
// the level_view::View::trees batches by dense ordinal) render through the
// shared VSTree entry of the same shader source with a per-draw instance
// buffer (four float4 rows, 64-byte stride, slot 1) and DrawIndexedInstanced;
// the VSTree entry is compiled only inside foliage mode. Every foliage view
// additionally writes <view>.trees: the submitted instance words in hash
// order, zero bytes when no tree drew; other modes write no such file. Draw
// order, the ten-word issued receipt, targets, readback and all earlier modes
// keep their exact behavior.
// N4 M4 atmosphere mode on top of the surface path: when the view is lit
// (level_view::View::lit with a validated level_view::View::atmosphere), the
// shared surface source's VSSky/PSSky fullscreen triangle (SV_VertexID, no IA
// inputs) is drawn once before any geometry, right after the clears, into the
// same ID and colour MRTs with ID 0 and alpha 1, with no DSV bound, no depth
// write, no blending and the same viewport and scissor; the IA layout, both
// shaders, the b0 constant buffer and the depth-stencil state are then
// restored for the geometry pass. The shared cbuffer is the 176-byte M4
// LevelConstants (lit at 84, pad at 88, atmosphere at 96), reflected in
// VSMain/VSTree/PSMain/PSSky but bound by no resource in VSSky (its only
// input is SV_VertexID);
// both mesh input layouts and the tree layout gain NORMAL0 RGBA8_UNORM at byte
// 12 with all existing slots kept. Unlit views keep lit=0 and a zeroed
// atmosphere, and the legacy N2 path is untouched. No new receipt row and no
// new world draw.
// Author (N4 M2 surface mode): Qwen4 35B-A3B UD-Q6_K_XL (Modal, T3 Code)
// Author (N4 M3 foliage mode): Qwen4 35B-A3B UD-Q6_K_XL (Modal, T3 Code)
// Author (N4 M4 atmosphere mode): Mistral Large 4 (T3 Code)
// N6.1 adds the rigid diagnostic pass on the surface path (r4_rigid.h, ported
// unchanged from DX12 N6 M1 06b78850d): when the view carries an active
// level_rigid::Stream, its draws render after all static geometry and before the
// readbacks and output through the shared frozen rigid shader
// (level_rigid_shader.h) on the same isolated deferred context, with own
// immutable VB/IB per draw and a per-draw b0 (id = 0x80000000u|dense ordinal) in
// the stream order, and the view writes <view>.rigid (raw LE 46-word receipt,
// CREATE_NEW) only when active. An inactive stream costs zero GPU work; no other
// mode changes. Author (N6 M1 rigid pass): Mistral Large 4 (T3 Code); Vulkan
// native port by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5).
// N6 M2 adds the skinned diagnostic pass on the surface path (r4_skin.h):
// when the view carries an active level_skin::Stream, its draws render
// after the rigid pass and before the readbacks and output through the
// shared frozen skin shader (level_skin_shader.h) on the same isolated
// deferred context, with own immutable VB/IB per draw from the shared
// immutable geometry, a per-draw b0 (id = 0xc0000000u|dense ordinal) and a
// per-draw b1 palette upload (current then previous rows, extra rows
// zeroed) in the stream order, and the view writes <view>.skin (raw
// LE receipt words, CREATE_NEW) only when active. An inactive stream costs
// zero GPU work; no other mode changes.
// Vulkan native port (N6.2): r4_skin.h is the DX12 070a99a90 pass unchanged; the
// call site below follows the Vulkan rigid pass. Author (N6 M2 skin pass): Mistral
// Large 4 (T3 Code); port by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5).
// N6.3 adds the first-person hands pass on the surface path (r4_skin.h
// issueHands, ported from DX12 87e2feb47): on an armed main view (never PiP,
// never inactive) with an active level_skin::Stream view.hands, the hands draws
// render immediately after the skin pass and before the readbacks through the
// same shared SkinPass shader and the one skin pipeline (no duplicated PSO or
// constant buffers), with handsProjection (identical 16 floats to
// Device.mFullTransform_hud) as vp, a separate per-draw ID
// 0xe0000000u|dense ordinal and the same full viewport with MinDepth=0,
// MaxDepth=0.02 (CRender::rmNear); the original viewport is restored right after
// the pass and depth is never cleared. The view is validated (level_hands::
// validate) before submission and main.hands (same headerless LE receipt grammar
// as .skin: actual issued rows in order including current and previous palettes,
// zero bytes when the active stream issued nothing) is written CREATE_NEW only
// when armed; PiP or inactive hands write no file and cost zero GPU work. No
// other mode changes. Author (N6 M3 hands pass): Mistral Large 4 (T3 Code); port
// by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5).

#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <wrl/client.h>

#include "../../Include/level_foliage.h"
#include "../../Include/level_hands.h"
#include "../../Include/level_surface.h"
#include "../../Include/level_surface_shader.h"
#include "../../Include/level_view.h"
#include "../xrRenderDX10/level_diagnostic_shader.h"
#include "r4_surface_textures.h"
#include "r4_rigid.h"
#include "r4_skin.h"

namespace r4diag {

namespace detail {

using Microsoft::WRL::ComPtr;

struct alignas(16) LevelConstants {
    float vp[16];
    uint32_t visual;
    uint32_t material;
    uint32_t pad0;
    uint32_t pad1;
};
static_assert(sizeof(LevelConstants) == 80, "LevelConstants must be 80 bytes");

// N4 M3 tree instance rows: four float4 rows per instance (the first 16
// FloraVertData floats in order), 64 bytes, bound as per-instance data on
// stream 1; identical layout to the native adapter's tree PSO.
constexpr UINT kTreeInstanceStride = 4u * level_foliage::kInstanceFloats;
static_assert(kTreeInstanceStride == 64u, "tree instance stride must be 64 bytes");
static_assert(sizeof(level_view::TreeInstance) == kTreeInstanceStride,
    "level_view::TreeInstance must be four float4 rows without padding");

struct ResolvedDraw {
    ID3D11Buffer* vb = nullptr;
    ID3D11Buffer* ib = nullptr;
    level_view::Draw draw{};
};

struct Targets {
    ComPtr<ID3D11Texture2D> idTex;
    ComPtr<ID3D11Texture2D> colorTex;
    ComPtr<ID3D11Texture2D> depthTex;
    ComPtr<ID3D11RenderTargetView> idRtv;
    ComPtr<ID3D11RenderTargetView> colorRtv;
    ComPtr<ID3D11DepthStencilView> dsv;
    ComPtr<ID3D11Texture2D> idStaging;
    ComPtr<ID3D11Texture2D> colorStaging;
    ComPtr<ID3D11Texture2D> depthStaging;
};

struct Pipeline {
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> inputLayout;
    ComPtr<ID3D11RasterizerState> rasterizer;
    ComPtr<ID3D11DepthStencilState> depthStencil;
    ComPtr<ID3D11BlendState> blend;
    ComPtr<ID3D11Buffer> constantBuffer;
};

struct UniqueHandle {
    HANDLE handle = INVALID_HANDLE_VALUE;
    ~UniqueHandle() {
        if (handle != INVALID_HANDLE_VALUE && handle != nullptr) {
            CloseHandle(handle);
        }
    }
    UniqueHandle() = default;
    UniqueHandle(const UniqueHandle&) = delete;
    UniqueHandle& operator=(const UniqueHandle&) = delete;
};

inline bool checkFormatSupport(ID3D11Device* device, DXGI_FORMAT fmt, UINT requiredFlags, const char* label) {
    UINT support = 0;
    const HRESULT hr = device->CheckFormatSupport(fmt, &support);
    if (FAILED(hr) || (support & requiredFlags) != requiredFlags) {
        Msg("LEVELDRAW error r4diag_unsupported_format_%s hr=0x%08x support=0x%08x",
            label, static_cast<unsigned>(hr), static_cast<unsigned>(support));
        return false;
    }
    return true;
}

inline bool checkShaderVar(
    ID3D11ShaderReflectionConstantBuffer* cb,
    const char* name,
    UINT expectedOffset,
    UINT expectedSize) {
    ID3D11ShaderReflectionVariable* var = cb->GetVariableByName(name);
    if (!var) {
        Msg("LEVELDRAW error r4diag_reflect_missing_var_%s", name);
        return false;
    }
    D3D11_SHADER_VARIABLE_DESC desc{};
    const HRESULT hr = var->GetDesc(&desc);
    if (FAILED(hr) || desc.StartOffset != expectedOffset || desc.Size != expectedSize) {
        Msg("LEVELDRAW error r4diag_reflect_var_mismatch_%s", name);
        return false;
    }
    return true;
}

inline bool validateShaderReflection(ID3DBlob* vsBlob, ID3DBlob* psBlob) {
    ComPtr<ID3D11ShaderReflection> vsRefl;
    HRESULT hr = D3DReflect(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), IID_PPV_ARGS(&vsRefl));
    if (FAILED(hr) || !vsRefl) {
        Msg("LEVELDRAW error r4diag_vs_reflect_failed_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    D3D11_SHADER_INPUT_BIND_DESC bindDesc{};
    hr = vsRefl->GetResourceBindingDescByName("LevelConstants", &bindDesc);
    if (FAILED(hr) ||
        bindDesc.Type != D3D_SIT_CBUFFER ||
        bindDesc.BindPoint != 0u ||
        bindDesc.BindCount != 1u) {
        Msg("LEVELDRAW error r4diag_reflect_cbuffer_binding_mismatch");
        return false;
    }

    ID3D11ShaderReflectionConstantBuffer* cb = vsRefl->GetConstantBufferByName("LevelConstants");
    if (!cb) {
        Msg("LEVELDRAW error r4diag_reflect_missing_cbuffer");
        return false;
    }
    D3D11_SHADER_BUFFER_DESC cbDesc{};
    hr = cb->GetDesc(&cbDesc);
    if (FAILED(hr) || cbDesc.Size != sizeof(LevelConstants)) {
        Msg("LEVELDRAW error r4diag_reflect_cbuffer_size_mismatch");
        return false;
    }

    if (!checkShaderVar(cb, "vp", 0u, 64u) ||
        !checkShaderVar(cb, "visual", 64u, 4u) ||
        !checkShaderVar(cb, "material", 68u, 4u) ||
        !checkShaderVar(cb, "pad0", 72u, 4u) ||
        !checkShaderVar(cb, "pad1", 76u, 4u)) {
        return false;
    }

    D3D11_SHADER_DESC vsDesc{};
    hr = vsRefl->GetDesc(&vsDesc);
    if (FAILED(hr) || vsDesc.InputParameters < 1u) {
        Msg("LEVELDRAW error r4diag_reflect_vs_inputs");
        return false;
    }
    D3D11_SIGNATURE_PARAMETER_DESC inDesc{};
    hr = vsRefl->GetInputParameterDesc(0u, &inDesc);
    if (FAILED(hr) || !inDesc.SemanticName || std::strcmp(inDesc.SemanticName, "POSITION") != 0 || inDesc.SemanticIndex != 0u) {
        Msg("LEVELDRAW error r4diag_reflect_vs_position_semantic");
        return false;
    }

    ComPtr<ID3D11ShaderReflection> psRefl;
    hr = D3DReflect(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), IID_PPV_ARGS(&psRefl));
    if (FAILED(hr) || !psRefl) {
        Msg("LEVELDRAW error r4diag_ps_reflect_failed_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    D3D11_SHADER_DESC psDesc{};
    hr = psRefl->GetDesc(&psDesc);
    if (FAILED(hr) || psDesc.OutputParameters < 2u) {
        Msg("LEVELDRAW error r4diag_reflect_ps_outputs");
        return false;
    }
    return true;
}

inline bool validateDrawsAndResolveBuffers(
    const level_view::View& view,
    CRender& renderer,
    std::vector<ResolvedDraw>& outDraws) {
    if (view.draws.empty()) {
        Msg("LEVELDRAW error r4diag_empty_draws");
        return false;
    }

    outDraws.clear();
    outDraws.reserve(view.draws.size());

    for (const level_view::Draw& d : view.draws) {
        if (d.vb > static_cast<uint32_t>(INT_MAX) || d.vb >= renderer.nVB.size()) {
            Msg("LEVELDRAW error r4diag_vb_id_oob_%u", d.vb);
            return false;
        }
        if (d.ib > static_cast<uint32_t>(INT_MAX) || d.ib >= renderer.nIB.size()) {
            Msg("LEVELDRAW error r4diag_ib_id_oob_%u", d.ib);
            return false;
        }

        ID3D11Buffer* vb = renderer.getVB(static_cast<int>(d.vb), FALSE);
        ID3D11Buffer* ib = renderer.getIB(static_cast<int>(d.ib), FALSE);
        if (!vb || !ib) {
            Msg("LEVELDRAW error r4diag_null_buffer_ord_%u", d.ordinal);
            return false;
        }

        D3D11_BUFFER_DESC vbDesc{};
        D3D11_BUFFER_DESC ibDesc{};
        vb->GetDesc(&vbDesc);
        ib->GetDesc(&ibDesc);

        if ((vbDesc.BindFlags & D3D11_BIND_VERTEX_BUFFER) == 0u ||
            (ibDesc.BindFlags & D3D11_BIND_INDEX_BUFFER) == 0u) {
            Msg("LEVELDRAW error r4diag_invalid_bind_flags_ord_%u", d.ordinal);
            return false;
        }

        if (d.stride < 12u || d.vertexCount == 0u || d.indexCount == 0u || (d.indexCount % 3u) != 0u) {
            Msg("LEVELDRAW error r4diag_invalid_draw_params_ord_%u", d.ordinal);
            return false;
        }
        if (d.baseVertex > static_cast<uint32_t>(INT_MAX)) {
            Msg("LEVELDRAW error r4diag_base_vertex_overflow_ord_%u", d.ordinal);
            return false;
        }

        const uint64_t endVertex = static_cast<uint64_t>(d.baseVertex) + static_cast<uint64_t>(d.vertexCount);
        if (endVertex > UINT64_MAX / static_cast<uint64_t>(d.stride) ||
            endVertex * static_cast<uint64_t>(d.stride) > static_cast<uint64_t>(vbDesc.ByteWidth)) {
            Msg("LEVELDRAW error r4diag_vb_bounds_exceeded_ord_%u", d.ordinal);
            return false;
        }

        const uint64_t endIndex = static_cast<uint64_t>(d.firstIndex) + static_cast<uint64_t>(d.indexCount);
        if (endIndex * sizeof(uint16_t) > static_cast<uint64_t>(ibDesc.ByteWidth)) {
            Msg("LEVELDRAW error r4diag_ib_bounds_exceeded_ord_%u", d.ordinal);
            return false;
        }

        outDraws.push_back(ResolvedDraw{vb, ib, d});
    }

    return true;
}

inline bool createTargets(ID3D11Device* device, uint32_t width, uint32_t height, Targets& out) {
    if (!checkFormatSupport(device, DXGI_FORMAT_R32_UINT, D3D11_FORMAT_SUPPORT_RENDER_TARGET, "id") ||
        !checkFormatSupport(device, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_FORMAT_SUPPORT_RENDER_TARGET, "color") ||
        !checkFormatSupport(device, DXGI_FORMAT_D32_FLOAT, D3D11_FORMAT_SUPPORT_DEPTH_STENCIL, "depth")) {
        return false;
    }

    auto makeTex2D = [device, width, height](
        DXGI_FORMAT fmt,
        D3D11_USAGE usage,
        UINT bindFlags,
        UINT cpuFlags,
        ComPtr<ID3D11Texture2D>& tex,
        const char* label) -> bool {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1u;
        desc.ArraySize = 1u;
        desc.Format = fmt;
        desc.SampleDesc.Count = 1u;
        desc.SampleDesc.Quality = 0u;
        desc.Usage = usage;
        desc.BindFlags = bindFlags;
        desc.CPUAccessFlags = cpuFlags;
        desc.MiscFlags = 0u;
        const HRESULT hr = device->CreateTexture2D(&desc, nullptr, &tex);
        if (FAILED(hr) || !tex) {
            Msg("LEVELDRAW error r4diag_create_tex_%s_0x%08x", label, static_cast<unsigned>(hr));
            return false;
        }
        return true;
    };

    if (!makeTex2D(DXGI_FORMAT_R32_UINT, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0u, out.idTex, "id") ||
        !makeTex2D(DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0u, out.colorTex, "color") ||
        !makeTex2D(DXGI_FORMAT_D32_FLOAT, D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL, 0u, out.depthTex, "depth") ||
        !makeTex2D(DXGI_FORMAT_R32_UINT, D3D11_USAGE_STAGING, 0u, D3D11_CPU_ACCESS_READ, out.idStaging, "id_staging") ||
        !makeTex2D(DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_USAGE_STAGING, 0u, D3D11_CPU_ACCESS_READ, out.colorStaging, "color_staging") ||
        !makeTex2D(DXGI_FORMAT_D32_FLOAT, D3D11_USAGE_STAGING, 0u, D3D11_CPU_ACCESS_READ, out.depthStaging, "depth_staging")) {
        return false;
    }

    D3D11_RENDER_TARGET_VIEW_DESC idRtvDesc{};
    idRtvDesc.Format = DXGI_FORMAT_R32_UINT;
    idRtvDesc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    HRESULT hr = device->CreateRenderTargetView(out.idTex.Get(), &idRtvDesc, &out.idRtv);
    if (FAILED(hr) || !out.idRtv) {
        Msg("LEVELDRAW error r4diag_create_rtv_id_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    D3D11_RENDER_TARGET_VIEW_DESC colorRtvDesc{};
    colorRtvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    colorRtvDesc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    hr = device->CreateRenderTargetView(out.colorTex.Get(), &colorRtvDesc, &out.colorRtv);
    if (FAILED(hr) || !out.colorRtv) {
        Msg("LEVELDRAW error r4diag_create_rtv_color_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    D3D11_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
    dsvDesc.Format = DXGI_FORMAT_D32_FLOAT;
    dsvDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    hr = device->CreateDepthStencilView(out.depthTex.Get(), &dsvDesc, &out.dsv);
    if (FAILED(hr) || !out.dsv) {
        Msg("LEVELDRAW error r4diag_create_dsv_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    return true;
}

inline bool createPipeline(ID3D11Device* device, Pipeline& out) {
    constexpr UINT compileFlags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
    const size_t sourceLen = sizeof(level_diag::source) - 1u;

    ComPtr<ID3DBlob> vsBlob;
    ComPtr<ID3DBlob> psBlob;
    ComPtr<ID3DBlob> errBlob;

    HRESULT hr = D3DCompile(
        level_diag::source, sourceLen, "level_diagnostic_shader.hlsl",
        nullptr, nullptr, "VSMain", "vs_5_0", compileFlags, 0u, &vsBlob, &errBlob);
    if (FAILED(hr) || !vsBlob) {
        Msg("LEVELDRAW error r4diag_compile_vs_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    errBlob.Reset();
    hr = D3DCompile(
        level_diag::source, sourceLen, "level_diagnostic_shader.hlsl",
        nullptr, nullptr, "PSMain", "ps_5_0", compileFlags, 0u, &psBlob, &errBlob);
    if (FAILED(hr) || !psBlob) {
        Msg("LEVELDRAW error r4diag_compile_ps_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    if (!validateShaderReflection(vsBlob.Get(), psBlob.Get())) {
        return false;
    }

    hr = device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &out.vs);
    if (FAILED(hr) || !out.vs) {
        Msg("LEVELDRAW error r4diag_create_vs_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    hr = device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &out.ps);
    if (FAILED(hr) || !out.ps) {
        Msg("LEVELDRAW error r4diag_create_ps_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    const D3D11_INPUT_ELEMENT_DESC inputElem{
        "POSITION", 0u, DXGI_FORMAT_R32G32B32_FLOAT, 0u, 0u, D3D11_INPUT_PER_VERTEX_DATA, 0u
    };
    hr = device->CreateInputLayout(
        &inputElem, 1u, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &out.inputLayout);
    if (FAILED(hr) || !out.inputLayout) {
        Msg("LEVELDRAW error r4diag_create_input_layout_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    D3D11_RASTERIZER_DESC rsDesc{};
    rsDesc.FillMode = D3D11_FILL_SOLID;
    rsDesc.CullMode = D3D11_CULL_NONE;
    rsDesc.FrontCounterClockwise = FALSE;
    rsDesc.DepthClipEnable = TRUE;
    rsDesc.ScissorEnable = TRUE;
    hr = device->CreateRasterizerState(&rsDesc, &out.rasterizer);
    if (FAILED(hr) || !out.rasterizer) {
        Msg("LEVELDRAW error r4diag_create_rs_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    D3D11_DEPTH_STENCIL_DESC dsDesc{};
    dsDesc.DepthEnable = TRUE;
    dsDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dsDesc.DepthFunc = D3D11_COMPARISON_LESS;
    dsDesc.StencilEnable = FALSE;
    hr = device->CreateDepthStencilState(&dsDesc, &out.depthStencil);
    if (FAILED(hr) || !out.depthStencil) {
        Msg("LEVELDRAW error r4diag_create_dss_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    D3D11_BLEND_DESC bsDesc{};
    bsDesc.AlphaToCoverageEnable = FALSE;
    bsDesc.IndependentBlendEnable = FALSE;
    bsDesc.RenderTarget[0].BlendEnable = FALSE;
    bsDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    bsDesc.RenderTarget[1].BlendEnable = FALSE;
    bsDesc.RenderTarget[1].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    hr = device->CreateBlendState(&bsDesc, &out.blend);
    if (FAILED(hr) || !out.blend) {
        Msg("LEVELDRAW error r4diag_create_bs_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.ByteWidth = sizeof(LevelConstants);
    cbDesc.Usage = D3D11_USAGE_DYNAMIC;
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    hr = device->CreateBuffer(&cbDesc, nullptr, &out.constantBuffer);
    if (FAILED(hr) || !out.constantBuffer) {
        Msg("LEVELDRAW error r4diag_create_cb_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    return true;
}

inline bool readbackTight4Bpp(
    ID3D11DeviceContext* immCtx,
    ID3D11Texture2D* srcTex,
    ID3D11Texture2D* stagingTex,
    uint32_t width,
    uint32_t height,
    std::vector<uint8_t>& outBytes,
    const char* label) {
    immCtx->CopyResource(stagingTex, srcTex);

    D3D11_MAPPED_SUBRESOURCE mapped{};
    const HRESULT hr = immCtx->Map(stagingTex, 0u, D3D11_MAP_READ, 0u, &mapped);
    if (FAILED(hr) || !mapped.pData) {
        Msg("LEVELDRAW error r4diag_map_staging_%s_0x%08x", label, static_cast<unsigned>(hr));
        return false;
    }

    const size_t rowBytes = static_cast<size_t>(width) * 4u;
    if (static_cast<size_t>(mapped.RowPitch) < rowBytes) {
        immCtx->Unmap(stagingTex, 0u);
        Msg("LEVELDRAW error r4diag_row_pitch_too_small_%s", label);
        return false;
    }

    outBytes.resize(rowBytes * static_cast<size_t>(height));
    const auto* srcRows = static_cast<const uint8_t*>(mapped.pData);
    for (uint32_t y = 0u; y < height; ++y) {
        std::memcpy(
            outBytes.data() + static_cast<size_t>(y) * rowBytes,
            srcRows + static_cast<size_t>(y) * static_cast<size_t>(mapped.RowPitch),
            rowBytes);
    }

    immCtx->Unmap(stagingTex, 0u);
    return true;
}

inline std::wstring joinPath(const std::wstring& dir, const wchar_t* filename) {
    if (dir.empty()) return std::wstring(filename);
    const wchar_t back = dir.back();
    if (back == L'\\' || back == L'/') {
        return dir + filename;
    }
    return dir + L"\\" + filename;
}

inline bool writeNewFile(const std::wstring& path, const void* data, size_t size, const char* label) {
    UniqueHandle file;
    file.handle = CreateFileW(
        path.c_str(), GENERIC_WRITE, 0u, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file.handle == INVALID_HANDLE_VALUE) {
        Msg("LEVELDRAW error r4diag_create_file_%s_err_%u", label, static_cast<unsigned>(GetLastError()));
        return false;
    }

    const auto* cursor = static_cast<const uint8_t*>(data);
    size_t remaining = size;
    while (remaining > 0u) {
        const DWORD chunk = remaining > 0x40000000u ? 0x40000000u : static_cast<DWORD>(remaining);
        DWORD written = 0u;
        if (!WriteFile(file.handle, cursor, chunk, &written, nullptr) || written != chunk) {
            Msg("LEVELDRAW error r4diag_write_file_%s_err_%u", label, static_cast<unsigned>(GetLastError()));
            return false;
        }
        cursor += written;
        remaining -= written;
    }

    return true;
}

// N4 M3 .trees receipt: one stream of little-endian uint32 words, exactly
// the level_foliage hash input (per batch: ordinal, lod bit pattern with -1
// as 0xffffffff, instance count, then the 16 float bit patterns of every
// instance in order), no header. Sizes are checked before any allocation.
inline void appendLe32(std::string& bytes, uint32_t value) {
    for (unsigned shift = 0u; shift < 32u; shift += 8u)
        bytes.push_back(static_cast<char>((value >> shift) & 0xFFu));
}

// Checked total byte count of the receipt for trees: empty batches (the
// contract forbids them), oversized instance counts and total overflow all
// fail closed before any reserve or append.
inline bool treesReceiptByteLimit(const std::vector<level_view::TreeBatch>& trees, size_t& outBytes) {
    uint64_t words = 0u;
    for (const level_view::TreeBatch& tree : trees) {
        if (tree.instances.empty() ||
            tree.instances.size() > static_cast<uint64_t>(UINT32_MAX)) {
            return false;
        }
        const uint64_t batchWords = 3ull + 16ull * tree.instances.size();
        if (words > static_cast<uint64_t>(SIZE_MAX) - batchWords)
            return false;
        words += batchWords;
    }
    if (words > static_cast<uint64_t>(SIZE_MAX) / 4u)
        return false;
    outBytes = static_cast<size_t>(words) * 4u;
    return true;
}

// Appends one submitted batch to the receipt from its CPU values; call only
// for a batch that was actually drawn, in draw order.
inline void appendTreeBatchWords(std::string& out, const level_view::TreeBatch& tree) {
    appendLe32(out, tree.ordinal);
    appendLe32(out, static_cast<uint32_t>(tree.lod)); // bit pattern; -1 = 0xffffffff
    appendLe32(out, static_cast<uint32_t>(tree.instances.size()));
    for (const level_view::TreeInstance& instance : tree.instances) {
        for (uint32_t i = 0u; i < level_foliage::kInstanceFloats; ++i) {
            uint32_t bits = 0u;
            std::memcpy(&bits, &instance.data[i], sizeof(bits));
            appendLe32(out, bits);
        }
    }
}

// N4 M2 surface mode: one view draw resolved against the loaded surface
// catalog. binding points into level_surface::instance().materials, which is
// immutable while ready and cleared on level unload, so it stays valid for
// the whole submit; srv slots come from the r4surface control factory.
struct SurfaceResolvedDraw {
    ID3D11Buffer* vb = nullptr;
    ID3D11Buffer* ib = nullptr;
    level_view::Draw draw{};
    const level_surface::Binding* binding = nullptr;
    uint32_t uvOffset = 0; // 24 or 28, selects the input layout
    ID3D11ShaderResourceView* srv[6] = { nullptr, nullptr, nullptr, nullptr, nullptr, nullptr };
};

struct SurfacePipeline {
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> inputLayout[2]; // [0] TEXCOORD0@24, [1] TEXCOORD0@28
    // N4 M3 foliage only: the shared VSTree entry and its tree input layout
    // (NORMAL0 at 12, Short4 TEXCOORD0 at 24, four float4 instance rows on
    // slot 1). Null outside foliage mode; the VSTree entry is never compiled
    // before it.
    ComPtr<ID3D11VertexShader> vsTree;
    ComPtr<ID3D11InputLayout> treeInputLayout;
    // N4 M4 lit only: the shared VSSky/PSSky fullscreen pair (no input
    // layout: the triangle comes from SV_VertexID) and the depth-disabled
    // state for the sky pass. Null when the view is unlit; the sky entries
    // are never compiled before a lit view.
    ComPtr<ID3D11VertexShader> vsSky;
    ComPtr<ID3D11PixelShader> psSky;
    ComPtr<ID3D11DepthStencilState> skyDepthStencil;
    ComPtr<ID3D11RasterizerState> rasterizer;
    ComPtr<ID3D11DepthStencilState> depthStencil;
    ComPtr<ID3D11BlendState> blend;
    ComPtr<ID3D11Buffer> constantBuffer;
};

// D3D11 cbuffer packing of the shared surface contract, checked per stage:
// 176 bytes (N4 M4), vp@0/64, visual@64, material@68, kind@72, scale@76,
// alphaRef@80, lit@84/4, pad@88/8, then the atmosphere block sky@96/12,
// fogNear@108/4, fog@112/12, fogFar@124/4, sun@128/12, padSun@140/4,
// direction@144/12, padDirection@156/4, ambient@160/12, padAmbient@172/4,
// exactly matching level_surface::Constants (level_view::Atmosphere at 96).
inline bool validateSurfaceConstants(ID3D11ShaderReflection* refl, const char* stage) {
    D3D11_SHADER_INPUT_BIND_DESC bindDesc{};
    HRESULT hr = refl->GetResourceBindingDescByName("LevelConstants", &bindDesc);
    if (FAILED(hr) ||
        bindDesc.Type != D3D_SIT_CBUFFER ||
        bindDesc.BindPoint != 0u ||
        bindDesc.BindCount != 1u) {
        Msg("LEVELDRAW error r4surf_reflect_cbuffer_binding_mismatch_%s", stage);
        return false;
    }

    ID3D11ShaderReflectionConstantBuffer* cb = refl->GetConstantBufferByName("LevelConstants");
    if (!cb) {
        Msg("LEVELDRAW error r4surf_reflect_missing_cbuffer_%s", stage);
        return false;
    }
    D3D11_SHADER_BUFFER_DESC cbDesc{};
    hr = cb->GetDesc(&cbDesc);
    if (FAILED(hr) || cbDesc.Size != sizeof(level_surface::Constants)) {
        Msg("LEVELDRAW error r4surf_reflect_cbuffer_size_mismatch_%s", stage);
        return false;
    }

    return checkShaderVar(cb, "vp", 0u, 64u) &&
        checkShaderVar(cb, "visual", 64u, 4u) &&
        checkShaderVar(cb, "material", 68u, 4u) &&
        checkShaderVar(cb, "kind", 72u, 4u) &&
        checkShaderVar(cb, "scale", 76u, 4u) &&
        checkShaderVar(cb, "alphaRef", 80u, 4u) &&
        checkShaderVar(cb, "lit", 84u, 4u) &&
        checkShaderVar(cb, "pad", 88u, 8u) &&
        checkShaderVar(cb, "sky", 96u, 12u) &&
        checkShaderVar(cb, "fogNear", 108u, 4u) &&
        checkShaderVar(cb, "fog", 112u, 12u) &&
        checkShaderVar(cb, "fogFar", 124u, 4u) &&
        checkShaderVar(cb, "sun", 128u, 12u) &&
        checkShaderVar(cb, "padSun", 140u, 4u) &&
        checkShaderVar(cb, "direction", 144u, 12u) &&
        checkShaderVar(cb, "padDirection", 156u, 4u) &&
        checkShaderVar(cb, "ambient", 160u, 12u) &&
        checkShaderVar(cb, "padAmbient", 172u, 4u);
}

inline bool validateSurfaceShaderReflection(ID3DBlob* vsBlob, ID3DBlob* psBlob) {
    ComPtr<ID3D11ShaderReflection> vsRefl;
    HRESULT hr = D3DReflect(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), IID_PPV_ARGS(&vsRefl));
    if (FAILED(hr) || !vsRefl) {
        Msg("LEVELDRAW error r4surf_vs_reflect_failed_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    if (!validateSurfaceConstants(vsRefl.Get(), "vs"))
        return false;

    D3D11_SHADER_DESC vsDesc{};
    hr = vsRefl->GetDesc(&vsDesc);
    if (FAILED(hr) || vsDesc.InputParameters < 1u) {
        Msg("LEVELDRAW error r4surf_reflect_vs_inputs");
        return false;
    }
    D3D11_SIGNATURE_PARAMETER_DESC inDesc{};
    hr = vsRefl->GetInputParameterDesc(0u, &inDesc);
    if (FAILED(hr) || !inDesc.SemanticName ||
        std::strcmp(inDesc.SemanticName, "POSITION") != 0 || inDesc.SemanticIndex != 0u) {
        Msg("LEVELDRAW error r4surf_reflect_vs_position_semantic");
        return false;
    }

    ComPtr<ID3D11ShaderReflection> psRefl;
    hr = D3DReflect(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), IID_PPV_ARGS(&psRefl));
    if (FAILED(hr) || !psRefl) {
        Msg("LEVELDRAW error r4surf_ps_reflect_failed_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    if (!validateSurfaceConstants(psRefl.Get(), "ps"))
        return false;

    // Six texture bindings t0..t5 in slot order and sampler s0, exactly as
    // the control draw binds them per draw.
    static const char* const textureNames[6] = {
        "baseTexture", "maskTexture", "detailRTexture", "detailGTexture", "detailBTexture", "detailATexture"
    };
    for (UINT slot = 0u; slot < 6u; ++slot) {
        D3D11_SHADER_INPUT_BIND_DESC bindDesc{};
        hr = psRefl->GetResourceBindingDescByName(textureNames[slot], &bindDesc);
        if (FAILED(hr) ||
            bindDesc.Type != D3D_SIT_TEXTURE ||
            bindDesc.Dimension != D3D_SRV_DIMENSION_TEXTURE2D ||
            bindDesc.BindPoint != slot ||
            bindDesc.BindCount != 1u) {
            Msg("LEVELDRAW error r4surf_reflect_texture_binding_%s", textureNames[slot]);
            return false;
        }
    }

    D3D11_SHADER_INPUT_BIND_DESC samplerDesc{};
    hr = psRefl->GetResourceBindingDescByName("smp_base", &samplerDesc);
    if (FAILED(hr) ||
        samplerDesc.Type != D3D_SIT_SAMPLER ||
        samplerDesc.BindPoint != 0u ||
        samplerDesc.BindCount != 1u) {
        Msg("LEVELDRAW error r4surf_reflect_sampler_binding");
        return false;
    }

    D3D11_SHADER_DESC psDesc{};
    hr = psRefl->GetDesc(&psDesc);
    if (FAILED(hr) || psDesc.OutputParameters < 2u) {
        Msg("LEVELDRAW error r4surf_reflect_ps_outputs");
        return false;
    }
    return true;
}

// N4 M4 sky pass reflection, matching the real compiled contract (FXC
// listings n4-VSSky/n4-PSSky): VSSky takes exactly one system-value input,
// SV_VertexID (index 0, register 0, mask x, UINT32), and binds zero
// resources (no b0); PSSky binds only the shared 176-byte LevelConstants
// at b0 (exactly one binding, no textures or samplers) and writes exactly
// two targets: SV_Target0 as UINT32 (mask x) and SV_Target1 as FLOAT32
// (mask xyzw).
inline bool validateSkyShaderReflection(ID3DBlob* vsBlob, ID3DBlob* psBlob) {
    ComPtr<ID3D11ShaderReflection> vsRefl;
    HRESULT hr = D3DReflect(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), IID_PPV_ARGS(&vsRefl));
    if (FAILED(hr) || !vsRefl) {
        Msg("LEVELDRAW error r4sky_vs_reflect_failed_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    D3D11_SHADER_DESC vsDesc{};
    hr = vsRefl->GetDesc(&vsDesc);
    if (FAILED(hr) || vsDesc.InputParameters != 1u || vsDesc.BoundResources != 0u) {
        Msg("LEVELDRAW error r4sky_reflect_vs_inputs");
        return false;
    }
    D3D11_SIGNATURE_PARAMETER_DESC inDesc{};
    hr = vsRefl->GetInputParameterDesc(0u, &inDesc);
    if (FAILED(hr) || !inDesc.SemanticName ||
        std::strcmp(inDesc.SemanticName, "SV_VertexID") != 0 ||
        inDesc.SemanticIndex != 0u ||
        inDesc.Register != 0u ||
        inDesc.Mask != 0x1u ||
        inDesc.SystemValueType != D3D_NAME_VERTEX_ID ||
        inDesc.ComponentType != D3D_REGISTER_COMPONENT_UINT32) {
        Msg("LEVELDRAW error r4sky_reflect_vs_vertex_id_semantic");
        return false;
    }

    ComPtr<ID3D11ShaderReflection> psRefl;
    hr = D3DReflect(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), IID_PPV_ARGS(&psRefl));
    if (FAILED(hr) || !psRefl) {
        Msg("LEVELDRAW error r4sky_ps_reflect_failed_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    if (!validateSurfaceConstants(psRefl.Get(), "ps_sky"))
        return false;
    D3D11_SHADER_DESC psDesc{};
    hr = psRefl->GetDesc(&psDesc);
    if (FAILED(hr) || psDesc.BoundResources != 1u || psDesc.OutputParameters != 2u) {
        Msg("LEVELDRAW error r4sky_reflect_ps_outputs");
        return false;
    }
    D3D11_SIGNATURE_PARAMETER_DESC outDesc0{};
    hr = psRefl->GetOutputParameterDesc(0u, &outDesc0);
    if (FAILED(hr) || !outDesc0.SemanticName ||
        std::strcmp(outDesc0.SemanticName, "SV_Target") != 0 ||
        outDesc0.SemanticIndex != 0u ||
        outDesc0.SystemValueType != D3D_NAME_TARGET ||
        outDesc0.ComponentType != D3D_REGISTER_COMPONENT_UINT32 ||
        outDesc0.Mask != 0x1u) {
        Msg("LEVELDRAW error r4sky_reflect_ps_target0_type");
        return false;
    }
    D3D11_SIGNATURE_PARAMETER_DESC outDesc1{};
    hr = psRefl->GetOutputParameterDesc(1u, &outDesc1);
    if (FAILED(hr) || !outDesc1.SemanticName ||
        std::strcmp(outDesc1.SemanticName, "SV_Target") != 0 ||
        outDesc1.SemanticIndex != 1u ||
        outDesc1.SystemValueType != D3D_NAME_TARGET ||
        outDesc1.ComponentType != D3D_REGISTER_COMPONENT_FLOAT32 ||
        outDesc1.Mask != 0xFu) {
        Msg("LEVELDRAW error r4sky_reflect_ps_target1_type");
        return false;
    }
    return true;
}

inline bool createSurfacePipeline(ID3D11Device* device, SurfacePipeline& out, bool foliage, bool lit) {
    constexpr UINT compileFlags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
    const size_t sourceLen = sizeof(level_surface::source) - 1u;

    ComPtr<ID3DBlob> vsBlob;
    ComPtr<ID3DBlob> psBlob;
    ComPtr<ID3DBlob> vsTreeBlob;
    ComPtr<ID3DBlob> errBlob;

    HRESULT hr = D3DCompile(
        level_surface::source, sourceLen, "level_surface_shader.h",
        nullptr, nullptr, "VSMain", "vs_5_0", compileFlags, 0u, &vsBlob, &errBlob);
    if (FAILED(hr) || !vsBlob) {
        Msg("LEVELDRAW error r4surf_compile_vs_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    errBlob.Reset();
    hr = D3DCompile(
        level_surface::source, sourceLen, "level_surface_shader.h",
        nullptr, nullptr, "PSMain", "ps_5_0", compileFlags, 0u, &psBlob, &errBlob);
    if (FAILED(hr) || !psBlob) {
        Msg("LEVELDRAW error r4surf_compile_ps_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    if (!validateSurfaceShaderReflection(vsBlob.Get(), psBlob.Get())) {
        return false;
    }

    hr = device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &out.vs);
    if (FAILED(hr) || !out.vs) {
        Msg("LEVELDRAW error r4surf_create_vs_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    hr = device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &out.ps);
    if (FAILED(hr) || !out.ps) {
        Msg("LEVELDRAW error r4surf_create_ps_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    // The two input layouts differ only in the TEXCOORD0 offset (24 or 28),
    // selected per draw by level_surface::resolve; the rest of the layout is
    // identical to the native adapter's surface PSO input layouts. N4 M4:
    // NORMAL0 RGBA8_UNORM at byte 12 in both mesh layouts, all existing slots
    // unchanged.
    static const D3D11_INPUT_ELEMENT_DESC input24[5] = {
        { "POSITION", 0u, DXGI_FORMAT_R32G32B32_FLOAT, 0u, 0u, D3D11_INPUT_PER_VERTEX_DATA, 0u },
        { "NORMAL", 0u, DXGI_FORMAT_R8G8B8A8_UNORM, 0u, 12u, D3D11_INPUT_PER_VERTEX_DATA, 0u },
        { "TANGENT", 0u, DXGI_FORMAT_R8G8B8A8_UNORM, 0u, 16u, D3D11_INPUT_PER_VERTEX_DATA, 0u },
        { "BINORMAL", 0u, DXGI_FORMAT_R8G8B8A8_UNORM, 0u, 20u, D3D11_INPUT_PER_VERTEX_DATA, 0u },
        { "TEXCOORD", 0u, DXGI_FORMAT_R16G16_SINT, 0u, 24u, D3D11_INPUT_PER_VERTEX_DATA, 0u }
    };
    static const D3D11_INPUT_ELEMENT_DESC input28[5] = {
        { "POSITION", 0u, DXGI_FORMAT_R32G32B32_FLOAT, 0u, 0u, D3D11_INPUT_PER_VERTEX_DATA, 0u },
        { "NORMAL", 0u, DXGI_FORMAT_R8G8B8A8_UNORM, 0u, 12u, D3D11_INPUT_PER_VERTEX_DATA, 0u },
        { "TANGENT", 0u, DXGI_FORMAT_R8G8B8A8_UNORM, 0u, 16u, D3D11_INPUT_PER_VERTEX_DATA, 0u },
        { "BINORMAL", 0u, DXGI_FORMAT_R8G8B8A8_UNORM, 0u, 20u, D3D11_INPUT_PER_VERTEX_DATA, 0u },
        { "TEXCOORD", 0u, DXGI_FORMAT_R16G16_SINT, 0u, 28u, D3D11_INPUT_PER_VERTEX_DATA, 0u }
    };
    for (UINT i = 0u; i < 2u; ++i) {
        const D3D11_INPUT_ELEMENT_DESC* input = i == 0u ? input24 : input28;
        hr = device->CreateInputLayout(
            input, 5u, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &out.inputLayout[i]);
        if (FAILED(hr) || !out.inputLayout[i]) {
            Msg("LEVELDRAW error r4surf_create_input_layout_%u_0x%08x", i, static_cast<unsigned>(hr));
            return false;
        }
    }

    if (foliage) {
        // N4 M3: the shared VSTree entry, compiled only inside foliage mode
        // (never before it). Same source, flags and profile as VSMain; the
        // pixel shader above is reused unchanged (same VP and PS, no wind).
        errBlob.Reset();
        hr = D3DCompile(
            level_surface::source, sourceLen, "level_surface_shader.h",
            nullptr, nullptr, "VSTree", "vs_5_0", compileFlags, 0u, &vsTreeBlob, &errBlob);
        if (FAILED(hr) || !vsTreeBlob) {
            Msg("LEVELDRAW error r4surf_compile_vs_tree_0x%08x", static_cast<unsigned>(hr));
            return false;
        }

        if (!validateSurfaceShaderReflection(vsTreeBlob.Get(), psBlob.Get())) {
            return false;
        }

        hr = device->CreateVertexShader(vsTreeBlob->GetBufferPointer(), vsTreeBlob->GetBufferSize(), nullptr, &out.vsTree);
        if (FAILED(hr) || !out.vsTree) {
            Msg("LEVELDRAW error r4surf_create_vs_tree_0x%08x", static_cast<unsigned>(hr));
            return false;
        }

        // Tree input layout, identical to the native adapter's tree PSO:
        // position and signed Short4 TEXCOORD0 at byte 24 on stream 0, then
        // the four float4 instance rows on slot 1 at bytes 0/16/32/48 with
        // per-instance step rate 1. N4 M4 adds NORMAL0 RGBA8_UNORM at byte 12.
        // CreateInputLayout validates the pairing against the VSTree
        // signature here.
        static const D3D11_INPUT_ELEMENT_DESC inputTree[7] = {
            { "POSITION", 0u, DXGI_FORMAT_R32G32B32_FLOAT, 0u, 0u, D3D11_INPUT_PER_VERTEX_DATA, 0u },
            { "NORMAL", 0u, DXGI_FORMAT_R8G8B8A8_UNORM, 0u, 12u, D3D11_INPUT_PER_VERTEX_DATA, 0u },
            { "TEXCOORD", 0u, DXGI_FORMAT_R16G16B16A16_SINT, 0u, 24u, D3D11_INPUT_PER_VERTEX_DATA, 0u },
            { "TEXCOORD", 1u, DXGI_FORMAT_R32G32B32A32_FLOAT, 1u, 0u, D3D11_INPUT_PER_INSTANCE_DATA, 1u },
            { "TEXCOORD", 2u, DXGI_FORMAT_R32G32B32A32_FLOAT, 1u, 16u, D3D11_INPUT_PER_INSTANCE_DATA, 1u },
            { "TEXCOORD", 3u, DXGI_FORMAT_R32G32B32A32_FLOAT, 1u, 32u, D3D11_INPUT_PER_INSTANCE_DATA, 1u },
            { "TEXCOORD", 4u, DXGI_FORMAT_R32G32B32A32_FLOAT, 1u, 48u, D3D11_INPUT_PER_INSTANCE_DATA, 1u }
        };
        hr = device->CreateInputLayout(
            inputTree, 7u, vsTreeBlob->GetBufferPointer(), vsTreeBlob->GetBufferSize(), &out.treeInputLayout);
        if (FAILED(hr) || !out.treeInputLayout) {
            Msg("LEVELDRAW error r4surf_create_input_layout_tree_0x%08x", static_cast<unsigned>(hr));
            return false;
        }
    }

    if (lit) {
        // N4 M4: the shared VSSky/PSSky entries, compiled only for a lit view
        // (never before it). Same source, flags and profiles; the fullscreen
        // triangle comes from SV_VertexID, so no input layout is created.
        ComPtr<ID3DBlob> vsSkyBlob;
        errBlob.Reset();
        hr = D3DCompile(
            level_surface::source, sourceLen, "level_surface_shader.h",
            nullptr, nullptr, "VSSky", "vs_5_0", compileFlags, 0u, &vsSkyBlob, &errBlob);
        if (FAILED(hr) || !vsSkyBlob) {
            Msg("LEVELDRAW error r4sky_compile_vs_0x%08x", static_cast<unsigned>(hr));
            return false;
        }

        ComPtr<ID3DBlob> psSkyBlob;
        errBlob.Reset();
        hr = D3DCompile(
            level_surface::source, sourceLen, "level_surface_shader.h",
            nullptr, nullptr, "PSSky", "ps_5_0", compileFlags, 0u, &psSkyBlob, &errBlob);
        if (FAILED(hr) || !psSkyBlob) {
            Msg("LEVELDRAW error r4sky_compile_ps_0x%08x", static_cast<unsigned>(hr));
            return false;
        }

        if (!validateSkyShaderReflection(vsSkyBlob.Get(), psSkyBlob.Get())) {
            return false;
        }

        hr = device->CreateVertexShader(vsSkyBlob->GetBufferPointer(), vsSkyBlob->GetBufferSize(), nullptr, &out.vsSky);
        if (FAILED(hr) || !out.vsSky) {
            Msg("LEVELDRAW error r4sky_create_vs_0x%08x", static_cast<unsigned>(hr));
            return false;
        }

        hr = device->CreatePixelShader(psSkyBlob->GetBufferPointer(), psSkyBlob->GetBufferSize(), nullptr, &out.psSky);
        if (FAILED(hr) || !out.psSky) {
            Msg("LEVELDRAW error r4sky_create_ps_0x%08x", static_cast<unsigned>(hr));
            return false;
        }

        // Sky depth-stencil state: depth test and writes fully disabled, no
        // stencil; the sky pass binds no DSV at all.
        D3D11_DEPTH_STENCIL_DESC skyDsDesc{};
        skyDsDesc.DepthEnable = FALSE;
        skyDsDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        skyDsDesc.DepthFunc = D3D11_COMPARISON_LESS;
        skyDsDesc.StencilEnable = FALSE;
        hr = device->CreateDepthStencilState(&skyDsDesc, &out.skyDepthStencil);
        if (FAILED(hr) || !out.skyDepthStencil) {
            Msg("LEVELDRAW error r4sky_create_dss_0x%08x", static_cast<unsigned>(hr));
            return false;
        }
    }

    // Rasterizer, depth-stencil and blend identical to the legacy control
    // pipeline and the native surface PSO: solid, no culling, depth clip,
    // depth LESS with full write, no blending, full write mask on both MRTs.
    D3D11_RASTERIZER_DESC rsDesc{};
    rsDesc.FillMode = D3D11_FILL_SOLID;
    rsDesc.CullMode = D3D11_CULL_NONE;
    rsDesc.FrontCounterClockwise = FALSE;
    rsDesc.DepthClipEnable = TRUE;
    rsDesc.ScissorEnable = TRUE;
    hr = device->CreateRasterizerState(&rsDesc, &out.rasterizer);
    if (FAILED(hr) || !out.rasterizer) {
        Msg("LEVELDRAW error r4surf_create_rs_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    D3D11_DEPTH_STENCIL_DESC dsDesc{};
    dsDesc.DepthEnable = TRUE;
    dsDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dsDesc.DepthFunc = D3D11_COMPARISON_LESS;
    dsDesc.StencilEnable = FALSE;
    hr = device->CreateDepthStencilState(&dsDesc, &out.depthStencil);
    if (FAILED(hr) || !out.depthStencil) {
        Msg("LEVELDRAW error r4surf_create_dss_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    D3D11_BLEND_DESC bsDesc{};
    bsDesc.AlphaToCoverageEnable = FALSE;
    bsDesc.IndependentBlendEnable = FALSE;
    bsDesc.RenderTarget[0].BlendEnable = FALSE;
    bsDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    bsDesc.RenderTarget[1].BlendEnable = FALSE;
    bsDesc.RenderTarget[1].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    hr = device->CreateBlendState(&bsDesc, &out.blend);
    if (FAILED(hr) || !out.blend) {
        Msg("LEVELDRAW error r4surf_create_bs_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    // 176-byte (N4 M4) dynamic constant buffer for level_surface::Constants
    // (a multiple of 16, required for D3D11 constant buffers).
    static_assert(sizeof(level_surface::Constants) == 176u && sizeof(level_surface::Constants) % 16u == 0u,
        "level_surface::Constants must be a 176-byte D3D11 constant buffer");
    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.ByteWidth = sizeof(level_surface::Constants);
    cbDesc.Usage = D3D11_USAGE_DYNAMIC;
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    hr = device->CreateBuffer(&cbDesc, nullptr, &out.constantBuffer);
    if (FAILED(hr) || !out.constantBuffer) {
        Msg("LEVELDRAW error r4surf_create_cb_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    return true;
}

// Resolves every draw against the surface catalog and the control texture
// factory before any GPU work: invalid views, catalogs or bindings fail
// loudly here instead of mid-frame.
inline bool resolveSurfaceDraws(
    const std::vector<ResolvedDraw>& resolved,
    std::vector<SurfaceResolvedDraw>& outDraws) {
    outDraws.clear();
    outDraws.reserve(resolved.size());

    for (const ResolvedDraw& item : resolved) {
        SurfaceResolvedDraw resolvedDraw{};
        resolvedDraw.vb = item.vb;
        resolvedDraw.ib = item.ib;
        resolvedDraw.draw = item.draw;

        const level_surface::Binding* binding = nullptr;
        uint32_t uvOffset = 0;
        if (!level_surface::resolve(item.draw, binding, uvOffset) ||
            binding == nullptr || (uvOffset != 24u && uvOffset != 28u)) {
            Msg("LEVELDRAW error r4surf_resolve_ord_%u", item.draw.ordinal);
            return false;
        }
        resolvedDraw.binding = binding;
        resolvedDraw.uvOffset = uvOffset;

        for (UINT slot = 0u; slot < 6u; ++slot) {
            resolvedDraw.srv[slot] = r4surface::srv(binding->images[slot]);
            if (!resolvedDraw.srv[slot]) {
                Msg("LEVELDRAW error r4surf_srv_missing_ord_%u_slot_%u_id_%u",
                    item.draw.ordinal, slot, binding->images[slot]);
                return false;
            }
        }

        outDraws.push_back(resolvedDraw);
    }

    return true;
}

} // namespace detail

// N4 M2 surface mode submit: same isolated deferred control draw, targets,
// readback and file paths as the legacy diagnostic, but the world renders
// through the shared reduced surface shader with per-draw surface bindings.
inline bool submitSurface(const level_view::View& view, CRender& renderer) {
    std::string err;
    if (!level_view::validateViewHeader(view, err)) {
        Msg("LEVELDRAW error r4diag_%s", err.c_str());
        return false;
    }

    // N4 M3: validate the whole view against the catalog before any GPU work.
    // A non-foliage view may never carry tree batches and every foliage view
    // must biject its tree draws (visual types 7/11) with the batches; any
    // violation fails closed here instead of mid-frame.
    if (!level_foliage::validate(view)) {
        Msg("LEVELDRAW error r4surf_foliage_validate");
        return false;
    }

    ID3D11Device* device = HW.pDevice;
    ID3D11DeviceContext* immCtx = HW.get_context(CHW::IMM_CTX_ID);
    if (!device || !immCtx) {
        Msg("LEVELDRAW error r4diag_missing_d3d11_device");
        return false;
    }

    // The control texture factory must hold every decoded image; level_surface
    // ready without it means an inconsistent load, never a silent fallback.
    if (!r4surface::active()) {
        Msg("LEVELDRAW error r4surf_factory_not_active");
        return false;
    }
    if (!r4surface::complete()) {
        Msg("LEVELDRAW error r4surf_factory_incomplete");
        return false;
    }

    std::vector<detail::ResolvedDraw> resolved;
    if (!detail::validateDrawsAndResolveBuffers(view, renderer, resolved)) {
        return false;
    }

    std::vector<detail::SurfaceResolvedDraw> draws;
    if (!detail::resolveSurfaceDraws(resolved, draws)) {
        return false;
    }

    // N4 M3: checked .trees receipt limit before any allocation. Foliage
    // views always write the file (zero bytes when no tree drew); every
    // batch must be drawn exactly once, so the submitted word count is the
    // validated total up front.
    size_t treeReceiptBytes = 0u;
    std::string treeReceipt;
    if (view.foliage) {
        if (!detail::treesReceiptByteLimit(view.trees, treeReceiptBytes)) {
            Msg("LEVELDRAW error r4surf_trees_receipt_limit");
            return false;
        }
        treeReceipt.reserve(treeReceiptBytes);
    }

    detail::Targets targets;
    if (!detail::createTargets(device, view.width, view.height, targets)) {
        return false;
    }

    detail::SurfacePipeline pipe;
    if (!detail::createSurfacePipeline(device, pipe, view.foliage, view.lit)) {
        return false;
    }

    detail::ComPtr<ID3D11DeviceContext> deferred;
    HRESULT hr = device->CreateDeferredContext(0u, &deferred);
    if (FAILED(hr) || !deferred) {
        Msg("LEVELDRAW error r4diag_create_deferred_ctx_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    const float clearZero[4]{ 0.0f, 0.0f, 0.0f, 0.0f };
    deferred->ClearRenderTargetView(targets.idRtv.Get(), clearZero);
    deferred->ClearRenderTargetView(targets.colorRtv.Get(), clearZero);
    deferred->ClearDepthStencilView(targets.dsv.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0u);

    // Typed MRTs: RT0 R32_UINT identity, RT1 R8G8B8A8_UNORM opaque colour.
    ID3D11RenderTargetView* rtvs[2]{ targets.idRtv.Get(), targets.colorRtv.Get() };
    deferred->OMSetRenderTargets(2u, rtvs, targets.dsv.Get());
    deferred->OMSetDepthStencilState(pipe.depthStencil.Get(), 0u);
    deferred->OMSetBlendState(pipe.blend.Get(), nullptr, 0xFFFFFFFFu);

    const D3D11_VIEWPORT vp{
        0.0f, 0.0f, static_cast<float>(view.width), static_cast<float>(view.height), 0.0f, 1.0f
    };
    const D3D11_RECT scissor{
        0, 0, static_cast<LONG>(view.width), static_cast<LONG>(view.height)
    };
    deferred->RSSetState(pipe.rasterizer.Get());
    deferred->RSSetViewports(1u, &vp);
    deferred->RSSetScissorRects(1u, &scissor);

    ID3D11Buffer* cbPtr = pipe.constantBuffer.Get();

    // N4 M4: lit views draw the fullscreen sky once, before any geometry and
    // right after the clears, into the same ID and colour MRTs (ID 0, sky RGB
    // alpha 1) with no DSV bound, depth fully disabled, no blending and the
    // same viewport and scissor. No receipt row is written for it.
    if (view.lit) {
        if (!pipe.vsSky || !pipe.psSky || !pipe.skyDepthStencil) {
            Msg("LEVELDRAW error r4sky_pipeline_missing");
            return false;
        }

        D3D11_MAPPED_SUBRESOURCE mapped{};
        hr = deferred->Map(cbPtr, 0u, D3D11_MAP_WRITE_DISCARD, 0u, &mapped);
        if (FAILED(hr) || !mapped.pData) {
            Msg("LEVELDRAW error r4sky_map_cb_0x%08x", static_cast<unsigned>(hr));
            return false;
        }
        auto* constants = static_cast<level_surface::Constants*>(mapped.pData);
        std::memset(constants, 0, sizeof(*constants));
        std::memcpy(constants->viewProjection, view.viewProjection, sizeof(constants->viewProjection));
        constants->lit = 1u;
        constants->atmosphere = view.atmosphere;
        deferred->Unmap(cbPtr, 0u);

        deferred->OMSetRenderTargets(2u, rtvs, nullptr); // no DSV writes
        deferred->OMSetDepthStencilState(pipe.skyDepthStencil.Get(), 0u);
        deferred->IASetInputLayout(nullptr); // fullscreen triangle via SV_VertexID
        deferred->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        deferred->VSSetShader(pipe.vsSky.Get(), nullptr, 0u);
        deferred->PSSetShader(pipe.psSky.Get(), nullptr, 0u);
        deferred->VSSetConstantBuffers(0u, 1u, &cbPtr);
        deferred->PSSetConstantBuffers(0u, 1u, &cbPtr);
        deferred->Draw(3u, 0u);

        // Restore the IA/shader/CB and depth state the geometry pass needs.
        deferred->OMSetRenderTargets(2u, rtvs, targets.dsv.Get());
        deferred->OMSetDepthStencilState(pipe.depthStencil.Get(), 0u);
        deferred->VSSetShader(pipe.vs.Get(), nullptr, 0u);
        deferred->PSSetShader(pipe.ps.Get(), nullptr, 0u);
        deferred->VSSetConstantBuffers(0u, 1u, &cbPtr);
        deferred->PSSetConstantBuffers(0u, 1u, &cbPtr);
    }

    deferred->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    deferred->VSSetShader(pipe.vs.Get(), nullptr, 0u);
    deferred->PSSetShader(pipe.ps.Get(), nullptr, 0u);
    deferred->VSSetConstantBuffers(0u, 1u, &cbPtr);
    deferred->PSSetConstantBuffers(0u, 1u, &cbPtr);

    std::string receipt;
    receipt.reserve(draws.size() * 64u);

    // N4 M3: keep every tree instance buffer alive until the command list
    // has executed; the buffers are only ever written by CreateBuffer from
    // the CPU-side batch data, never mapped.
    std::vector<detail::ComPtr<ID3D11Buffer>> instanceBuffers;
    if (view.foliage)
        instanceBuffers.reserve(view.trees.size());

    // Tree batches interleave into the draw order by dense ordinal (one per
    // nonempty tree draw, strictly increasing); a batch behind the current
    // draw or one left unconsumed fails closed.
    size_t treeIndex = 0u;
    for (const detail::SurfaceResolvedDraw& item : draws) {
        const level_view::TreeBatch* tree = nullptr;
        if (treeIndex < view.trees.size()) {
            const level_view::TreeBatch& next = view.trees[treeIndex];
            if (next.ordinal < item.draw.ordinal) {
                Msg("LEVELDRAW error r4surf_tree_order_batch_%u_draw_%u", next.ordinal, item.draw.ordinal);
                return false;
            }
            if (next.ordinal == item.draw.ordinal) {
                tree = &next;
                ++treeIndex;
            }
        }

        // Bind the per-draw vertex shader: VSTree for a tree draw, the
        // ordinary VSMain otherwise (the same fix as the interim M3 commit).
        deferred->VSSetShader(tree != nullptr ? pipe.vsTree.Get() : pipe.vs.Get(), nullptr, 0u);

        D3D11_MAPPED_SUBRESOURCE mapped{};
        hr = deferred->Map(cbPtr, 0u, D3D11_MAP_WRITE_DISCARD, 0u, &mapped);
        if (FAILED(hr) || !mapped.pData) {
            Msg("LEVELDRAW error r4surf_map_cb_0x%08x", static_cast<unsigned>(hr));
            return false;
        }
        auto* constants = static_cast<level_surface::Constants*>(mapped.pData);
        std::memcpy(constants->viewProjection, view.viewProjection, sizeof(constants->viewProjection));
        constants->visual = item.draw.visual;
        constants->material = item.draw.material;
        constants->kind = static_cast<uint32_t>(item.binding->kind);
        constants->scale = item.binding->scale;
        constants->alphaRef = item.binding->alphaRef;
        // N4 M4: lit views carry the validated atmosphere; unlit views keep
        // lit=0 and a zeroed atmosphere block.
        constants->lit = view.lit ? 1u : 0u;
        constants->atmosphere = view.lit ? view.atmosphere : level_view::Atmosphere{};
        deferred->Unmap(cbPtr, 0u);

        deferred->PSSetShaderResources(0u, 6u, item.srv);
        ID3D11SamplerState* smp = r4surface::sampler();
        if (!smp) {
            Msg("LEVELDRAW error r4surf_sampler_missing");
            return false;
        }
        deferred->PSSetSamplers(0u, 1u, &smp);

        if (tree != nullptr) {
            // N4 M3 tree draw: the VSTree entry with the tree input layout
            // (resolve guarantees uvOffset 24 for the Short4@24 tree
            // layout), the real mesh buffer on stream 0 and a separate
            // per-draw instance buffer with the actual 64-byte rows on
            // stream 1, drawn with DrawIndexedInstanced and the real
            // instance count.
            if (!pipe.vsTree || !pipe.treeInputLayout || item.uvOffset != 24u) {
                Msg("LEVELDRAW error r4surf_tree_pipeline_ord_%u", item.draw.ordinal);
                return false;
            }
            if (tree->instances.empty() ||
                tree->instances.size() > static_cast<uint64_t>(UINT32_MAX) ||
                tree->instances.size() > static_cast<uint64_t>(UINT32_MAX) / detail::kTreeInstanceStride) {
                Msg("LEVELDRAW error r4surf_tree_instances_ord_%u", item.draw.ordinal);
                return false;
            }
            const UINT instanceCount = static_cast<UINT>(tree->instances.size());
            D3D11_BUFFER_DESC instanceDesc{};
            instanceDesc.ByteWidth = instanceCount * detail::kTreeInstanceStride;
            instanceDesc.Usage = D3D11_USAGE_DEFAULT;
            instanceDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            instanceDesc.CPUAccessFlags = 0u; // never mappable: no upload readback path exists
            D3D11_SUBRESOURCE_DATA instanceData{};
            instanceData.pSysMem = tree->instances.data(); // contiguous rows, copied by CreateBuffer
            detail::ComPtr<ID3D11Buffer> instanceBuffer;
            hr = device->CreateBuffer(&instanceDesc, &instanceData, &instanceBuffer);
            if (FAILED(hr) || !instanceBuffer) {
                Msg("LEVELDRAW error r4surf_create_instance_buffer_ord_%u_0x%08x",
                    item.draw.ordinal, static_cast<unsigned>(hr));
                return false;
            }
            instanceBuffers.push_back(std::move(instanceBuffer));

            deferred->IASetInputLayout(pipe.treeInputLayout.Get());
            ID3D11Buffer* vertexBuffers[2]{ item.vb, instanceBuffers.back().Get() };
            const UINT strides[2]{ item.draw.stride, detail::kTreeInstanceStride };
            const UINT offsets[2]{ 0u, 0u };
            deferred->IASetVertexBuffers(0u, 2u, vertexBuffers, strides, offsets);
            deferred->IASetIndexBuffer(item.ib, DXGI_FORMAT_R16_UINT, 0u);
            deferred->DrawIndexedInstanced(
                item.draw.indexCount,
                instanceCount,
                item.draw.firstIndex,
                static_cast<INT>(item.draw.baseVertex),
                0u);

            // Owned receipt from the submitted CPU values, in batch order.
            detail::appendTreeBatchWords(treeReceipt, *tree);
        } else {
            deferred->IASetInputLayout(pipe.inputLayout[item.uvOffset == 24u ? 0u : 1u].Get());

            const UINT stride = item.draw.stride;
            const UINT offset = 0u;
            deferred->IASetVertexBuffers(0u, 1u, &item.vb, &stride, &offset);
            deferred->IASetIndexBuffer(item.ib, DXGI_FORMAT_R16_UINT, 0u);
            deferred->DrawIndexed(
                item.draw.indexCount,
                item.draw.firstIndex,
                static_cast<INT>(item.draw.baseVertex));
        }

        char line[192];
        const int len = std::snprintf(
            line, sizeof(line), "%u %u %u %u %u %u %u %u %u %u\n",
            item.draw.ordinal,
            item.draw.visual,
            item.draw.material,
            item.draw.vb,
            item.draw.ib,
            item.draw.stride,
            item.draw.baseVertex,
            item.draw.vertexCount,
            item.draw.firstIndex,
            item.draw.indexCount);
        if (len <= 0 || static_cast<size_t>(len) >= sizeof(line)) {
            Msg("LEVELDRAW error r4surf_format_receipt");
            return false;
        }
        receipt.append(line, static_cast<size_t>(len));
    }

    // Every tree batch must have been consumed exactly once and the receipt
    // must hold exactly the checked submitted words; anything else (a batch
    // without a draw, an extra or missing record) fails closed.
    if (treeIndex != view.trees.size()) {
        Msg("LEVELDRAW error r4surf_tree_unconsumed_%u",
            static_cast<unsigned>(view.trees.size() - treeIndex));
        return false;
    }
    if (view.foliage && treeReceipt.size() != treeReceiptBytes) {
        Msg("LEVELDRAW error r4surf_trees_receipt_size");
        return false;
    }

    // N6.1: rigid diagnostic pass, after all static geometry and before the
    // command list finishes (readbacks and output follow the execute). Same
    // isolated deferred context and MRT pair/viewport/scissor/state; own
    // immutable VB/IB and per-draw b0 in the stream order. An inactive stream
    // costs zero GPU work and writes no draws. The immutable buffers stay alive
    // until the command list below has executed.
    std::string rigidReceipt;
    std::vector<detail::ComPtr<ID3D11Buffer>> rigidBuffers;
    if (view.rigid.active) {
        rigid::Pipeline rigidPipe;
        if (!rigid::createPipeline(device, rigidPipe)) {
            return false;
        }
        level_rigid::Stream issued;
        if (!rigid::issue(
                device, deferred.Get(), view.rigid, view.viewProjection, rigidPipe,
                pipe.rasterizer.Get(), pipe.depthStencil.Get(), pipe.blend.Get(),
                rigidBuffers, issued)) {
            return false;
        }
        if (!rigid::receiptBytes(issued, rigidReceipt)) {
            Msg("LEVELDRAW error r4rigid_receipt_limit");
            return false;
        }
    }

    // N6 M2: skin diagnostic pass, after the rigid pass and before the
    // command list finishes (readbacks and output follow the execute). Same
    // isolated deferred context and MRT pair/viewport/scissor/state; own
    // immutable VB/IB per draw from the shared immutable geometry, per-draw
    // b0 (id = 0xc0000000u|ordinal) and per-draw b1 palettes in the stream
    // order. An inactive stream costs zero GPU work and writes no
    // draws. The immutable buffers stay alive until the command list below
    // has executed.
    // N6 M2 skin and N6 M3 hands share the one SkinPass pipeline: it is
    // created once whenever either pass runs, never duplicated.
    const bool handsActive = !view.pip && view.hands.active;
    skin::Pipeline skinPipe;
    if (view.skin.active || handsActive) {
        if (!skin::createPipeline(device, skinPipe)) {
            return false;
        }
    }

    std::string skinReceipt;
    std::vector<detail::ComPtr<ID3D11Buffer>> skinBuffers;
    if (view.skin.active) {
        level_skin::Stream issued;
        if (!skin::issue(
                device, deferred.Get(), view.skin, view.viewProjection, skinPipe,
                pipe.rasterizer.Get(), pipe.depthStencil.Get(), pipe.blend.Get(),
                skinBuffers, issued)) {
            return false;
        }
        if (!skin::receiptBytes(issued, skinReceipt)) {
            Msg("LEVELDRAW error r4skin_receipt_limit");
            return false;
        }
    }

    // N6 M3: hands diagnostic pass, immediately after the skin pass and
    // before the command list finishes (readbacks and output follow the
    // execute). Main only, armed only; same isolated deferred context, MRT
    // pair, scissor and depth LESS writes, same single skin pipeline with
    // handsProjection as vp and the separate hands ID space; the full
    // viewport switches to MinDepth=0, MaxDepth=0.02 (CRender::rmNear) for
    // the pass and is restored right after. No depth clear, no duplicated
    // PSO/cache or mapped upload reads. The immutable buffers stay alive
    // until the command list below has executed.
    std::string handsReceipt;
    std::vector<detail::ComPtr<ID3D11Buffer>> handsBuffers;
    if (handsActive) {
        if (!level_hands::validate(view)) {
            Msg("LEVELDRAW error r4hands_validate");
            return false;
        }
        const D3D11_VIEWPORT handsVp{
            0.0f, 0.0f, static_cast<float>(view.width), static_cast<float>(view.height), 0.0f, 0.02f
        };
        deferred->RSSetViewports(1u, &handsVp);
        level_skin::Stream issuedHands;
        if (!skin::issueHands(
                device, deferred.Get(), view.hands, view.handsProjection, skinPipe,
                pipe.rasterizer.Get(), pipe.depthStencil.Get(), pipe.blend.Get(),
                handsBuffers, issuedHands)) {
            return false;
        }
        deferred->RSSetViewports(1u, &vp); // restore the original full viewport
        if (!skin::receiptBytes(issuedHands, handsReceipt)) {
            Msg("LEVELDRAW error r4hands_receipt_limit");
            return false;
        }
    }

    detail::ComPtr<ID3D11CommandList> cmdList;
    hr = deferred->FinishCommandList(FALSE, &cmdList);
    if (FAILED(hr) || !cmdList) {
        Msg("LEVELDRAW error r4surf_finish_cmdlist_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    // RestoreContextState=TRUE saves and restores the immediate context
    // state around the command list, exactly as the existing N2 control
    // draw does; no control resource survives into the normal path.
    immCtx->ExecuteCommandList(cmdList.Get(), TRUE);

    std::vector<uint8_t> idBytes;
    std::vector<uint8_t> colorBytes;
    std::vector<uint8_t> depthBytes;
    if (!detail::readbackTight4Bpp(immCtx, targets.idTex.Get(), targets.idStaging.Get(), view.width, view.height, idBytes, "id") ||
        !detail::readbackTight4Bpp(immCtx, targets.colorTex.Get(), targets.colorStaging.Get(), view.width, view.height, colorBytes, "color") ||
        !detail::readbackTight4Bpp(immCtx, targets.depthTex.Get(), targets.depthStaging.Get(), view.width, view.height, depthBytes, "depth")) {
        return false;
    }

    const size_t expectedBytes = static_cast<size_t>(view.width) * static_cast<size_t>(view.height) * 4u;
    if (idBytes.size() != expectedBytes || colorBytes.size() != expectedBytes || depthBytes.size() != expectedBytes) {
        Msg("LEVELDRAW error r4diag_readback_size_mismatch");
        return false;
    }

    const wchar_t* prefix = view.pip ? L"pip" : L"main";
    const std::wstring idPath = detail::joinPath(view.directory, (std::wstring(prefix) + L".id.raw").c_str());
    const std::wstring colorPath = detail::joinPath(view.directory, (std::wstring(prefix) + L".color.raw").c_str());
    const std::wstring depthPath = detail::joinPath(view.directory, (std::wstring(prefix) + L".depth.raw").c_str());
    const std::wstring issuedPath = detail::joinPath(view.directory, (std::wstring(prefix) + L".issued").c_str());

    if (!detail::writeNewFile(idPath, idBytes.data(), idBytes.size(), "id") ||
        !detail::writeNewFile(colorPath, colorBytes.data(), colorBytes.size(), "color") ||
        !detail::writeNewFile(depthPath, depthBytes.data(), depthBytes.size(), "depth") ||
        !detail::writeNewFile(issuedPath, receipt.data(), receipt.size(), "issued")) {
        return false;
    }

    // N4 M3: the .trees receipt exists only for foliage views (zero bytes
    // when no tree drew) and carries exactly the submitted words above.
    if (view.foliage) {
        const std::wstring treesPath =
            detail::joinPath(view.directory, (std::wstring(prefix) + L".trees").c_str());
        if (!detail::writeNewFile(treesPath, treeReceipt.data(), treeReceipt.size(), "trees")) {
            return false;
        }
    }

    // N6.1: the .rigid receipt exists only for sampled active views (zero bytes
    // when no rigid draw issued) and carries exactly the issued 46-word LE
    // records above, written CREATE_NEW like every other receipt file.
    if (view.rigid.active) {
        const std::wstring rigidPath =
            detail::joinPath(view.directory, (std::wstring(prefix) + L".rigid").c_str());
        if (!detail::writeNewFile(rigidPath, rigidReceipt.data(), rigidReceipt.size(), "rigid")) {
            return false;
        }
    }

    // N6 M2: the .skin receipt exists only for sampled active views (zero
    // bytes when no skin draw issued) and carries exactly the issued LE
    // receipt words above, written CREATE_NEW like every other receipt file.
    if (view.skin.active) {
        const std::wstring skinPath =
            detail::joinPath(view.directory, (std::wstring(prefix) + L".skin").c_str());
        if (!detail::writeNewFile(skinPath, skinReceipt.data(), skinReceipt.size(), "skin")) {
            return false;
        }
    }

    // N6 M3: the .hands receipt exists only for armed main views (never in
    // PiP and never when the hands stream is inactive; zero bytes when the
    // active stream issued no draws) and carries exactly the issued LE
    // receipt words above, written CREATE_NEW like every other receipt file.
    if (handsActive) {
        const std::wstring handsPath =
            detail::joinPath(view.directory, (std::wstring(prefix) + L".hands").c_str());
        if (!detail::writeNewFile(handsPath, handsReceipt.data(), handsReceipt.size(), "hands")) {
            return false;
        }
    }

    return true;
}

inline bool submit(const level_view::View& view, CRender& renderer) {
    // N4 M2: the loaded surface catalog is the mode signal for both adapters;
    // the world then renders through the shared reduced surface shader. Every
    // other mode keeps the exact legacy path below.
    if (level_surface::instance().ready)
        return submitSurface(view, renderer);

    // N4 M3: foliage views require the surface path above; the legacy
    // diagnostic never draws or receipts trees, so this fails closed instead
    // of silently dropping them.
    if (view.foliage || !view.trees.empty()) {
        Msg("LEVELDRAW error r4diag_foliage_requires_surface");
        return false;
    }

    std::string err;
    if (!level_view::validateViewHeader(view, err)) {
        Msg("LEVELDRAW error r4diag_%s", err.c_str());
        return false;
    }

    ID3D11Device* device = HW.pDevice;
    ID3D11DeviceContext* immCtx = HW.get_context(CHW::IMM_CTX_ID);
    if (!device || !immCtx) {
        Msg("LEVELDRAW error r4diag_missing_d3d11_device");
        return false;
    }

    std::vector<detail::ResolvedDraw> draws;
    if (!detail::validateDrawsAndResolveBuffers(view, renderer, draws)) {
        return false;
    }

    detail::Targets targets;
    if (!detail::createTargets(device, view.width, view.height, targets)) {
        return false;
    }

    detail::Pipeline pipe;
    if (!detail::createPipeline(device, pipe)) {
        return false;
    }

    detail::ComPtr<ID3D11DeviceContext> deferred;
    HRESULT hr = device->CreateDeferredContext(0u, &deferred);
    if (FAILED(hr) || !deferred) {
        Msg("LEVELDRAW error r4diag_create_deferred_ctx_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    const float clearZero[4]{ 0.0f, 0.0f, 0.0f, 0.0f };
    deferred->ClearRenderTargetView(targets.idRtv.Get(), clearZero);
    deferred->ClearRenderTargetView(targets.colorRtv.Get(), clearZero);
    deferred->ClearDepthStencilView(targets.dsv.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0u);

    ID3D11RenderTargetView* rtvs[2]{ targets.idRtv.Get(), targets.colorRtv.Get() };
    deferred->OMSetRenderTargets(2u, rtvs, targets.dsv.Get());
    deferred->OMSetDepthStencilState(pipe.depthStencil.Get(), 0u);
    deferred->OMSetBlendState(pipe.blend.Get(), nullptr, 0xFFFFFFFFu);

    const D3D11_VIEWPORT vp{
        0.0f, 0.0f, static_cast<float>(view.width), static_cast<float>(view.height), 0.0f, 1.0f
    };
    const D3D11_RECT scissor{
        0, 0, static_cast<LONG>(view.width), static_cast<LONG>(view.height)
    };
    deferred->RSSetState(pipe.rasterizer.Get());
    deferred->RSSetViewports(1u, &vp);
    deferred->RSSetScissorRects(1u, &scissor);

    deferred->IASetInputLayout(pipe.inputLayout.Get());
    deferred->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    deferred->VSSetShader(pipe.vs.Get(), nullptr, 0u);
    deferred->PSSetShader(pipe.ps.Get(), nullptr, 0u);
    ID3D11Buffer* cbPtr = pipe.constantBuffer.Get();
    deferred->VSSetConstantBuffers(0u, 1u, &cbPtr);

    std::string receipt;
    receipt.reserve(draws.size() * 64u);

    for (const detail::ResolvedDraw& item : draws) {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        hr = deferred->Map(cbPtr, 0u, D3D11_MAP_WRITE_DISCARD, 0u, &mapped);
        if (FAILED(hr) || !mapped.pData) {
            Msg("LEVELDRAW error r4diag_map_cb_0x%08x", static_cast<unsigned>(hr));
            return false;
        }
        auto* lc = static_cast<detail::LevelConstants*>(mapped.pData);
        std::memcpy(lc->vp, view.viewProjection, sizeof(lc->vp));
        lc->visual = item.draw.visual;
        lc->material = item.draw.material;
        lc->pad0 = 0u;
        lc->pad1 = 0u;
        deferred->Unmap(cbPtr, 0u);

        const UINT stride = item.draw.stride;
        const UINT offset = 0u;
        deferred->IASetVertexBuffers(0u, 1u, &item.vb, &stride, &offset);
        deferred->IASetIndexBuffer(item.ib, DXGI_FORMAT_R16_UINT, 0u);
        deferred->DrawIndexed(
            item.draw.indexCount,
            item.draw.firstIndex,
            static_cast<INT>(item.draw.baseVertex));

        char line[192];
        const int len = std::snprintf(
            line, sizeof(line), "%u %u %u %u %u %u %u %u %u %u\n",
            item.draw.ordinal,
            item.draw.visual,
            item.draw.material,
            item.draw.vb,
            item.draw.ib,
            item.draw.stride,
            item.draw.baseVertex,
            item.draw.vertexCount,
            item.draw.firstIndex,
            item.draw.indexCount);
        if (len <= 0 || static_cast<size_t>(len) >= sizeof(line)) {
            Msg("LEVELDRAW error r4diag_format_receipt");
            return false;
        }
        receipt.append(line, static_cast<size_t>(len));
    }

    detail::ComPtr<ID3D11CommandList> cmdList;
    hr = deferred->FinishCommandList(FALSE, &cmdList);
    if (FAILED(hr) || !cmdList) {
        Msg("LEVELDRAW error r4diag_finish_cmdlist_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    immCtx->ExecuteCommandList(cmdList.Get(), TRUE);

    std::vector<uint8_t> idBytes;
    std::vector<uint8_t> colorBytes;
    std::vector<uint8_t> depthBytes;
    if (!detail::readbackTight4Bpp(immCtx, targets.idTex.Get(), targets.idStaging.Get(), view.width, view.height, idBytes, "id") ||
        !detail::readbackTight4Bpp(immCtx, targets.colorTex.Get(), targets.colorStaging.Get(), view.width, view.height, colorBytes, "color") ||
        !detail::readbackTight4Bpp(immCtx, targets.depthTex.Get(), targets.depthStaging.Get(), view.width, view.height, depthBytes, "depth")) {
        return false;
    }

    const size_t expectedBytes = static_cast<size_t>(view.width) * static_cast<size_t>(view.height) * 4u;
    if (idBytes.size() != expectedBytes || colorBytes.size() != expectedBytes || depthBytes.size() != expectedBytes) {
        Msg("LEVELDRAW error r4diag_readback_size_mismatch");
        return false;
    }

    const wchar_t* prefix = view.pip ? L"pip" : L"main";
    const std::wstring idPath = detail::joinPath(view.directory, (std::wstring(prefix) + L".id.raw").c_str());
    const std::wstring colorPath = detail::joinPath(view.directory, (std::wstring(prefix) + L".color.raw").c_str());
    const std::wstring depthPath = detail::joinPath(view.directory, (std::wstring(prefix) + L".depth.raw").c_str());
    const std::wstring issuedPath = detail::joinPath(view.directory, (std::wstring(prefix) + L".issued").c_str());

    if (!detail::writeNewFile(idPath, idBytes.data(), idBytes.size(), "id") ||
        !detail::writeNewFile(colorPath, colorBytes.data(), colorBytes.size(), "color") ||
        !detail::writeNewFile(depthPath, depthBytes.data(), depthBytes.size(), "depth") ||
        !detail::writeNewFile(issuedPath, receipt.data(), receipt.size(), "issued")) {
        return false;
    }

    return true;
}

} // namespace r4diag
