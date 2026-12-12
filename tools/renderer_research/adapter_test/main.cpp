#include "stdafx.h"
#include "HW.h"
#include "r4_capture.h"
#include <d3d11sdklayers.h>
#include <wrl/client.h>
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>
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
    require(argc == 1 || (argc == 2 && std::string(argv[1]) == "--negative"), "usage: adapter_test [--negative]");
    const bool negative = argc == 2;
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
    Core.Params = "-other -r4_capture -next";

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
            if (marker == 1) {
                if (pip) r4capture::skipDepth();
                else for (unsigned site = 0; site < 3; ++site) {
                    context->CopyResource(destinations[site].Get(), source.Get());
                    r4capture::depth(site, source.Get(), destinations[site].Get());
                }
            }
            if (marker < 7) context->ClearDepthStencilView(dsv.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL,
                0.1f * static_cast<float>(marker + 1), static_cast<UINT8>(marker));
        }
    };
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
