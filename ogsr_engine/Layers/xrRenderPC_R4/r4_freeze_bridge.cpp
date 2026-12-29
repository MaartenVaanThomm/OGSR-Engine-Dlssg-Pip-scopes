#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "r4_freeze_bridge.h"
#include "../../Include/r5_diag_gate.h"
#include "../../../tools/renderer_research/frozen/capture.h"
#include <cstring>
#include <exception>
#include <limits>
#include <string>
#include <wrl/client.h>

void __cdecl Msg(const char*, ...);
#include "../../../tools/renderer_research/frozen/colour.h"
#include "r4_freeze_probe.h"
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
Microsoft::WRL::ComPtr<ID3D11Texture2D> duplicate;
std::wstring path;

// A separate discovery launch locates observable contiguous ranges. Only
// the later archive and per-draw readbacks can qualify their actual pixels.
struct SurveyDraw {
    unsigned frame, ordinal;
    Microsoft::WRL::ComPtr<ID3D11Query> query;
    UINT64 samples = 0;
};
bool survey = false;
std::vector<SurveyDraw> observations;
Microsoft::WRL::ComPtr<ID3D11DeviceContext> surveyContext;

void releaseOutputs() {
    for (auto& target : retainedTargets) target.Reset();
    retainedDepth.Reset();
    sourceIdentity.Reset();
}
void error(const char* reason) { done = true; releaseOutputs(); Msg("R4FREEZE error %s", reason); }
std::wstring environment(const wchar_t* name) {
    DWORD size = r5_diag_gate::envW(name, nullptr, 0);
    if (!size) return {};
    std::wstring result(size, L'\0');
    DWORD length = r5_diag_gate::envW(name, &result[0], size);
    if (!length || length >= size) return {};
    result.resize(length); return result;
}
bool absolute(const std::wstring& p) {
    return (p.size() >= 3 && ((p[0] >= L'A' && p[0] <= L'Z') || (p[0] >= L'a' && p[0] <= L'z')) && p[1] == L':' && (p[2] == L'\\' || p[2] == L'/')) ||
        (p.size() >= 3 && p[0] == L'\\' && p[1] == L'\\' && p[2] != L'\\');
}

