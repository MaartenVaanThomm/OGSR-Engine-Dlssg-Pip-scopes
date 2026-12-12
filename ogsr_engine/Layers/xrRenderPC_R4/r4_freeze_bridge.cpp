#include "r4_freeze_bridge.h"
#include "../../../tools/renderer_research/frozen/capture.h"
#include "../../../tools/vulkan_research/proof_impl.h"
#include <exception>
#include <limits>
#include <string>

void __cdecl Msg(const char*, ...);
namespace r4freeze {
namespace {
bool done = false, lightMode = false, capturingLight = false;
frozen::Draw draw;
std::wstring path;
std::string proof;
void error(const char* reason) { done = true; Msg("R4FREEZE error %s", reason); }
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
void configure(bool valid, bool light) noexcept {
    lightMode = light;
    try { if (!done && frozen::enabled() && !valid) error("requires -r4_draw_capture -r4_stationary -r4_snapshot"); }
    catch (...) { error("unexpected exception during configuration"); }
}
void rejectLight() noexcept { if (lightMode && frozen::enabled() && !done) error("lighting draw missed or wrong issue"); }
bool before(ID3D11DeviceContext* context, unsigned frame, unsigned ordinal, bool eligible,
    unsigned count, unsigned start, int base, bool light) noexcept {
    try {
        if (done || !frozen::enabled() || light != lightMode) return false;
        auto value = light ? std::wstring{} : environment(L"OGSR_FREEZE_ORDINAL");
        unsigned selected = 0;
        for (wchar_t c : value) {
            if (c < L'0' || c > L'9' || selected > ((std::numeric_limits<unsigned>::max)() - unsigned(c - L'0')) / 10) {
                error("invalid ordinal"); return false;
            }
            selected = selected * 10 + unsigned(c - L'0');
        }
        if (!light && ordinal != selected) return false;
        done = true;
        if (!eligible) { error("selected draw is not eligible or stationary snapshot is disabled"); return false; }
        path = environment(L"OGSR_FREEZE_PATH");
        if (!absolute(path)) { error("OGSR_FREEZE_PATH must be absolute"); return false; }
        DWORD attributes = GetFileAttributesW(path.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES || (GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND)) {
            error("output path already exists or cannot be checked"); return false;
        }
        std::string reason;
        if (!frozen::capture(context, count, start, base, draw, reason)) { error(reason.c_str()); return false; }
        if (vkproof::active()) proof = vkproof::snapshot(context, draw);
        draw.frame = frame; draw.view = 1; draw.ordinal = ordinal;
        capturingLight = light;
        return true;
    } catch (const std::exception& e) { error(e.what()); }
      catch (...) { error("unexpected exception during capture"); }
    return false;
}
void after(ID3D11DeviceContext* context) noexcept {
    struct DrawReset { ~DrawReset() { draw = {}; } } reset;
    bool reserved = false;
    try {
        std::string reason;
        if (!frozen::after(context, draw, reason)) { error(reason.c_str()); return; }
        HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) { error("cannot create new output file"); return; }
        CloseHandle(file); reserved = true;
        frozen::write(path.c_str(), draw);
        if (vkproof::active()) vkproof::write(path, proof);
        if (capturingLight) Msg("R4LIGHT begin %u", draw.frame);
        Msg("R4FREEZE ok %u %u %u %d %u %u", draw.frame, draw.view, draw.ordinal, draw.base, draw.start, draw.count);
        if (capturingLight) Msg("R4LIGHT end %u", draw.frame);
    } catch (const std::exception& e) { if (reserved) DeleteFileW(path.c_str()); error(e.what()); }
      catch (...) { if (reserved) DeleteFileW(path.c_str()); error("unexpected exception during write"); }
}
void finish() noexcept {
    try { if (!done && frozen::enabled()) error(lightMode ? "lighting draw was not captured" : "selected ordinal was not captured"); }
    catch (...) { error("unexpected exception during finalization"); }
}
}
