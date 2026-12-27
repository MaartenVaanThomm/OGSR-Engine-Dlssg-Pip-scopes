#pragma once
// Opt-in raw attachment dump for N0 A/A comparisons (Claude Sonnet 5.5). Diagnostic only.
// Include after stdafx.h. D3D11 is used here only; the files and manifest carry no D3D types.
//
// Enable (all three of the first two are required, otherwise everything stays off):
//   -r4_attach_dump_frames <i,j,...>  ImmersionReplay::PlayFrameIndex() values, comma separated,
//                                     at most 16, decimal, non-negative. Flash frames (-1) never match.
//   -r4_attach_dump_dir <path>        Fresh directory. If it already exists, or cannot be created,
//                                     the dump is disabled and an error is logged. Nothing is overwritten.
//   -r4_attach_dump_max_mb <n>        Optional byte budget for all raw files, 1..16384 (default 2048).
// Off cost: one guarded static bool read per hook. No GPU work, no allocation.
//
// Each dump is a synchronous copy to a staging texture (GPU stall, perturbs timing) of mip 0, slice 0
// of the whole resource. Output files are <dir>/f<play>_<view>_<seq>_<stage>_<role>.raw: raw bytes,
// row-major, no row padding, pixel (0,0) first. manifest.jsonl has one JSON object per line: a
// header record (kind "run"), then one record per dump (kind "dump", or "error" with a reason).
// Dump record fields: play_frame, device_frame, view (main|pip), seq (per view and frame), stage,
// role, width, height, format (label below), bytes_per_pixel, components, component_bits, numeric,
// byte_size, file, fnv1a64 (of the raw bytes), taa (aa_mode, jitter_valid, jitter_px[2],
// jitter_ndc[2], jitter_phase), history_reset_pending, render_size[2], display_size[2].
// Format labels: r16g16b16a16_float, r16g16_float, r8g8b8a8_unorm, r8g8b8a8_unorm_srgb,
// r10g10b10a2_unorm, r11g11b10_float, r32_float, r16_float, r8_unorm, r32g32b32a32_float, and for
// depth d24_unorm_s8_uint (each texel is one little-endian uint32: depth in bits 0..23, stencil in
// 24..31) and d32_float_s8x24_uint (8 bytes: float depth, then a uint32 whose low byte is stencil).
// Typeless resource formats are labelled by their depth/stencil or colour interpretation above.
// Limits: single-sample Texture2D only; array resources dump slice 0 only (logged in "array_slice0").
// Only the immediate context is supported. Internal DLSS/FSR history is not exposed by those
// libraries and cannot be dumped; only the TAA history (rt_Generic_0_prev) is.
// Dumps cover whole resources, including pixels this pass did not write (a PiP scope pass writes
// only its scissor rect; the rest of the shared targets holds earlier content).
//
// Stage / role names (stable). View main unless noted; sizes are the real resource sizes:
//   gbuffer       position (rt_Position), color (rt_Color), depth (rt_Base_Depth), velocity (rt_Velocity)
//                 Taken at the start of phase_combine, i.e. after the geometry pass. Not lighting output.
//   pre_tonemap   scene_color (rt_Generic_0 as combine_tonemap reads it), exposure (rt_LUM_pool[1], the 1x1
//                 "$user$tonemap" this frame's phase_luminance wrote and combine_tonemap reads)
//   pre_aa        scene_color (rt_Generic_0, lit/tonemapped, render size), taa_history_in (rt_Generic_0_prev),
//                 velocity, depth
//   post_aa       aa_output (rt_Generic_combine if DLSS/FSR produced it, else rt_Generic_0), taa_history_out
//                 (rt_Generic_0_prev; TAA only, equals aa_output) or error upscaler_history_not_exposed
//   post_aa_display display_color (rt_Postprocess_0 after BeginPostprocess and CAS, display size, fp16)
//   post_combine2 display_color (rt_Postprocess_0 after the combine_2 copy, display size, fp16)
//   post_pp       base_color: the swap-chain-sized base render target (get_base_rt) right after phase_pp,
//                 before flares, HUD and UI. Not rt_Postprocess_0. Invalid with -r4_final, which redirects
//                 phase_pp output to a mirror target.
//   pre_present   base_color: the same target in CRender::End just before Present, after HUD, UI and
//                 ImGui. Not captured when the DLSS-G bridge is active (error dlssg_bridge_base_rt).
//   pip_out (view pip) scope_color (rt_Generic_combine_scope, the lens input)
// PiP view: it returns from phase_combine before pre_aa/post_aa, so it has no TAA, no history and no
// jitter. Its records carry taa.aa_mode "none", jitter_valid false and history_reset_pending -1.
// PiP gbuffer velocity is an error record "velocity_unbound_pip" only when r_3dss_pip_opt_mrt_trim is 1
// (default; the slot is unbound and uncleared); with 0 it is bound, written and dumped as a normal
// velocity record, though nothing consumes it. The main view's gbuffer records report the main pass's
// own TAA/jitter/size state, taken at the start of its phase_combine (history_reset_pending is the
// pending flag at that point; it is consumed later by TAA, so post-AA records still report it).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <cstdlib>
#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>
#include <shellapi.h>
#include "../../xrGame/ImmersionReplay.h"
#include "../../xr_3da/igame_persistent.h"
#include "../../xr_3da/environment.h"
#include "../../xr_3da/thunderbolt.h"
#include "../xrRender/xrRender_console.h"

