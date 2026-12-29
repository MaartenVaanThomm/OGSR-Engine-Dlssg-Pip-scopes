#pragma once
#include "../../Include/r5_diag_gate.h"
// Synchronous, diagnostic-only immediate-context readback. Hashes complete
// logical rows (including depth/stencil bits), not viewport/scissor contents.
// This stalls the GPU and does not freeze inputs for replay. Only single-sample
// Texture2D views and the formats below are supported. GPT-6.1 Terra.
// Requires -r4_readback, -r4_snapshot, -r4_draw_capture and -r4_stationary;
// selection follows -r4_draw_offset. Only Release x64 captures are selected.
// Lines in execution order: R4ATTACH hash <frame> <pip|main> <rt0..rt7|depth|sun0..sun2>
// <width> <height> <numeric resource DXGI_FORMAT> <16-digit FNV-1a-64>.
// Failures: R4ATTACH error <frame> <view> <role> <reason> [details].
// Hashes cover raw resource bytes row-major, including stencil, excluding row
// pitch padding. They cover the entire selected subresource, not just written
// pixels; untouched pixels can contain prior or undefined data. Empty MRT slots
// and cascades without a shadow pass are omitted. Shared-sun reuse has no new
// cascade submission. Copies and Map synchronize and perturb timing; hashes are
// diagnostic evidence, not proof of replay or visual equivalence. Copy operations
// have no HRESULT; device/debug-layer errors must also be checked in live runs.
#include <algorithm>
#include <cstdint>
#include <cwchar>
#include <shellapi.h>
#include "r4_draw_capture.h"

