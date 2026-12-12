#include "stdafx.h"
#include "r4_twin.h"
#include <wrl/client.h>
#include <shellapi.h>
#include <array>
#include <algorithm>
#include <cstring>
#include <cwchar>
#include <cstdint>

#pragma comment(lib, "shell32.lib")
namespace r4twin {
namespace {
using Microsoft::WRL::ComPtr;
struct Attachment {
    ComPtr<ID3D11View> original;
    ComPtr<ID3D11Texture2D> source, twin;
    ComPtr<ID3D11RenderTargetView> rt;
    ComPtr<ID3D11DepthStencilView> depth;
    D3D11_TEXTURE2D_DESC desc{};
    unsigned mip = 0, slice = 0, bytes = 0;
};
struct Scope {
    Attachment a[5];
    unsigned frame = 0, draws = 0, casterEligible = 0;
    int cascade = -1;
    bool pip = false, active = false, initialized = false, failed = false, bound = false, sealed = false;
};
std::array<Scope, R__NUM_CONTEXTS> scopes;
const char* role(const Scope& s, unsigned i) {
    static const char* names[] = {"rt0", "rt1", "rt2", "rt3", "depth"};
    static const char* sun[] = {"sun0", "sun1", "sun2"};
    return i == 4 && s.cascade >= 0 && s.cascade < 3 ? sun[s.cascade] : names[i];
}
void error(const Scope& s, unsigned i, const char* reason) {
    Msg("R4TWIN error %u %s %s %s", s.frame, s.pip ? "pip" : "main", role(s, i), reason);
}
bool marker() {
    static const bool result = [] {
        int argc = 0; auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        bool found = false;
        if (argv) { for (int i = 1; i < argc; ++i) if (!std::wcscmp(argv[i], L"-r4_marker")) found = true; LocalFree(argv); }
        return found;
    }();
    return result;
}
bool fault() {
    static const bool result = [] {
        int argc = 0; auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        bool found = false;
        if (argv) { for (int i = 1; i < argc; ++i) if (!std::wcscmp(argv[i], L"-r4_twin_fault")) found = true; LocalFree(argv); }
        return found;
    }();
    return result;
}
unsigned pixelBytes(DXGI_FORMAT f) {
    switch (f) {
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return 8;
    case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R16G16_FLOAT:
    case DXGI_FORMAT_R24G8_TYPELESS: return 4;
    default: return 0;
    }
}
bool create(Scope& s, unsigned i, ID3D11View* view, ID3D11DeviceContext* ctx) {
    if (!view) return true;
    auto& a = s.a[i]; a.original = view;
    ComPtr<ID3D11Resource> resource; view->GetResource(resource.GetAddressOf());
    if (!resource || FAILED(resource.As(&a.source))) { error(s, i, "resource_type"); return false; }
    a.source->GetDesc(&a.desc); a.bytes = pixelBytes(a.desc.Format);
    if (!a.bytes || a.desc.SampleDesc.Count != 1 || a.desc.SampleDesc.Quality ||
        a.desc.Usage != D3D11_USAGE_DEFAULT || a.desc.MiscFlags) {
        error(s, i, "unsupported_resource"); return false;
    }
    D3D11_RENDER_TARGET_VIEW_DESC rd{}; D3D11_DEPTH_STENCIL_VIEW_DESC dd{};
    if (i < 4) {
        static_cast<ID3D11RenderTargetView*>(view)->GetDesc(&rd);
        if (rd.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D) a.mip = rd.Texture2D.MipSlice;
        else if (rd.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2DARRAY && rd.Texture2DArray.ArraySize == 1) {
            a.mip = rd.Texture2DArray.MipSlice; a.slice = rd.Texture2DArray.FirstArraySlice;
        } else { error(s, i, "view_dimension"); return false; }
    } else {
        static_cast<ID3D11DepthStencilView*>(view)->GetDesc(&dd);
        if (dd.ViewDimension == D3D11_DSV_DIMENSION_TEXTURE2D) a.mip = dd.Texture2D.MipSlice;
        else if (dd.ViewDimension == D3D11_DSV_DIMENSION_TEXTURE2DARRAY && dd.Texture2DArray.ArraySize == 1) {
            a.mip = dd.Texture2DArray.MipSlice; a.slice = dd.Texture2DArray.FirstArraySlice;
        } else { error(s, i, "view_dimension"); return false; }
    }
    if (a.mip >= a.desc.MipLevels || a.slice >= a.desc.ArraySize) { error(s, i, "subresource"); return false; }
    ComPtr<ID3D11Device> device; ctx->GetDevice(device.GetAddressOf());
    HRESULT hr = device->CreateTexture2D(&a.desc, nullptr, a.twin.GetAddressOf());
    if (SUCCEEDED(hr)) hr = i < 4 ? device->CreateRenderTargetView(a.twin.Get(), &rd, a.rt.GetAddressOf()) :
        device->CreateDepthStencilView(a.twin.Get(), &dd, a.depth.GetAddressOf());
    if (FAILED(hr)) { error(s, i, "create_clone_or_view"); return false; }
    ctx->CopyResource(a.twin.Get(), a.source.Get());
    return true;
}
void read(Scope& s, unsigned i, ID3D11DeviceContext* ctx) {
    auto& a = s.a[i]; if (!a.original) return;
    if (i == 1 && marker() && a.desc.Format != DXGI_FORMAT_R8G8B8A8_UNORM) { error(s, i, "marker_format"); return; }
    const unsigned w = (std::max)(1u, a.desc.Width >> a.mip), h = (std::max)(1u, a.desc.Height >> a.mip);
    D3D11_TEXTURE2D_DESC d{}; d.Width = w; d.Height = h; d.MipLevels = d.ArraySize = 1;
    d.Format = a.desc.Format; d.SampleDesc.Count = 1; d.Usage = D3D11_USAGE_STAGING; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Device> dev; ctx->GetDevice(dev.GetAddressOf());
    ComPtr<ID3D11Texture2D> x, y;
    if (FAILED(dev->CreateTexture2D(&d, nullptr, x.GetAddressOf())) || FAILED(dev->CreateTexture2D(&d, nullptr, y.GetAddressOf()))) {
        error(s, i, "create_staging"); return;
    }
    const unsigned sub = D3D11CalcSubresource(a.mip, a.slice, a.desc.MipLevels);
    ctx->CopySubresourceRegion(x.Get(), 0, 0, 0, 0, a.source.Get(), sub, nullptr);
    ctx->CopySubresourceRegion(y.Get(), 0, 0, 0, 0, a.twin.Get(), sub, nullptr);
    D3D11_MAPPED_SUBRESOURCE mx{}, my{};
    if (FAILED(ctx->Map(x.Get(), 0, D3D11_MAP_READ, 0, &mx))) { error(s, i, "map_original"); return; }
    if (FAILED(ctx->Map(y.Get(), 0, D3D11_MAP_READ, 0, &my))) { ctx->Unmap(x.Get(), 0); error(s, i, "map_twin"); return; }
    uint64_t different = 0, originalMarkers = 0, twinMarkers = 0; unsigned firstX = 0, firstY = 0;
    for (unsigned row = 0; row < h; ++row) {
        const auto* px = static_cast<const unsigned char*>(mx.pData) + size_t(row) * mx.RowPitch;
        const auto* py = static_cast<const unsigned char*>(my.pData) + size_t(row) * my.RowPitch;
        for (unsigned col = 0; col < w; ++col) {
            const auto* original = px + size_t(col) * a.bytes;
            const auto* twin = py + size_t(col) * a.bytes;
            if (std::memcmp(original, twin, a.bytes)) {
                if (!different) { firstX = col; firstY = row; } ++different;
            }
            if (i == 1 && marker()) {
                static const unsigned char color[] = {17, 103, 229, 191};
                originalMarkers += std::memcmp(original, color, sizeof(color)) == 0;
                twinMarkers += std::memcmp(twin, color, sizeof(color)) == 0;
            }
        }
    }
    ctx->Unmap(y.Get(), 0); ctx->Unmap(x.Get(), 0);
    if (i == 1 && marker())
        Msg("R4MARK %u %s %llu %llu", s.frame, s.pip ? "pip" : "main",
            static_cast<unsigned long long>(originalMarkers), static_cast<unsigned long long>(twinMarkers));
    Msg("R4TWIN diff %u %s %s %u %u %u %u %llu %u %u", s.frame, s.pip ? "pip" : "main", role(s, i), w, h,
        unsigned(a.desc.Format), s.draws, static_cast<unsigned long long>(different), firstX, firstY);
}
}
// Opt-in shadow caster faults with external linkage (matches r4_twin.h).
// Exact switches; both together conflict and apply no fault.
// Authored by muse-spark-1.3 (Muse Code).
bool casterSkipEnabled() {
    static const bool result = [] {
        int argc = 0; auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        bool found = false;
        if (argv) { for (int i = 1; i < argc; ++i) if (!std::wcscmp(argv[i], L"-r4_caster_skip")) found = true; LocalFree(argv); }
        return found;
    }();
    return result;
}
bool casterMatrixEnabled() {
    static const bool result = [] {
        int argc = 0; auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        bool found = false;
        if (argv) { for (int i = 1; i < argc; ++i) if (!std::wcscmp(argv[i], L"-r4_caster_matrix")) found = true; LocalFree(argv); }
        return found;
    }();
    return result;
}
bool casterConflict() { return casterSkipEnabled() && casterMatrixEnabled(); }
const char* casterModeName() {
    if (casterSkipEnabled()) return "skip";
    if (casterMatrixEnabled()) return "matrix";
    return "normal";
}
CasterFault noteCasterDraw(unsigned context, bool eligibleShadow) {
    if (!eligibleShadow) return CasterFault::Normal;
    if (context >= scopes.size()) return CasterFault::Normal;
    auto& s = scopes[context];
    // Faults and counts live only inside an active cascade twin bind; the main
    // scope (cascade -1) and unbound calls stay on the normal twin path.
    if (!s.active || !s.bound || s.cascade < 0) return CasterFault::Normal;
    ++s.casterEligible;
    if (casterConflict()) return CasterFault::Conflict;
    if (casterSkipEnabled()) return CasterFault::Skip;
    if (casterMatrixEnabled()) return CasterFault::Matrix;
    return CasterFault::Normal;
}
void begin(unsigned context, unsigned frame, bool pip, int cascade) {
    if (context >= scopes.size()) { Msg("R4TWIN error invalid_context"); return; }
    auto& s = scopes[context];
    if (s.active || s.sealed || s.bound) { error(s, 4, "scope_in_use"); return; }
    s = Scope{}; s.frame = frame; s.pip = pip; s.cascade = cascade;
    if (cascade < -1 || cascade > 2) { error(s, 4, "invalid_cascade"); return; }
    s.active = true;
}
bool bind(CBackend& cmd) {
    const unsigned id = cmd.context_id; if (id >= scopes.size()) return false;
    auto& s = scopes[id]; if (!s.active || s.failed) return false;
    if (s.bound) { error(s, 4, "already_bound"); s.failed = true; return false; }
    ID3D11View* views[5] = {cmd.get_RT(0), cmd.get_RT(1), cmd.get_RT(2), cmd.get_RT(3), cmd.get_ZB()};
    auto* ctx = HW.get_context(id);
    if (!s.initialized) {
        s.initialized = true;
        for (unsigned i = 0; i < 5; ++i) if (!create(s, i, views[i], ctx)) { s.failed = true; return false; }
        for (unsigned i = 0; i < 5; ++i) for (unsigned j = 0; j < i; ++j)
            if (s.a[i].source && s.a[i].source.Get() == s.a[j].source.Get()) { error(s, i, "aliased_attachments"); s.failed = true; return false; }
        if (!views[4] && !views[0] && !views[1] && !views[2] && !views[3]) { error(s, 4, "no_attachments"); s.failed = true; return false; }
    } else for (unsigned i = 0; i < 5; ++i) if (s.a[i].original.Get() != views[i]) {
        error(s, i, "attachments_changed"); s.failed = true; return false;
    }
    ID3D11RenderTargetView* rt[4] = {s.a[0].rt.Get(), s.a[1].rt.Get(), s.a[2].rt.Get(), s.a[3].rt.Get()};
    ctx->OMSetRenderTargets(4, rt, s.a[4].depth.Get()); s.bound = true; return true;
}
void restore(unsigned context) {
    if (context >= scopes.size()) return; auto& s = scopes[context];
    if (!s.bound) { error(s, 4, "restore_without_bind"); s.failed = true; return; }
    ID3D11RenderTargetView* rt[4] = {static_cast<ID3D11RenderTargetView*>(s.a[0].original.Get()), static_cast<ID3D11RenderTargetView*>(s.a[1].original.Get()), static_cast<ID3D11RenderTargetView*>(s.a[2].original.Get()), static_cast<ID3D11RenderTargetView*>(s.a[3].original.Get())};
    HW.get_context(context)->OMSetRenderTargets(4, rt, static_cast<ID3D11DepthStencilView*>(s.a[4].original.Get()));
    s.bound = false; ++s.draws;
}
void seal(unsigned context) {
    if (context >= scopes.size()) return; auto& s = scopes[context];
    if (!s.active || s.bound) { error(s, 4, "invalid_seal"); s.failed = true; if (s.bound) restore(context); }
    s.active = false; s.sealed = true;
}
void compare(unsigned context) {
    if (context >= scopes.size()) return; auto& s = scopes[context];
    if (!s.sealed) { error(s, 4, "compare_before_seal"); return; }
    // Both caster switches together fail closed: report, apply no fault.
    if (casterConflict()) { Msg("R4CASTTEST error caster_conflict"); s.failed = true; }
    if (!s.failed && !s.draws) { error(s, 4, "no_draws"); s.failed = true; }
    if (!s.failed) {
        auto* ctx = HW.get_context(CHW::IMM_CTX_ID);
        if (fault()) {
            D3D11_DEPTH_STENCIL_VIEW_DESC depthDesc{};
            if (s.a[4].depth) s.a[4].depth->GetDesc(&depthDesc);
            if (s.a[4].depth && !(depthDesc.Flags & D3D11_DSV_READ_ONLY_DEPTH)) ctx->ClearDepthStencilView(s.a[4].depth.Get(), D3D11_CLEAR_DEPTH, 0.f, 0);
            else { error(s, 4, "fault_no_depth"); s.failed = true; }
        }
        if (!s.failed) for (unsigned i = 0; i < 5; ++i) read(s, i, ctx);
        // One line per compared sun cascade, next to the R4TWIN diffs. Normal
        // mode still counts eligible visits; draws above still count visited
        // slots when a fault omits or moves twin draws.
        if (!s.failed && s.cascade >= 0)
            Msg("R4CASTTEST %u %s %d %s %u", s.frame, s.pip ? "pip" : "main",
                s.cascade, casterModeName(), s.casterEligible);
    }
    s = Scope{};
}
}
#include "r4_attachment.h"
namespace r4final {
namespace {
using Microsoft::WRL::ComPtr;
struct FinalScope {
    ComPtr<ID3D11RenderTargetView> base, mirrorView;
    ComPtr<ID3D11Texture2D> source, mirror;
    D3D11_TEXTURE2D_DESC desc{};
    unsigned frame = 0, draws = 0;
    bool active = false, failed = false, bound = false;
};
FinalScope scope;
bool flag(const wchar_t* name) {
    int argc = 0; auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool found = false;
    if (argv) { for (int i = 1; i < argc; ++i) if (!std::wcscmp(argv[i], name)) found = true; LocalFree(argv); }
    return found;
}
void error(const char* reason) { Msg("R4FINAL error %u %s", scope.frame, reason); scope.failed = true; }
}
void reset() { scope = FinalScope{}; }
void begin(CBackend& cmd, ID3D11RenderTargetView* base, unsigned frame) {
    static const bool requested = flag(L"-r4_final");
    if (!requested || !r4attach::enabled(frame)) return;
    if (scope.active) { error("duplicate_begin"); return; }
    reset(); scope.frame = frame; scope.active = true;
    if (cmd.context_id != CHW::IMM_CTX_ID || !base) { error("invalid_context_or_base"); return; }
    scope.base = base;
    ComPtr<ID3D11Resource> resource; base->GetResource(resource.GetAddressOf());
    if (!resource || FAILED(resource.As(&scope.source))) { error("resource_type"); return; }
    scope.source->GetDesc(&scope.desc);
    D3D11_RENDER_TARGET_VIEW_DESC view{}; base->GetDesc(&view);
    const auto& d = scope.desc;
    if (view.ViewDimension != D3D11_RTV_DIMENSION_TEXTURE2D || view.Texture2D.MipSlice != 0 ||
        d.MipLevels != 1 || d.ArraySize != 1 || d.SampleDesc.Count != 1 || d.SampleDesc.Quality ||
        d.Usage != D3D11_USAGE_DEFAULT || d.Format != view.Format ||
        (d.Format != DXGI_FORMAT_R8G8B8A8_UNORM && d.Format != DXGI_FORMAT_R8G8B8A8_UNORM_SRGB &&
         d.Format != DXGI_FORMAT_B8G8R8A8_UNORM && d.Format != DXGI_FORMAT_B8G8R8A8_UNORM_SRGB)) {
        error("unsupported_resource_or_view"); return;
    }
    D3D11_TEXTURE2D_DESC clone = d;
    clone.BindFlags = D3D11_BIND_RENDER_TARGET; clone.CPUAccessFlags = 0; clone.MiscFlags = 0;
    auto* ctx = HW.get_context(CHW::IMM_CTX_ID);
    ComPtr<ID3D11Device> device; ctx->GetDevice(device.GetAddressOf());
    HRESULT hr = device->CreateTexture2D(&clone, nullptr, scope.mirror.GetAddressOf());
    if (SUCCEEDED(hr)) hr = device->CreateRenderTargetView(scope.mirror.Get(), &view, scope.mirrorView.GetAddressOf());
    if (FAILED(hr)) { error("create_mirror"); return; }
    const float sentinel[4] = {0.13f, 0.71f, 0.29f, 0.43f};
    ctx->ClearRenderTargetView(scope.mirrorView.Get(), sentinel);
}
bool bind(CBackend& cmd) {
    if (cmd.context_id != CHW::IMM_CTX_ID) return false;
    if (!scope.active || scope.failed) return false;
    auto* ctx = HW.get_context(CHW::IMM_CTX_ID);
    ID3D11RenderTargetView* rt[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
    ID3D11DepthStencilView* depth = nullptr;
    ID3D11UnorderedAccessView* uav[D3D11_PS_CS_UAV_REGISTER_COUNT]{};
    ctx->OMGetRenderTargetsAndUnorderedAccessViews(_countof(rt), rt, &depth, 0, _countof(uav), uav);
    bool target = rt[0] == scope.base.Get(), unsupported = depth != nullptr;
    for (unsigned i = 1; i < _countof(rt); ++i) {
        if (rt[i] == scope.base.Get()) target = true;
        unsupported |= rt[i] != nullptr;
    }
    unsupported |= rt[0] != scope.base.Get();
    for (auto* v : uav) { unsupported |= v != nullptr; if (v) v->Release(); }
    for (auto* v : rt) if (v) v->Release();
    if (depth) depth->Release();
    if (!target) return false;
    if (unsupported || scope.bound) { error("unsupported_output_bindings"); return false; }
    ID3D11RenderTargetView* mirror = scope.mirrorView.Get();
    ctx->OMSetRenderTargets(1, &mirror, nullptr); scope.bound = true; return true;
}
void restore() {
    if (!scope.bound) { error("restore_without_bind"); return; }
    ID3D11RenderTargetView* base = scope.base.Get();
    HW.get_context(CHW::IMM_CTX_ID)->OMSetRenderTargets(1, &base, nullptr);
    scope.bound = false; ++scope.draws;
}
void compare() {
    if (!scope.active) return;
    if (scope.bound) { restore(); error("still_bound"); }
    if (!scope.failed && !scope.draws) error("no_draws");
    if (scope.failed) { reset(); return; }
    auto* ctx = HW.get_context(CHW::IMM_CTX_ID);
    static const bool fault = flag(L"-r4_final_fault");
    if (fault) { const float color[4] = {1.f, 0.f, 1.f, 1.f}; ctx->ClearRenderTargetView(scope.mirrorView.Get(), color); }
    D3D11_TEXTURE2D_DESC d = scope.desc;
    d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; d.MiscFlags = 0;
    ComPtr<ID3D11Device> device; ctx->GetDevice(device.GetAddressOf());
    ComPtr<ID3D11Texture2D> a, b;
    if (FAILED(device->CreateTexture2D(&d, nullptr, a.GetAddressOf())) || FAILED(device->CreateTexture2D(&d, nullptr, b.GetAddressOf()))) {
        error("create_staging"); reset(); return;
    }
    ctx->CopyResource(a.Get(), scope.source.Get()); ctx->CopyResource(b.Get(), scope.mirror.Get());
    D3D11_MAPPED_SUBRESOURCE x{}, y{};
    if (FAILED(ctx->Map(a.Get(), 0, D3D11_MAP_READ, 0, &x))) { error("map_original"); reset(); return; }
    if (FAILED(ctx->Map(b.Get(), 0, D3D11_MAP_READ, 0, &y))) { ctx->Unmap(a.Get(), 0); error("map_mirror"); reset(); return; }
    uint64_t different = 0; unsigned firstX = 0, firstY = 0;
    for (unsigned row = 0; row < d.Height; ++row) {
        const auto* px = static_cast<const unsigned char*>(x.pData) + size_t(row) * x.RowPitch;
        const auto* py = static_cast<const unsigned char*>(y.pData) + size_t(row) * y.RowPitch;
        for (unsigned col = 0; col < d.Width; ++col) if (std::memcmp(px + size_t(col) * 4, py + size_t(col) * 4, 4)) {
            if (!different) { firstX = col; firstY = row; } ++different;
        }
    }
    ctx->Unmap(b.Get(), 0); ctx->Unmap(a.Get(), 0);
    Msg("R4FINAL diff %u %u %u %u %u %llu %u %u", scope.frame, d.Width, d.Height, unsigned(d.Format), scope.draws,
        static_cast<unsigned long long>(different), firstX, firstY);
    reset();
}
}
