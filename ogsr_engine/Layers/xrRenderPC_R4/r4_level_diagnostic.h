#pragma once
// R4 D3D11 reference level diagnostic backend (N2 M2/M3).
// Included in engine PCH context (r4_R_render.cpp via level_view_bridge.h after r4.h).

#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <wrl/client.h>

#include "../../Include/level_view.h"
#include "../xrRenderDX10/level_diagnostic_shader.h"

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

} // namespace detail

inline bool submit(const level_view::View& view, CRender& renderer) {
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