namespace r4attach {
inline bool enabled(unsigned frame) {
#if defined(NDEBUG) && defined(_WIN64)
    static const bool requested = [] {
        int argc = 0; auto argv = r5_diag_gate::argv(&argc);
        bool found = false;
        if (argv) { for (int i = 1; i < argc; ++i) if (!std::wcscmp(argv[i], L"-r4_readback")) found = true; LocalFree(argv); }
        return found;
    }();
    return requested && r4draw::selected(frame) && r4draw::snapshotEnabled();
#else
    return false;
#endif
}
// Twin comparisons require -r4_twin and either -r4_ordered or -r4_final.
inline bool twinEnabled(unsigned frame) {
    static const bool requested = [] {
        int argc = 0; auto argv = r5_diag_gate::argv(&argc);
        bool twin = false, ordered = false, final = false;
        if (argv) {
            for (int i = 1; i < argc; ++i) {
                if (!std::wcscmp(argv[i], L"-r4_twin")) twin = true;
                else if (!std::wcscmp(argv[i], L"-r4_ordered")) ordered = true;
                else if (!std::wcscmp(argv[i], L"-r4_final")) final = true;
            }
            LocalFree(argv);
        }
        return twin && (ordered || final);
    }();
    return requested && enabled(frame);
}
inline void read(ID3D11View* view, unsigned mip, unsigned slice, unsigned frame, bool pip, const char* role) {
    const char* v = pip ? "pip" : "main";
    if (!view) { Msg("R4ATTACH error %u %s %s null_view", frame, v, role); return; }
    ID3D11Resource* resource = nullptr; view->GetResource(&resource);
    ID3D11Texture2D* source = nullptr;
    HRESULT hr = resource ? resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&source)) : E_FAIL;
    if (resource) resource->Release();
    if (FAILED(hr)) { Msg("R4ATTACH error %u %s %s resource_type", frame, v, role); return; }
    D3D11_TEXTURE2D_DESC d{}; source->GetDesc(&d);
    unsigned bytes = 0;
    switch (d.Format) {
    case DXGI_FORMAT_R16G16B16A16_FLOAT: bytes = 8; break;
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R16G16_FLOAT:
    case DXGI_FORMAT_R24G8_TYPELESS: bytes = 4; break;
    default: break;
    }
    const char* error = nullptr;
    if (!bytes) error = "format";
    else if (d.SampleDesc.Count != 1 || d.SampleDesc.Quality != 0) error = "msaa";
    else if (mip >= d.MipLevels || slice >= d.ArraySize) error = "subresource";
    if (error) { Msg("R4ATTACH error %u %s %s %s format=%u", frame, v, role, error, unsigned(d.Format)); source->Release(); return; }
    const unsigned width = (std::max)(1u, d.Width >> mip), height = (std::max)(1u, d.Height >> mip);
    D3D11_TEXTURE2D_DESC staging{};
    staging.Width = width; staging.Height = height; staging.MipLevels = staging.ArraySize = 1;
    staging.Format = d.Format; staging.SampleDesc.Count = 1;
    staging.Usage = D3D11_USAGE_STAGING; staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    auto context = HW.get_context(CHW::IMM_CTX_ID);
    ID3D11Device* device = nullptr; context->GetDevice(&device);
    ID3D11Texture2D* copy = nullptr; hr = device->CreateTexture2D(&staging, nullptr, &copy); device->Release();
    if (FAILED(hr)) { Msg("R4ATTACH error %u %s %s create hr=%08x", frame, v, role, unsigned(hr)); source->Release(); return; }
    context->CopySubresourceRegion(copy, 0, 0, 0, 0, source, D3D11CalcSubresource(mip, slice, d.MipLevels), nullptr);
    D3D11_MAPPED_SUBRESOURCE mapped{}; hr = context->Map(copy, 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) Msg("R4ATTACH error %u %s %s map hr=%08x", frame, v, role, unsigned(hr));
    else {
        uint64_t hash = UINT64_C(14695981039346656037);
        for (unsigned y = 0; y < height; ++y) {
            const auto row = static_cast<const unsigned char*>(mapped.pData) + size_t(y) * mapped.RowPitch;
            for (size_t x = 0; x < size_t(width) * bytes; ++x) { hash ^= row[x]; hash *= UINT64_C(1099511628211); }
        }
        context->Unmap(copy, 0);
        Msg("R4ATTACH hash %u %s %s %u %u %u %016llx", frame, v, role, width, height, unsigned(d.Format), static_cast<unsigned long long>(hash));
    }
    copy->Release(); source->Release();
}
inline void rtv(ID3D11RenderTargetView* view, unsigned frame, bool pip, const char* role) {
    D3D11_RENDER_TARGET_VIEW_DESC d{}; view->GetDesc(&d);
    if (d.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D) read(view, d.Texture2D.MipSlice, 0, frame, pip, role);
    else if (d.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2DARRAY && d.Texture2DArray.ArraySize == 1) read(view, d.Texture2DArray.MipSlice, d.Texture2DArray.FirstArraySlice, frame, pip, role);
    else Msg("R4ATTACH error %u %s %s view_dimension", frame, pip ? "pip" : "main", role);
}
inline void dsv(ID3D11DepthStencilView* view, unsigned frame, bool pip, const char* role) {
    if (!view) { Msg("R4ATTACH error %u %s %s null_view", frame, pip ? "pip" : "main", role); return; }
    D3D11_DEPTH_STENCIL_VIEW_DESC d{}; view->GetDesc(&d);
    if (d.ViewDimension == D3D11_DSV_DIMENSION_TEXTURE2D) read(view, d.Texture2D.MipSlice, 0, frame, pip, role);
    else if (d.ViewDimension == D3D11_DSV_DIMENSION_TEXTURE2DARRAY && d.Texture2DArray.ArraySize == 1) read(view, d.Texture2DArray.MipSlice, d.Texture2DArray.FirstArraySlice, frame, pip, role);
    else Msg("R4ATTACH error %u %s %s view_dimension", frame, pip ? "pip" : "main", role);
}
inline void gbuffer(unsigned frame, bool pip) {
    if (!enabled(frame)) return;
    ID3D11RenderTargetView* views[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
    ID3D11DepthStencilView* depth = nullptr;
    HW.get_context(CHW::IMM_CTX_ID)->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, views, &depth);
    const char* roles[] = {"rt0", "rt1", "rt2", "rt3", "rt4", "rt5", "rt6", "rt7"};
    for (unsigned i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
        if (views[i]) { rtv(views[i], frame, pip, roles[i]); views[i]->Release(); }
    dsv(depth, frame, pip, "depth"); if (depth) depth->Release();
}
}