void duplicateError(const char* reason) { duplicate.Reset(); Msg("R4DUP error %s", reason); }
void duplicateDraw(ID3D11DeviceContext* context, bool skip) {
    using Microsoft::WRL::ComPtr;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11DepthStencilView> depth;
    context->OMGetRenderTargets(1, &target, &depth);
    if (draw.targets.size() != 1 || !target || depth || !draw.depthBefore.data.empty()) { duplicateError("requires one RTV and no DSV"); return; }
    ID3D11UnorderedAccessView* uavs[D3D11_PS_CS_UAV_REGISTER_COUNT]{};
    context->OMGetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 0, _countof(uavs), uavs);
    bool hasUav = false;
    for (auto* uav : uavs) { if (uav) { hasUav = true; uav->Release(); } }
    if (hasUav) { duplicateError("UAV unsupported"); return; }
    ComPtr<ID3D11Resource> resource; target->GetResource(&resource);
    ComPtr<ID3D11Texture2D> source;
    if (!resource || FAILED(resource.As(&source))) { duplicateError("target is not a texture"); return; }
    D3D11_TEXTURE2D_DESC desc{}; source->GetDesc(&desc);
    D3D11_RENDER_TARGET_VIEW_DESC view{}; target->GetDesc(&view);
    if (!desc.Width || !desc.Height || desc.MipLevels != 1 || desc.ArraySize != 1 ||
        desc.SampleDesc.Count != 1 || desc.SampleDesc.Quality != 0 ||
        desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT || view.Format != DXGI_FORMAT_R16G16B16A16_FLOAT ||
        view.ViewDimension != D3D11_RTV_DIMENSION_TEXTURE2D || view.Texture2D.MipSlice != 0) {
        duplicateError("unsupported target"); return;
    }
    ComPtr<ID3D11Device> device; context->GetDevice(&device);
    desc.Usage = D3D11_USAGE_DEFAULT; desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    desc.CPUAccessFlags = 0; desc.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> clone;
    ComPtr<ID3D11RenderTargetView> cloneView;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, &clone)) ||
        FAILED(device->CreateRenderTargetView(clone.Get(), &view, &cloneView))) { duplicateError("clone creation failed"); return; }
    context->CopyResource(clone.Get(), source.Get());
    if (!skip) {
        ID3D11RenderTargetView* raw = cloneView.Get();
        context->OMSetRenderTargets(1, &raw, nullptr);
        struct Restore { ID3D11DeviceContext* context; ID3D11RenderTargetView* target;
            ~Restore() { context->OMSetRenderTargets(1, &target, nullptr); } } restore{context, target.Get()};
        context->DrawIndexed(draw.count, draw.start, draw.base);
    }
    duplicate = clone;
}
void compareDuplicate(ID3D11DeviceContext* context, ID3D11Texture2D* image, const char* variant = nullptr) {
    using Microsoft::WRL::ComPtr;
    if (!image) return;
    const auto& before = draw.targets[0].before.data;
    const auto& after = draw.targets[0].after.data;
    D3D11_TEXTURE2D_DESC desc{}; image->GetDesc(&desc);
    const size_t row = size_t(desc.Width) * 8, size = row * desc.Height;
    if (before.size() != 1 || after.size() != 1 || before[0].size() != size || after[0].size() != size) { if (variant) throw std::runtime_error("capture size mismatch"); duplicateError("capture size mismatch"); return; }
    desc.Usage = D3D11_USAGE_STAGING; desc.BindFlags = 0; desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ; desc.MiscFlags = 0;
    ComPtr<ID3D11Device> device; context->GetDevice(&device);
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, &staging))) { if (variant) throw std::runtime_error("staging creation failed"); duplicateError("staging creation failed"); return; }
    context->CopyResource(staging.Get(), image);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) { if (variant) throw std::runtime_error("readback failed"); duplicateError("readback failed"); return; }
    if (mapped.RowPitch < row) { context->Unmap(staging.Get(), 0); if (variant) throw std::runtime_error("invalid row pitch"); duplicateError("invalid row pitch"); return; }
    struct Unmap {
        ID3D11DeviceContext* context;
        ID3D11Resource* resource;
        ~Unmap() { context->Unmap(resource, 0); }
    } unmap{context, staging.Get()};
    frozen::ColourDump dump(variant && environment(L"OGSR_LENS_DUP") == L"age");
    size_t changed = 0, different = 0, bytes = 0;
    for (size_t y = 0; y < desc.Height; ++y) {
        const auto* actual = static_cast<const unsigned char*>(mapped.pData) + y * mapped.RowPitch;
        const auto* initial = before[0].data() + y * row;
        const auto* original = after[0].data() + y * row;
        for (size_t x = 0; x < row; x += 8) {
            dump.add(actual + x, original + x);
            changed += std::memcmp(actual + x, initial + x, 8) != 0;
            different += std::memcmp(actual + x, original + x, 8) != 0;
            for (size_t b = 0; b < 8; ++b) bytes += actual[x + b] != original[x + b];
        }
    }
    dump.finish();
    if (variant) Msg("R4PROBE %s %u %zu %zu %zu", variant, draw.frame, changed, different, bytes);
    else { Msg("R4DUP ok %u %zu %zu %zu", draw.frame, changed, different, bytes); duplicate.Reset(); }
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
        DWORD countSize = r5_diag_gate::envW(L"OGSR_FREEZE_COUNT", nullptr, 0);
        DWORD countError = GetLastError();
        if (countSize || countError != ERROR_ENVVAR_NOT_FOUND) {
            if (!number(environment(L"OGSR_FREEZE_COUNT"), captureCount) || captureCount < 1 || captureCount > 8) { error("invalid count"); return; }
        }
        if (motion && captureCount != 1) { error("motion requires count 1"); return; }
        if (lens && captureCount != 1) { error("lens requires count 1"); return; }
        if (light && captureCount != 1) { error("conflicting light and count"); return; }
        if (!light && selected > (std::numeric_limits<unsigned>::max)() - (captureCount - 1)) { error("ordinal range overflow"); return; }
        survey = environment(L"OGSR_FREEZE_SURVEY") == L"1";
        if (survey) {
            if (motion || light || lens || link || selected || captureCount != 1)
                error("survey requires static ordinal zero and count one");
            return;
        }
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
        if (survey) {
            if (!eligible) return false;
            if (observations.size() >= 4096 || (surveyContext && surveyContext.Get() != context)) {
                error("invalid survey context or capacity"); return false;
            }
            surveyContext = context;
            Microsoft::WRL::ComPtr<ID3D11Device> device;
            context->GetDevice(&device);
            D3D11_QUERY_DESC desc{D3D11_QUERY_OCCLUSION, 0};
            SurveyDraw sample{frame, ordinal, {}};
            if (FAILED(device->CreateQuery(&desc, &sample.query))) { error("survey query creation"); return false; }
            observations.push_back(std::move(sample));
            context->Begin(observations.back().query.Get());
            return true;
        }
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
        if (!frozen::capture(context, count, start, base, draw, reason)) {
            if (lens && linkMode) { const auto mode = environment(L"OGSR_LENS_DUP"); if (mode == L"probe" || mode == L"split" || mode == L"age") probe::reset(reason.c_str()); else if (!mode.empty()) duplicateError(reason.c_str()); }
            error(reason.c_str()); return false;
        }
        if (lens && draw.gs.code.empty()) { if (linkMode && (environment(L"OGSR_LENS_DUP") == L"probe" || environment(L"OGSR_LENS_DUP") == L"split" || environment(L"OGSR_LENS_DUP") == L"age")) probe::reset("lens draw has no GS bytecode"); error("lens draw has no GS bytecode"); return false; }
        draw.frame = frame; draw.view = (motionMode ? pipView : pipMode) ? 0 : 1;
        capturePip = pipView;
        draw.ordinal = lens ? (std::numeric_limits<unsigned>::max)() - 1 : ordinal;
        lensSelected = ordinal;
        capturingLight = light; capturingLens = lens;
        if (lens && linkMode) {
            const auto mode = environment(L"OGSR_LENS_DUP");
            if (mode == L"1" || mode == L"skip") {
                try { duplicateDraw(context, mode == L"skip"); }
                catch (...) { duplicateError("unexpected exception during duplicate draw"); }
            } else if (mode == L"probe" || mode == L"split" || mode == L"age") {
                try { probe::run(context, draw, mode != L"probe", mode == L"age"); }
                catch (const std::exception& e) { probe::reset(e.what()); }
                catch (...) { probe::reset("unexpected exception during probe"); }
            } else if (!mode.empty()) duplicateError("invalid OGSR_LENS_DUP");
        }
        return true;
    } catch (const std::exception& e) { error(e.what()); }
      catch (...) { error("unexpected exception during capture"); }
    return false;
}
void after(ID3D11DeviceContext* context) noexcept {
    if (survey) { context->End(observations.back().query.Get()); return; }
    struct DrawReset { ~DrawReset() { draw = {}; } } reset;
    bool reserved = false;
    std::wstring output;
    try {
        output = capturingSource ? path + L".source" : motionMode ? path + L"." + std::to_wstring(captured / 2) + (capturePip ? L".pip" : L".main") : captured ? path + L"." + std::to_wstring(captured) : path;
        std::string reason;
        if (!frozen::after(context, draw, reason)) { if (duplicate) duplicateError("capture after failed"); if (!probe::results.empty()) probe::reset("capture after failed"); error(reason.c_str()); return; }
        if (duplicate) { try { compareDuplicate(context, duplicate.Get()); } catch (...) { duplicateError("unexpected exception during comparison"); } }
        if (!probe::results.empty()) {
            try { for (const auto& result : probe::results) compareDuplicate(context, result.texture.Get(), result.name); probe::results.clear(); }
            catch (const std::exception& e) { probe::reset(e.what()); }
            catch (...) { probe::reset("unexpected exception during comparison"); }
        }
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
        if (survey) {
            bool valid = !done && !observations.empty();
            const auto deadline = GetTickCount64() + 10000;
            if (valid) surveyContext->Flush();
            for (auto& sample : observations) {
                if (!valid) break;
                HRESULT hr;
                while ((hr = surveyContext->GetData(sample.query.Get(), &sample.samples,
                    sizeof(sample.samples), D3D11_ASYNC_GETDATA_DONOTFLUSH)) == S_FALSE &&
                    GetTickCount64() < deadline) Sleep(1);
                valid = hr == S_OK;
            }
            if (valid) {
                for (const auto& sample : observations)
                    Msg("R4SURVEY %u %u %u %llu", sample.frame, pipMode ? 0u : 1u, sample.ordinal, sample.samples);
                Msg("R4SURVEY end %zu", observations.size());
            } else Msg("R4SURVEY error");
            observations.clear();
            surveyContext.Reset();
            survey = false;
            done = true;
            return valid;
        }
        if (motionMode && !done && (captured == 2 || captured == 4)) return true;
        if (!done && frozen::enabled()) error(lightMode ? "lighting draw was not captured" : lensMode ? "selected lens GS draw was not captured" : "selected ordinal range was not captured");
        return motionMode ? captured == 4 : done;
    } catch (...) { error("unexpected exception during finalization"); return false; }
}
}
