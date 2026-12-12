#include "r4_freeze_bridge.h"
#include "../../../tools/renderer_research/frozen/capture.h"
#include <exception>
#include <limits>
#include <string>
#include <wrl/client.h>

void __cdecl Msg(const char*, ...);
namespace r4freeze {
namespace {
bool done = false, lightMode = false, pipMode = false, lensMode = false, capturingLight = false, capturingLens = false;
bool linkMode = false, capturingSource = false, sourceComplete = false, motionMode = false, capturePip = false;
unsigned sourceFrame = 0, linkSlot = 0;
Microsoft::WRL::ComPtr<IUnknown> sourceIdentity;
unsigned lensSelected = 0;
unsigned selected = 0, captureCount = 1, captured = 0;
Microsoft::WRL::ComPtr<ID3D11RenderTargetView> retainedTargets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT];
Microsoft::WRL::ComPtr<ID3D11DepthStencilView> retainedDepth;
frozen::Draw draw;
std::wstring path;
void releaseOutputs() {
    for (auto& target : retainedTargets) target.Reset();
    retainedDepth.Reset();
    sourceIdentity.Reset();
}
void error(const char* reason) { done = true; releaseOutputs(); Msg("R4FREEZE error %s", reason); }
std::wstring environment(const wchar_t* name) {
    DWORD size = GetEnvironmentVariableW(name, nullptr, 0);
    if (!size) return {};
    std::wstring result(size, L'\0');
    DWORD length = GetEnvironmentVariableW(name, &result[0], size);
    if (!length || length >= size) return {};
    result.resize(length); return result;
}
bool absolute(const std::wstring& p) {
    return (p.size() >= 3 && ((p[0] >= L'A' && p[0] <= L'Z') || (p[0] >= L'a' && p[0] <= L'z')) && p[1] == L':' && (p[2] == L'\\' || p[2] == L'/')) ||
        (p.size() >= 3 && p[0] == L'\\' && p[1] == L'\\' && p[2] != L'\\');
}
}
bool number(const std::wstring& value, unsigned& result) {
    if (value.empty()) return false;
    result = 0;
    for (wchar_t c : value) {
        if (c < L'0' || c > L'9' || result > ((std::numeric_limits<unsigned>::max)() - unsigned(c - L'0')) / 10) return false;
        result = result * 10 + unsigned(c - L'0');
    }
    return true;
}
bool sameOutputs(ID3D11DeviceContext* context) {
    ID3D11RenderTargetView* raw[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
    ID3D11DepthStencilView* depth = nullptr;
    context->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, raw, &depth);
    bool same = true;
    for (unsigned i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i) {
        if (!captured) retainedTargets[i].Attach(raw[i]);
        else { if (retainedTargets[i].Get() != raw[i]) same = false; if (raw[i]) raw[i]->Release(); }
    }
    if (!captured) retainedDepth.Attach(depth);
    else { if (retainedDepth.Get() != depth) same = false; if (depth) depth->Release(); }
    return same;
}
void configure(bool valid, bool light, bool pip, bool lens, bool link, bool motion) noexcept {
    motionMode = motion;
    lightMode = light; pipMode = pip; lensMode = lens; linkMode = link;
    try {
        if (done) return;
        if (!frozen::enabled()) { if (motion) error("motion requires -r4_freeze"); return; }
        if (!valid) { error("requires -r4_draw_capture -r4_stationary -r4_snapshot"); return; }
        if (motion && (light || pip || lens || link)) { error("conflicting motion mode"); return; }
        if (link && !lens) { error("link requires lens mode"); return; }
        if ((light && pip) || (lens && (light || pip))) { error("conflicting light, pip or lens modes"); return; }
        auto value = environment(L"OGSR_FREEZE_ORDINAL");
        if (!light && !value.empty() && !number(value, selected)) { error("invalid ordinal"); return; }
        SetLastError(ERROR_SUCCESS);
        DWORD countSize = GetEnvironmentVariableW(L"OGSR_FREEZE_COUNT", nullptr, 0);
        DWORD countError = GetLastError();
        if (countSize || countError != ERROR_ENVVAR_NOT_FOUND) {
            if (!number(environment(L"OGSR_FREEZE_COUNT"), captureCount) || captureCount < 1 || captureCount > 8) { error("invalid count"); return; }
        }
        if (motion && captureCount != 1) { error("motion requires count 1"); return; }
        if (lens && captureCount != 1) { error("lens requires count 1"); return; }
        if (light && captureCount != 1) { error("conflicting light and count"); return; }
        if (!light && selected > (std::numeric_limits<unsigned>::max)() - (captureCount - 1)) { error("ordinal range overflow"); return; }
        path = environment(L"OGSR_FREEZE_PATH");
        if (!absolute(path)) error("OGSR_FREEZE_PATH must be absolute");
    } catch (...) { error("unexpected exception during configuration"); }
}
void rejectLink() noexcept { if (linkMode && frozen::enabled() && !done) error("invalid or missed source draw"); }
bool beforeSource(ID3D11DeviceContext* context, unsigned frame, unsigned count, unsigned start, int base) noexcept {
    try {
        if (!linkMode || done || !frozen::enabled()) return false;
        if (sourceComplete || capturingSource) { error("duplicate source draw"); return false; }
        const std::wstring output = path + L".source";
        DWORD attributes = GetFileAttributesW(output.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES || (GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND)) {
            error("source output path already exists or cannot be checked"); return false;
        }
        ID3D11RenderTargetView* targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
        context->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, targets, nullptr);
        Microsoft::WRL::ComPtr<ID3D11Resource> resource;
        if (targets[0]) targets[0]->GetResource(&resource);
        bool single = targets[0] != nullptr;
        for (unsigned i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i) {
            if (i && targets[i]) single = false;
            if (targets[i]) targets[i]->Release();
        }
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        if (!single || !resource || FAILED(resource.As(&texture)) || FAILED(texture.As(&sourceIdentity))) { error("source requires one texture render target"); return false; }
        std::string reason;
        if (!frozen::capture(context, count, start, base, draw, reason)) { error(reason.c_str()); return false; }
        draw.frame = frame; draw.view = 0; draw.ordinal = (std::numeric_limits<unsigned>::max)() - 2;
        capturingSource = true; sourceFrame = frame;
        return true;
    } catch (const std::exception& e) { error(e.what()); }
      catch (...) { error("unexpected exception during source capture"); }
    return false;
}
void rejectLight() noexcept { if (lightMode && frozen::enabled() && !done) error("lighting draw missed or wrong issue"); }
bool before(ID3D11DeviceContext* context, unsigned frame, unsigned ordinal, bool eligible,
    unsigned count, unsigned start, int base, bool light, bool lens, bool pipView) noexcept {
    try {
        if (done || !frozen::enabled() || light != lightMode || lens != lensMode) return false;
        if (!light) {
            const unsigned expected = selected + (motionMode ? 0 : captured);
            if (motionMode && pipView != (captured % 2 == 0)) return false;
            if (ordinal < expected) return false;
            if (ordinal > expected) { error("ordinal gap"); return false; }
        }
        if (lens && linkMode) {
            if (!sourceComplete || !sourceIdentity || sourceFrame != frame) { error("source missing or wrong frame"); return false; }
            ID3D11ShaderResourceView* views[D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT]{};
            context->PSGetShaderResources(0, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT, views);
            unsigned matches = 0;
            for (unsigned i = 0; i < D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT; ++i) {
                if (!views[i]) continue;
                Microsoft::WRL::ComPtr<ID3D11Resource> resource;
                Microsoft::WRL::ComPtr<IUnknown> identity;
                views[i]->GetResource(&resource);
                if (resource && SUCCEEDED(resource.As(&identity)) && identity.Get() == sourceIdentity.Get()) { ++matches; linkSlot = i; }
                views[i]->Release();
            }
            if (matches != 1) { error("source PS SRV slot missing or ambiguous"); return false; }
        }
        if (!eligible) { error("selected draw is not eligible or stationary snapshot is disabled"); return false; }
        const std::wstring output = motionMode ? path + L"." + std::to_wstring(captured / 2) + (pipView ? L".pip" : L".main") : captured ? path + L"." + std::to_wstring(captured) : path;
        DWORD attributes = GetFileAttributesW(output.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES || (GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND)) {
            error("output path already exists or cannot be checked"); return false;
        }
        if (captureCount > 1 && !sameOutputs(context)) { error("output attachments changed"); return false; }
        std::string reason;
        if (!frozen::capture(context, count, start, base, draw, reason)) { error(reason.c_str()); return false; }
        if (lens && draw.gs.code.empty()) { error("lens draw has no GS bytecode"); return false; }
        draw.frame = frame; draw.view = (motionMode ? pipView : pipMode) ? 0 : 1;
        capturePip = pipView;
        draw.ordinal = lens ? (std::numeric_limits<unsigned>::max)() - 1 : ordinal;
        lensSelected = ordinal;
        capturingLight = light; capturingLens = lens;
        return true;
    } catch (const std::exception& e) { error(e.what()); }
      catch (...) { error("unexpected exception during capture"); }
    return false;
}
void after(ID3D11DeviceContext* context) noexcept {
    struct DrawReset { ~DrawReset() { draw = {}; } } reset;
    bool reserved = false;
    std::wstring output;
    try {
        output = capturingSource ? path + L".source" : motionMode ? path + L"." + std::to_wstring(captured / 2) + (capturePip ? L".pip" : L".main") : captured ? path + L"." + std::to_wstring(captured) : path;
        std::string reason;
        if (!frozen::after(context, draw, reason)) { error(reason.c_str()); return; }
        HANDLE file = CreateFileW(output.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) { error("cannot create new output file"); return; }
        CloseHandle(file); reserved = true;
        frozen::write(output.c_str(), draw);
        if (capturingSource) {
            Msg("R4FREEZE ok %u %u %u %d %u %u", draw.frame, draw.view, draw.ordinal, draw.base, draw.start, draw.count);
            capturingSource = false; sourceComplete = true; return;
        }
        if (capturingLight) Msg("R4LIGHT begin %u", draw.frame);
        if (capturingLens) Msg("R4LENSISSUE begin %u %u %zu", draw.frame, lensSelected, draw.gs.code.size());
        Msg("R4FREEZE ok %u %u %u %d %u %u", draw.frame, draw.view, draw.ordinal, draw.base, draw.start, draw.count);
        if (capturingLens) Msg("R4LENSISSUE end %u", draw.frame);
        if (capturingLens && linkMode) Msg("R4LINK ok %u %u", draw.frame, linkSlot);
        if (capturingLight) Msg("R4LIGHT end %u", draw.frame);
        if (++captured == (motionMode ? 4u : captureCount)) { done = true; releaseOutputs(); }
    } catch (const std::exception& e) { if (reserved) DeleteFileW(output.c_str()); error(e.what()); }
      catch (...) { if (reserved) DeleteFileW(output.c_str()); error("unexpected exception during write"); }
}
bool finish() noexcept {
    try {
        if (motionMode && !done && (captured == 2 || captured == 4)) return true;
        if (!done && frozen::enabled()) error(lightMode ? "lighting draw was not captured" : lensMode ? "selected lens GS draw was not captured" : "selected ordinal range was not captured");
        return motionMode ? captured == 4 : done;
    } catch (...) { error("unexpected exception during finalization"); return false; }
}
}
