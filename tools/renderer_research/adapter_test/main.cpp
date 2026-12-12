#include "stdafx.h"
#include "HW.h"
#include "r4_capture.h"
#include "r4_draw_capture.h"
#include "r4_stationary.h"
#include "../queries/timestamp_collector.h"
#include <d3d11sdklayers.h>
#include <wrl/client.h>
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <sstream>
#include <cstdint>
#include <vector>

using Microsoft::WRL::ComPtr;
CoreStub Core{};
CHW HW{};
static std::vector<std::string> lines;
void Msg(const char* format, ...) {
    char buffer[2048];
    va_list args; va_start(args, format);
    const int n = vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    if (n < 0 || static_cast<size_t>(n) >= sizeof(buffer)) { std::fputs("log formatting failed\n", stderr); std::exit(1); }
    lines.emplace_back(buffer);
    std::puts(buffer);
}
static void require(bool condition, const char* message) {
    if (!condition) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
static size_t count(const char* prefix) {
    size_t result = 0;
    for (const auto& line : lines) if (line.find(prefix) != std::string::npos) ++result;
    return result;
}
static void require_line(const char* text) { require(count(text) == 1, text); }

int main(int argc, char** argv) {
    const std::string mode = argc == 2 ? argv[1] : "";
    require(argc == 1 || (argc == 2 && (mode == "--negative" || mode == "--window" || mode == "--interrupted" || mode == "--stationary" || mode == "--gap" || mode == "--sun" || mode == "--sun-negative")),
        "usage: adapter_test [--negative|--window|--interrupted|--stationary|--gap|--sun|--sun-negative]");
    const bool negative = mode == "--negative";
    const bool sun = mode == "--sun" || mode == "--sun-negative";
    const bool gap = mode == "--gap" || sun;
    const bool stationary = mode == "--stationary" || gap;
    const bool window = mode == "--window" || mode == "--interrupted" || stationary;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL level{};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_DEBUG,
        nullptr, 0, D3D11_SDK_VERSION, &device, &level, &context);
    require(SUCCEEDED(hr), "WARP debug device creation (install Graphics Tools if missing)");
    HW.pDevice = device.Get(); HW.context = context.Get();
    ComPtr<ID3D11InfoQueue> info;
    require(SUCCEEDED(device.As(&info)), "D3D11 debug info queue");

    Core.Params = "-other"; r4capture::begin(1, false); r4capture::shutdown();
    Core.Params = "-r4_capture_extra"; r4capture::begin(2, false); r4capture::shutdown();
    Core.Params = "prefix-r4_capture"; r4capture::begin(3, false); r4capture::shutdown();
    require(lines.empty(), "absent and substring switches must not enable capture");
    Core.Params = "-r4_capture_pip_window";
    r4capture::begin(4, true); r4capture::shutdown();
    require(lines.empty(), "window switch alone must not enable capture");
    Core.Params = sun ? "-r4_capture -r4_capture_pip_window -r4_stationary -r4_gap -r4_sun" : gap ? "-r4_capture -r4_capture_pip_window -r4_stationary -r4_gap" : stationary ? "-r4_capture -r4_capture_pip_window -r4_stationary" : window ? "-r4_capture -r4_capture_pip_window" : "-other -r4_capture -next";

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = 64; desc.Height = 64; desc.MipLevels = 1; desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R24G8_TYPELESS; desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT; desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ComPtr<ID3D11Texture2D> source, destinations[3];
    require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &source)), "create depth source");
    for (auto& destination : destinations)
        require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &destination)), "create depth destination");
    D3D11_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
    dsvDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT; dsvDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    ComPtr<ID3D11DepthStencilView> dsv;
    require(SUCCEEDED(device->CreateDepthStencilView(source.Get(), &dsvDesc, &dsv)), "create depth view");
    auto view = [&](unsigned frame, bool pip) {
        r4capture::begin(frame, pip);
        for (unsigned marker = 0; marker < 8; ++marker) {
            r4capture::mark(marker);
            if (marker == 2) {
                for (unsigned index = 0; index < 7; ++index) {
                    r4capture::gap(index);
                    if (index == 4) for (unsigned n = 0; n < 6; ++n) {
                        r4capture::sun(n);
                        context->ClearDepthStencilView(dsv.Get(), D3D11_CLEAR_DEPTH, 0.5f, 0);
                    }
                }
                if (pip) r4capture::skipDepth();
                else for (unsigned site = 0; site < 3; ++site) {
                    context->CopyResource(destinations[site].Get(), source.Get());
                    r4capture::depth(site, source.Get(), destinations[site].Get());
                }
            }
            if (marker < 7) for (unsigned clear = 0; clear < 4; ++clear)
                context->ClearDepthStencilView(dsv.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL,
                    0.1f * static_cast<float>(marker + 1), static_cast<UINT8>(clear));
        }
    };
    auto drain = [&](size_t expected) {
        context->Flush();
        for (unsigned i = 0; i < 5000 && count("R4CAP sample ") < expected; ++i) {
            r4capture::endFrame(); Sleep(1);
        }
        require(count("R4CAP sample ") == expected, "bounded frame drain");
    };
    if (gap) {
        Core.Params = "-r4_capture -r4_capture_pip_window -r4_stationary -r4_gap_extra";
        r4_stationary::startFrame = 36;
        view(100, true); view(100, false); drain(2); r4capture::shutdown();
        require(count("R4GAP ") == 0, "gap switch requires exact token");
        lines.clear(); r4_stationary::startFrame = 0;
        Core.Params = sun ? "-r4_capture -r4_capture_pip_window -r4_stationary -r4_gap -r4_sun" : "-r4_capture -r4_capture_pip_window -r4_stationary -r4_gap";
    }
    if (sun) {
        Core.Params = "-r4_capture -r4_capture_pip_window -r4_stationary -r4_gap -r4_sun_extra";
        r4_stationary::startFrame = 36;
        view(100, true); view(100, false); drain(2); r4capture::shutdown();
        require(count("R4GAP ") == 2 && count("R4SUNGPU ") == 0, "sun switch requires exact token");
        lines.clear(); r4_stationary::startFrame = 0;
        Core.Params = "-r4_capture -r4_capture_pip_window -r4_stationary -r4_gap -r4_sun";
    }
    if (mode == "--sun-negative") {
        timestamp11::Sample sample{};
        sample.key.view = timestamp11::View::Pip; sample.frequency = 1;
        sample.ticks = {1, 2, 3, 20, 21, 22, 23, 24};
        sample.gap = {4, 5, 6, 7, 8, 17, 18};
        sample.sun = {9, 10, 11, 12, 13, 14}; sample.hasGap = sample.hasSun = true;
        require(timestamp11::validate(sample, false) == timestamp11::Result::Ready, "valid sun sample");
        sample.sun[2] = 8;
        require(timestamp11::validate(sample, false) == timestamp11::Result::Invalid, "unordered sun timestamps rejected");
        sample.sun[2] = 11; sample.sun[5] = 18;
        require(timestamp11::validate(sample, false) == timestamp11::Result::Invalid, "sun outside gap rejected");
        sample.hasGap = false;
        require(timestamp11::validate(sample, false) == timestamp11::Result::Invalid, "sun requires gap");
        r4_stationary::startFrame = 36;
        // Missing and out-of-order sun markers must cancel the pair, never emit data.
        for (unsigned trial = 0; trial < 2; ++trial) {
            r4capture::begin(100 + trial, true);
            r4capture::mark(0); r4capture::mark(1); r4capture::mark(2);
            for (unsigned n = 0; n <= 4; ++n) r4capture::gap(n);
            if (trial == 0) r4capture::gap(5); else r4capture::sun(1);
            r4capture::endFrame();
        }
        r4capture::shutdown();
        require(count("R4CAP event reason=gap ") == 1, "missing sun markers rejected");
        require(count("R4CAP event reason=sun ") == 1, "out-of-order sun marker rejected");
        require(count("R4SUNGPU ") == 0 && count("R4CAP sample ") == 0, "invalid sun pair emits no samples");
        return 0;
    }
    if (window) {
        view(1, false); r4capture::endFrame();
        require(lines.empty(), "main before first PiP must be ignored");
        if (stationary) {
            view(100, true); view(100, false); r4capture::endFrame();
            r4_stationary::startFrame = 36;
            for (unsigned frame = 37; frame < 100; ++frame) { view(frame, true); view(frame, false); r4capture::endFrame(); }
            view(100, false); r4capture::endFrame();
            require(lines.empty(), "stationary gate ignores unset marker, earlier PiPs and target main");
        }
        const unsigned frames = mode == "--interrupted" ? 3 : 256;
        for (unsigned i = 0; i < frames; ++i) {
            const unsigned frame = 100 + i;
            const size_t start = lines.size();
            view(frame, true); view(frame, false);
            require(count("R4CAP summary ") == 0, "summary before final drain");
            drain((i + 1) * 2);
            const std::string pip = "R4CAP sample frame=" + std::to_string(frame) + " view=pip ";
            const std::string main = "R4CAP sample frame=" + std::to_string(frame) + " view=main ";
            require(count(pip.c_str()) == 1 && count(main.c_str()) == 1, "paired samples for frame");
            const std::string pipCopies = "R4CAP copies frame=" + std::to_string(frame) + " view=pip ";
            const std::string mainCopies = "R4CAP copies frame=" + std::to_string(frame) + " view=main ";
            require(count(pipCopies.c_str()) == 1 && count(mainCopies.c_str()) == 1, "paired copy records for frame");
            size_t pipIndex = lines.size(), mainIndex = lines.size();
            for (size_t j = start; j < lines.size(); ++j) {
                if (lines[j].find(pip) != std::string::npos) pipIndex = j;
                if (lines[j].find(main) != std::string::npos) mainIndex = j;
            }
            require(pipIndex < mainIndex && mainIndex < lines.size(), "PiP sample precedes main sample");
            if (gap) for (const size_t index : {pipIndex, mainIndex}) {
                require(index + 1 < lines.size(), "gap follows sample");
                unsigned long long sampleFrame, invocation, frequency, ticks[8];
                char viewName[8]{};
                require(std::sscanf(lines[index].c_str(), "R4CAP sample frame=%llu view=%7s invocation=%llu frequency=%llu t0=%llu t1=%llu t2=%llu t3=%llu t4=%llu t5=%llu t6=%llu t7=%llu",
                    &sampleFrame, viewName, &invocation, &frequency, &ticks[0], &ticks[1], &ticks[2], &ticks[3], &ticks[4], &ticks[5], &ticks[6], &ticks[7]) == 12, "sample fields");
                std::istringstream input(lines[index + 1]);
                std::string tag, gapView, extra;
                uint64_t gapFrame, gapInvocation, stamps[7];
                require(bool(input >> tag >> gapFrame >> gapView >> gapInvocation), "gap header");
                for (auto& stamp : stamps) require(bool(input >> stamp), "gap timestamp");
                require(!(input >> extra) && tag == "R4GAP" && gapFrame == sampleFrame && gapView == viewName && gapInvocation == invocation, "exact gap fields and identity");
                require(stamps[0] >= ticks[2] && stamps[6] <= ticks[3], "gap timestamps between t2 and t3");
                for (unsigned n = 1; n < 7; ++n) require(stamps[n] >= stamps[n - 1], "ordered gap timestamps");
                if (sun) {
                    require(index + 2 < lines.size(), "sun follows gap");
                    std::istringstream sunInput(lines[index + 2]);
                    std::string sunTag, sunView, extraSun;
                    uint64_t sunFrame, sunInvocation, sunStamps[6];
                    require(bool(sunInput >> sunTag >> sunFrame >> sunView >> sunInvocation), "sun header");
                    for (auto& stamp : sunStamps) require(bool(sunInput >> stamp), "sun timestamp");
                    require(!(sunInput >> extraSun) && sunTag == "R4SUNGPU" && sunFrame == sampleFrame && sunView == viewName && sunInvocation == invocation, "exact sun fields and identity");
                    require(sunStamps[0] >= stamps[4] && sunStamps[5] <= stamps[5], "sun timestamps between gap 4 and 5");
                    for (unsigned n = 1; n < 6; ++n) require(sunStamps[n] >= sunStamps[n - 1], "ordered sun timestamps");
                }
            }
        }
        if (mode != "--interrupted") {
            require_line("R4CAP summary pending_estimate=0 dropped=0 invalid=0 errors=0 cancelled=0 skipped=256");
            require(count("R4CAP summary ") == 1, "exactly one window summary");
            const size_t afterWindow = lines.size();
            view(356, true); view(356, false); r4capture::endFrame(); r4capture::shutdown();
            require(lines.size() == afterWindow, "257th frame and shutdown ignored after summary");
            require(count("R4CAP copies ") == 512, "all window copy records emitted");
            require(count("R4GAP ") == (gap ? 512u : 0u), "exact gap record count");
            require(count("R4SUNGPU ") == (sun ? 512u : 0u), "exact sun record count");
        } else {
            r4capture::shutdown();
            require_line("R4CAP event reason=incomplete frame=102 detail=253");
            require_line("R4CAP summary pending_estimate=0 dropped=0 invalid=1 errors=0 cancelled=0 skipped=3");
            const size_t afterShutdown = lines.size();
            Core.Params = "-r4_capture_pip_window";
            view(200, true); r4capture::shutdown();
            require(lines.size() == afterShutdown, "shutdown resets switches");
            Core.Params = "-r4_capture";
            view(201, false); drain(7); r4capture::shutdown();
            require_line("R4CAP sample frame=201 view=main ");
            require_line("R4CAP summary pending_estimate=0 dropped=0 invalid=0 errors=0 cancelled=0 skipped=0");
            require(count("R4CAP summary ") == 2, "one summary per enabled session");
        }
    } else {
    if (negative) {
        r4capture::begin(9, false); r4capture::mark(0); r4capture::cancel();
        context->Flush();
        for (unsigned i = 0; i < 32; ++i) { r4capture::endFrame(); Sleep(1); }
    }
    view(10, true); view(10, false); view(11, false);
    context->Flush();
    for (unsigned i = 0; i < 5000 && count("R4CAP sample ") < 3; ++i) {
        r4capture::endFrame(); Sleep(1);
    }
    r4capture::endFrame(); r4capture::shutdown();
    require(count("R4CAP sample ") == 3, "three timestamp samples drained");
    require_line("R4CAP sample frame=10 view=pip ");
    require_line("R4CAP sample frame=10 view=main ");
    require_line("R4CAP sample frame=11 view=main ");
    require_line(negative ? "R4CAP copies frame=10 view=pip invocation=2 observed=0 skipped=1 issued=0 read_bytes=0 write_bytes=0 error=0" : "R4CAP copies frame=10 view=pip invocation=1 observed=0 skipped=1 issued=0 read_bytes=0 write_bytes=0 error=0");
    require_line(negative ? "R4CAP copies frame=10 view=main invocation=3 observed=3 skipped=0 issued=3 read_bytes=49152 write_bytes=49152 error=0" : "R4CAP copies frame=10 view=main invocation=2 observed=3 skipped=0 issued=3 read_bytes=49152 write_bytes=49152 error=0");
    require_line(negative ? "R4CAP copies frame=11 view=main invocation=4 observed=3 skipped=0 issued=3 read_bytes=49152 write_bytes=49152 error=0" : "R4CAP copies frame=11 view=main invocation=3 observed=3 skipped=0 issued=3 read_bytes=49152 write_bytes=49152 error=0");
    require_line(negative ? "R4CAP summary pending_estimate=0 dropped=0 invalid=0 errors=0 cancelled=1 skipped=1" :
                            "R4CAP summary pending_estimate=0 dropped=0 invalid=0 errors=0 cancelled=0 skipped=1");
    if (negative) require_line("R4CAP event reason=cancelled frame=9");
    }
    if (stationary) {
        lines.clear();
        Core.Params = "-r4_draw_capture -r4_stationary";
        r4_stationary::startFrame = 0;
        r4draw::begin(100, true); r4draw::endFrame();
        r4_stationary::startFrame = 36;
        for (unsigned frame = 37; frame < 100; ++frame) { r4draw::begin(frame, true); r4draw::endFrame(); }
        r4draw::begin(100, false); r4draw::endFrame();
        require(lines.empty(), "draw gate ignores unset marker, earlier PiPs and target main");
        r4draw::begin(100, true);
        for (int v = 0; v < 2; ++v) {
            if (v) r4draw::begin(100, false);
            r4draw::graph(false); r4draw::endGraph();
            r4draw::graph(true); r4draw::endGraph(); r4draw::finish();
        }
        r4draw::endFrame();
        require_line("R4DRAW begin 100"); require_line("R4DRAW end 100 0");
        r4draw::shutdown(); lines.clear();
        r4draw::begin(101, true); r4draw::endFrame(); r4draw::shutdown();
        require(lines.empty(), "draw gate must not start late");
        Core.Params = "-r4_capture -r4_capture_pip_window -r4_stationary";
        view(101, true); view(101, false); r4capture::endFrame(); r4capture::shutdown();
        require(lines.empty(), "window gate must not start late");
    }
    for (UINT64 i = 0; i < info->GetNumStoredMessagesAllowedByRetrievalFilter(); ++i) {
        SIZE_T size = 0; info->GetMessage(i, nullptr, &size);
        std::vector<unsigned char> storage(size);
        auto* message = reinterpret_cast<D3D11_MESSAGE*>(storage.data());
        require(SUCCEEDED(info->GetMessage(i, message, &size)), "read debug message");
        if (message->Severity == D3D11_MESSAGE_SEVERITY_CORRUPTION || message->Severity == D3D11_MESSAGE_SEVERITY_ERROR) {
            std::fprintf(stderr, "D3D11 debug error: %s\n", message->pDescription); return 1;
        }
    }
    return 0;
}