namespace r4dump {
struct Format { const char* label; unsigned bpp; unsigned components; const char* bits; const char* numeric; };

struct State {
    bool on = false;
    std::vector<int> frames;
    std::filesystem::path dir;
    FILE* manifest = nullptr;
    unsigned long long budget = 0, used = 0;
    int curPlay = -2;
    int envPlay = -2;
    unsigned flareFrame = 0, flares = 0;
    unsigned seq[2] = {0, 0};
    // Per-view snapshot taken at the start of that view's phase_combine; used by every record of the
    // view so jitter/size state cannot drift (the PiP view overwrites the jitter globals).
    struct ViewState { bool set = false; int resetPending = -1; unsigned rw = 0, rh = 0, dw = 0, dh = 0;
        unsigned aaMode = 0; bool jitterValid = false; float jpx[2] = {}, jndc[2] = {}, phase = 0.f;
        float vp[16] = {}; };
    ViewState view[2];
};
inline State& state() { static State s; return s; }

inline const char* aaLabel(unsigned mode) {
    switch (mode) { case NO_AA: return "none"; case DLSS: return "dlss"; case FSR3: return "fsr3"; case TAA: return "taa"; case SMAA: return "smaa"; default: return "unknown"; }
}
inline bool lookup(DXGI_FORMAT f, Format& out) {
    switch (f) {
    case DXGI_FORMAT_R16G16B16A16_FLOAT: out = {"r16g16b16a16_float", 8, 4, "16,16,16,16", "float"}; return true;
    case DXGI_FORMAT_R16G16_FLOAT: out = {"r16g16_float", 4, 2, "16,16", "float"}; return true;
    case DXGI_FORMAT_R8G8B8A8_UNORM: out = {"r8g8b8a8_unorm", 4, 4, "8,8,8,8", "unorm"}; return true;
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: out = {"r8g8b8a8_unorm_srgb", 4, 4, "8,8,8,8", "unorm_srgb"}; return true;
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: out = {"r8g8b8a8_unorm", 4, 4, "8,8,8,8", "unorm"}; return true;
    case DXGI_FORMAT_R10G10B10A2_UNORM: out = {"r10g10b10a2_unorm", 4, 4, "10,10,10,2", "unorm"}; return true;
    case DXGI_FORMAT_R11G11B10_FLOAT: out = {"r11g11b10_float", 4, 3, "11,11,10", "float"}; return true;
    case DXGI_FORMAT_R32G32B32A32_FLOAT: out = {"r32g32b32a32_float", 16, 4, "32,32,32,32", "float"}; return true;
    case DXGI_FORMAT_R32_FLOAT: out = {"r32_float", 4, 1, "32", "float"}; return true;
    case DXGI_FORMAT_R16_FLOAT: out = {"r16_float", 2, 1, "16", "float"}; return true;
    case DXGI_FORMAT_R8_UNORM: out = {"r8_unorm", 1, 1, "8", "unorm"}; return true;
    case DXGI_FORMAT_R24G8_TYPELESS:
    case DXGI_FORMAT_D24_UNORM_S8_UINT: out = {"d24_unorm_s8_uint", 4, 2, "24,8", "unorm_uint"}; return true;
    case DXGI_FORMAT_R32G8X24_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: out = {"d32_float_s8x24_uint", 8, 2, "32,8", "float_uint"}; return true;
    case DXGI_FORMAT_R32_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT: out = {"r32_float", 4, 1, "32", "float"}; return true;
    default: return false;
    }
}
inline void jsonEscape(const char* s, std::string& o) {
    for (; *s; ++s) { if (*s == '"' || *s == '\\') o += '\\'; o += *s; }
}
inline void manifestWrite(const std::string& line) {
    State& s = state();
    if (!s.manifest) return;
    std::fwrite(line.data(), 1, line.size(), s.manifest);
    std::fputc('\n', s.manifest);
    std::fflush(s.manifest);
}
inline bool argValue(const wchar_t* name, std::wstring& out) {
    int argc = 0; auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool found = false;
    if (argv) {
        for (int i = 1; i + 1 < argc; ++i) if (!std::wcscmp(argv[i], name)) { out = argv[i + 1]; found = true; break; }
        LocalFree(argv);
    }
    return found;
}
inline void errorRecord(const char* stage, const char* role, bool pip, const char* reason, const char* detail = "") {
    State& s = state();
    Msg("R4DUMP error %d %s %s %s %s %s", s.curPlay, pip ? "pip" : "main", stage, role, reason, detail);
    char b[512];
    std::snprintf(b, sizeof(b), "{\"kind\":\"error\",\"play_frame\":%d,\"view\":\"%s\",\"stage\":\"%s\",\"role\":\"%s\",\"reason\":\"%s\",\"detail\":\"%s\"}",
        s.curPlay, pip ? "pip" : "main", stage, role, reason, detail);
    manifestWrite(b);
}
inline bool init() {
    State& s = state();
    std::wstring framesArg, dirArg, mbArg;
    const bool hasFrames = argValue(L"-r4_attach_dump_frames", framesArg);
    const bool hasDir = argValue(L"-r4_attach_dump_dir", dirArg);
    if (!hasFrames && !hasDir) return false;
    if (!hasFrames || !hasDir) { Msg("R4DUMP error init both -r4_attach_dump_frames and -r4_attach_dump_dir are required; dump disabled"); return false; }
    // Frame list: strict decimal, comma separated.
    {
        size_t i = 0;
        while (i <= framesArg.size()) {
            size_t j = framesArg.find(L',', i);
            if (j == std::wstring::npos) j = framesArg.size();
            const std::wstring tok = framesArg.substr(i, j - i);
            wchar_t* end = nullptr;
            const long v = tok.empty() ? -1 : std::wcstol(tok.c_str(), &end, 10);
            if (tok.empty() || *end || v < 0 || v > 100000000 || s.frames.size() >= 16) {
                Msg("R4DUMP error init bad frame list (decimal indices, at most 16); dump disabled"); s.frames.clear(); return false;
            }
            s.frames.push_back(static_cast<int>(v));
            i = j + 1;
        }
    }
    unsigned long long mb = 2048;
    if (argValue(L"-r4_attach_dump_max_mb", mbArg)) {
        wchar_t* end = nullptr; const long v = std::wcstol(mbArg.c_str(), &end, 10);
        if (mbArg.empty() || *end || v < 1 || v > 16384) { Msg("R4DUMP error init bad -r4_attach_dump_max_mb (1..16384); dump disabled"); return false; }
        mb = static_cast<unsigned long long>(v);
    }
    std::error_code ec;
    s.dir = std::filesystem::path(dirArg);
    if (std::filesystem::exists(s.dir, ec)) { Msg("R4DUMP error init dump directory already exists; refusing to reuse it; dump disabled"); return false; }
    std::filesystem::create_directories(s.dir, ec);
    if (ec) { Msg("R4DUMP error init cannot create dump directory (%d); dump disabled", ec.value()); return false; }
    s.manifest = _wfopen((s.dir / L"manifest.jsonl").c_str(), L"wbx");
    if (!s.manifest) { Msg("R4DUMP error init cannot create manifest; dump disabled"); return false; }
    std::error_code sp;
    const auto info = std::filesystem::space(s.dir, sp);
    s.budget = mb << 20;
    if (!sp && info.available < s.budget) { Msg("R4DUMP error init free disk space below byte budget; dump disabled"); std::fclose(s.manifest); s.manifest = nullptr; return false; }
    s.on = true;
    std::string h = "{\"kind\":\"run\",\"schema\":1,\"tool\":\"r4_attachment_dump\",\"byte_budget\":" + std::to_string(s.budget) + ",\"frames\":[";
    for (size_t i = 0; i < s.frames.size(); ++i) { if (i) h += ','; h += std::to_string(s.frames[i]); }
    h += "]}";
    manifestWrite(h);
    Msg("R4DUMP enabled frames=%u budget_mb=%llu", unsigned(s.frames.size()), mb);
    return true;
}
// True when this call is on a selected replay frame. One guarded static read when disabled.
inline bool enabled() {
    static const bool on = init();
    return on;
}
inline bool selected() {
    if (!enabled()) return false;
    State& s = state();
    const int play = ImmersionReplay::PlayFrameIndex();
    if (play < 0 || std::find(s.frames.begin(), s.frames.end(), play) == s.frames.end()) return false;
    if (play != s.curPlay) {
        s.curPlay = play; s.seq[0] = s.seq[1] = 0; s.view[0] = s.view[1] = State::ViewState{};
        // The sources of the Vulkan collector's Wind section, in the same order (level_shadow_bridge.h).
        if (g_pGamePersistent && g_pGamePersistent->Environment().CurrentEnv) {
            CEnvironment& e = g_pGamePersistent->Environment();
            const Fvector4& t = ps_ssfx_wind_trees;
            Msg("R4DUMP wind play=%d v=%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g", play, e.CurrentEnv->wind_direction,
                e.CurrentEnv->wind_velocity, e.wind_anim.x, e.wind_anim.y, e.wind_anim.z, t.x, t.y, t.z, t.w);
        }
    }
    return true;
}
// The grading settings combine_tonemap reads on a selected frame (V4 scorer; Claude Sonnet 5.6).
inline void logTonemap() {
    Msg("R4DUMP tonemap play=%d aces=%d exposure=%.9g saturation=%.9g cg=%.9g,%.9g,%.9g", state().curPlay,
        ps_r2_ls_flags.test(R2FLAGEXT_USE_ACES) ? 1 : 0, ps_r2_img_exposure, ps_r2_img_saturation, ps_r2_img_cg.x,
        ps_r2_img_cg.y, ps_r2_img_cg.z);
}
// A lamp flare sprite was drawn in this device frame.
inline void lampFlare() {
    State& s = state();
    if (s.flareFrame != unsigned(Device.dwFrame)) { s.flareFrame = unsigned(Device.dwFrame); s.flares = 0; }
    ++s.flares;
}
// Once per selected play frame, at the main view's phase_combine: what the V5 display step would need.
inline void logDisplayInputs(const Fvector4& dof) {
    State& s = state();
    if (s.envPlay == s.curPlay || !g_pGamePersistent || !g_pGamePersistent->Environment().CurrentEnv) return;
    s.envPlay = s.curPlay;
    CEnvironment& e = g_pGamePersistent->Environment();
    Msg("R4DUMP display play=%d rain=%.9g wetness=%.9g dof=%.9g,%.9g,%.9g,%.9g lamp_flares=%u thunderbolt=%d", s.curPlay,
        e.CurrentEnv->rain_density, e.wetness_factor, dof.x, dof.y, dof.z, dof.w,
        s.flareFrame == unsigned(Device.dwFrame) ? s.flares : 0u, e.eff_Thunderbolt && e.eff_Thunderbolt->Active() ? 1 : 0);
}
// Call at the start of a view's phase_combine (before its first dump) with the pending history-reset
// flag (main only; pass -1 for PiP) and the target sizes. Snapshots the TAA/jitter globals for that view.
inline void noteView(bool pip, int resetPending, unsigned rw, unsigned rh, unsigned dw, unsigned dh) {
    State::ViewState& v = state().view[pip ? 1 : 0];
    v.set = true; v.resetPending = resetPending; v.rw = rw; v.rh = rh; v.dw = dw; v.dh = dh;
    v.aaMode = pip ? NO_AA : unsigned(ps_r_pp_aa_mode); // PiP never runs an AA pass
    std::memcpy(v.vp, &Device.mFullTransform, sizeof(v.vp)); // read-only record
    v.jitterValid = ps_r_taa_jitter.z >= 0.f;
    v.jpx[0] = ps_r_taa_jitter_full.x; v.jpx[1] = ps_r_taa_jitter_full.y;
    v.jndc[0] = ps_r_taa_jitter.x; v.jndc[1] = ps_r_taa_jitter.y; v.phase = ps_r_taa_jitter.z;
}
// Fill in sizes only if nothing noted them this frame (the frame-end dump of a main view whose
// phase_combine did not run). Uses live globals for the rest.
inline void noteMainIfUnset(unsigned rw, unsigned rh, unsigned dw, unsigned dh) {
    if (!state().view[0].set) noteView(false, -1, rw, rh, dw, dh);
}
// Kept for the pre_aa call site: refreshes only the pending flag and sizes.
inline void noteTemporal(bool resetPending, unsigned rw, unsigned rh, unsigned dw, unsigned dh) {
    State::ViewState& v = state().view[0];
    v.resetPending = resetPending ? 1 : 0; v.rw = rw; v.rh = rh; v.dw = dw; v.dh = dh;
}
// viewFmt: format of the view the pass wrote through; used only when the resource is typeless.
inline void dump(u32 contextId, const char* stage, const char* role, ID3D11Resource* res, bool pip, DXGI_FORMAT viewFmt = DXGI_FORMAT_UNKNOWN) {
    State& s = state();
    if (contextId != CHW::IMM_CTX_ID) { errorRecord(stage, role, pip, "deferred_context"); return; }
    if (!res) { errorRecord(stage, role, pip, "null_resource"); return; }
    ID3D11Texture2D* src = nullptr;
    if (FAILED(res->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&src))) || !src) { errorRecord(stage, role, pip, "resource_type"); return; }
    D3D11_TEXTURE2D_DESC d{}; src->GetDesc(&d);
    Format f{};
    const char* err = nullptr;
    DXGI_FORMAT eff = d.Format;
    if (viewFmt != DXGI_FORMAT_UNKNOWN && (d.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS || d.Format == DXGI_FORMAT_R16G16B16A16_TYPELESS || d.Format == DXGI_FORMAT_R10G10B10A2_TYPELESS)) eff = viewFmt;
    if (!lookup(eff, f)) err = "unsupported_format";
    else if (d.SampleDesc.Count != 1) err = "msaa";
    if (err) { char det[48]; std::snprintf(det, sizeof(det), "dxgi=%u", unsigned(d.Format)); errorRecord(stage, role, pip, err, det); src->Release(); return; }
    const unsigned long long bytes = static_cast<unsigned long long>(d.Width) * d.Height * f.bpp;
    if (s.used + bytes > s.budget) { errorRecord(stage, role, pip, "byte_budget_exceeded"); src->Release(); return; }
    ID3D11Device* dev = nullptr; src->GetDevice(&dev);
    D3D11_TEXTURE2D_DESC sd{};
    sd.Width = d.Width; sd.Height = d.Height; sd.MipLevels = sd.ArraySize = 1; sd.Format = d.Format; sd.SampleDesc.Count = 1;
    sd.Usage = D3D11_USAGE_STAGING; sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Texture2D* copy = nullptr;
    HRESULT hr = dev->CreateTexture2D(&sd, nullptr, &copy);
    dev->Release();
    if (FAILED(hr)) { char det[24]; std::snprintf(det, sizeof(det), "hr=%08x", unsigned(hr)); errorRecord(stage, role, pip, "create_staging", det); src->Release(); return; }
    auto ctx = HW.get_context(CHW::IMM_CTX_ID);
    ctx->CopySubresourceRegion(copy, 0, 0, 0, 0, src, 0, nullptr);
    D3D11_MAPPED_SUBRESOURCE m{};
    hr = ctx->Map(copy, 0, D3D11_MAP_READ, 0, &m);
    if (FAILED(hr)) { char det[24]; std::snprintf(det, sizeof(det), "hr=%08x", unsigned(hr)); errorRecord(stage, role, pip, "map", det); copy->Release(); src->Release(); return; }
    std::vector<unsigned char> tight(static_cast<size_t>(bytes));
    const size_t rowBytes = static_cast<size_t>(d.Width) * f.bpp;
    uint64_t hash = UINT64_C(14695981039346656037);
    for (unsigned y = 0; y < d.Height; ++y) {
        const unsigned char* row = static_cast<const unsigned char*>(m.pData) + size_t(y) * m.RowPitch;
        std::memcpy(tight.data() + size_t(y) * rowBytes, row, rowBytes);
    }
    ctx->Unmap(copy, 0);
    copy->Release();
    for (unsigned char c : tight) { hash ^= c; hash *= UINT64_C(1099511628211); }
    const unsigned view = pip ? 1u : 0u;
    const State::ViewState& vs = s.view[view];
    const bool jv = vs.set ? vs.jitterValid : ps_r_taa_jitter.z >= 0.f;
    char name[160];
    std::snprintf(name, sizeof(name), "f%d_%s_%02u_%s_%s.raw", s.curPlay, pip ? "pip" : "main", s.seq[view], stage, role);
    const std::filesystem::path file = s.dir / name;
    HANDLE h = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    bool ok = h != INVALID_HANDLE_VALUE;
    if (ok) {
        size_t off = 0;
        while (ok && off < tight.size()) {
            DWORD n = 0; const DWORD chunk = static_cast<DWORD>((std::min<size_t>)(tight.size() - off, 1u << 26));
            ok = WriteFile(h, tight.data() + off, chunk, &n, nullptr) && n == chunk; off += n;
        }
        CloseHandle(h);
    }
    src->Release();
    if (!ok) { char det[24]; std::snprintf(det, sizeof(det), "gle=%lu", GetLastError()); errorRecord(stage, role, pip, "write_file", det); return; }
    s.used += bytes;
    const float* cam = vs.set ? vs.vp : &Device.mFullTransform.m[0][0];
    char vp[320];
    std::snprintf(vp, sizeof(vp), "[%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g]",
        cam[0], cam[1], cam[2], cam[3], cam[4], cam[5], cam[6], cam[7], cam[8], cam[9], cam[10], cam[11], cam[12], cam[13], cam[14], cam[15]);
    char b[1400];
    std::snprintf(b, sizeof(b),
        "{\"kind\":\"dump\",\"play_frame\":%d,\"device_frame\":%u,\"view\":\"%s\",\"seq\":%u,\"stage\":\"%s\",\"role\":\"%s\",\"width\":%u,\"height\":%u,"
        "\"format\":\"%s\",\"bytes_per_pixel\":%u,\"components\":%u,\"component_bits\":\"%s\",\"numeric\":\"%s\",\"array_slice0\":%s,\"byte_size\":%llu,"
        "\"file\":\"%s\",\"fnv1a64\":\"%016llx\",\"taa\":{\"aa_mode\":\"%s\",\"jitter_valid\":%s,\"jitter_px\":[%.9g,%.9g],\"jitter_ndc\":[%.9g,%.9g],\"jitter_phase\":%.9g},"
        "\"history_reset_pending\":%d,\"render_size\":[%u,%u],\"display_size\":[%u,%u],\"view_projection\":%s}",
        s.curPlay, unsigned(Device.dwFrame), pip ? "pip" : "main", s.seq[view]++, stage, role, d.Width, d.Height,
        f.label, f.bpp, f.components, f.bits, f.numeric, d.ArraySize > 1 ? "true" : "false", bytes, name, static_cast<unsigned long long>(hash),
        aaLabel(vs.set ? vs.aaMode : (pip ? unsigned(NO_AA) : unsigned(ps_r_pp_aa_mode))), jv ? "true" : "false",
        vs.set ? vs.jpx[0] : ps_r_taa_jitter_full.x, vs.set ? vs.jpx[1] : ps_r_taa_jitter_full.y,
        vs.set ? vs.jndc[0] : ps_r_taa_jitter.x, vs.set ? vs.jndc[1] : ps_r_taa_jitter.y, vs.set ? vs.phase : ps_r_taa_jitter.z,
        vs.resetPending, vs.rw, vs.rh, vs.dw, vs.dh, vp);
    manifestWrite(b);
    Msg("R4DUMP dump %d %s %s %s %ux%u %s %llu bytes", s.curPlay, pip ? "pip" : "main", stage, role, d.Width, d.Height, f.label, bytes);
}
// Dump the resource behind a render target view. GetResource adds a reference that is released here;
// the view's own format is honoured for typeless resources. Used for the swap-chain base target.
inline void rtv(u32 contextId, const char* stage, const char* role, ID3D11RenderTargetView* view, bool pip) {
    if (!view) { errorRecord(stage, role, pip, "null_target"); return; }
    ID3D11Resource* res = nullptr; view->GetResource(&res);
    D3D11_RENDER_TARGET_VIEW_DESC vd{}; view->GetDesc(&vd);
    dump(contextId, stage, role, res, pip, vd.Format);
    if (res) res->Release();
}
// Same, but records an error instead of reading a bridge-owned shared back buffer.
inline void baseRt(u32 contextId, const char* stage, const char* role, ID3D11RenderTargetView* view, bool bridgeActive) {
    if (bridgeActive) { errorRecord(stage, role, false, "dlssg_bridge_base_rt"); return; }
    rtv(contextId, stage, role, view, false);
}
template <class RT>
inline void rt(u32 contextId, const char* stage, const char* role, const RT& target, bool pip) {
    if (!target) { errorRecord(stage, role, pip, "null_target"); return; }
    dump(contextId, stage, role, target->pSurface, pip);
}
}
