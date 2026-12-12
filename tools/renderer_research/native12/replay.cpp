#include "replay.h"
#include "fence_wait.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <windows.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
namespace {
void ck(HRESULT h, const char *s) {
    if (FAILED(h)) {
        char b[256];
        std::snprintf(b, sizeof(b), "%s: 0x%08lx", s, static_cast<unsigned long>(h));
        throw std::runtime_error(b);
    }
}
struct Event {
    HANDLE h = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    ~Event() {
        if (h)
            CloseHandle(h);
    }
};
struct Target {
    ComPtr<ID3D12Resource> texture, readback;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
    UINT64 bytes = 0;
    D3D12_RESOURCE_STATES state;
};
void barrier(ID3D12GraphicsCommandList *l, Target &t, D3D12_RESOURCE_STATES s) {
    if (t.state == s)
        return;
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = t.texture.Get();
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = t.state;
    b.Transition.StateAfter = s;
    l->ResourceBarrier(1, &b);
    t.state = s;
}
D3D12_HEAP_PROPERTIES heap(D3D12_HEAP_TYPE type) {
    D3D12_HEAP_PROPERTIES h{};
    h.Type = type;
    return h;
}
D3D12_RESOURCE_DESC buffer(UINT64 n) {
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = n;
    d.Height = 1;
    d.DepthOrArraySize = 1;
    d.MipLevels = 1;
    d.SampleDesc.Count = 1;
    d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return d;
}
ComPtr<ID3D12Resource> makebuffer(ID3D12Device *d, UINT64 n, D3D12_HEAP_TYPE type,
                                  D3D12_RESOURCE_STATES state) {
    ComPtr<ID3D12Resource> r;
    auto h = heap(type);
    auto desc = buffer(n);
    ck(d->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&r)),
       "buffer");
    return r;
}
void messages(ID3D12InfoQueue *q) {
    bool fail = false;
    auto n = q->GetNumStoredMessagesAllowedByRetrievalFilter();
    for (UINT64 i = 0; i < n; ++i) {
        SIZE_T size = 0;
        ck(q->GetMessage(i, nullptr, &size), "message size");
        std::vector<unsigned char> data(size);
        auto m = reinterpret_cast<D3D12_MESSAGE *>(data.data());
        ck(q->GetMessage(i, m, &size), "message");
        if (m->Severity <= D3D12_MESSAGE_SEVERITY_WARNING) {
            std::fprintf(stderr, "D3D12 severity %d: %s\n", int(m->Severity), m->pDescription);
            if (m->Severity <= D3D12_MESSAGE_SEVERITY_ERROR)
                fail = true;
        }
    }
    q->ClearStoredMessages();
    if (fail)
        throw std::runtime_error("D3D12 debug errors");
}
ComPtr<ID3DBlob> shader(const char *src, const char *entry, const char *profile) {
    ComPtr<ID3DBlob> b, e;
    HRESULT h = D3DCompile(src, std::strlen(src), nullptr, nullptr, nullptr, entry, profile,
                           D3DCOMPILE_ENABLE_STRICTNESS, 0, &b, &e);
    if (e)
        std::fprintf(stderr, "HLSL: %s\n", static_cast<const char *>(e->GetBufferPointer()));
    ck(h, "D3DCompile");
    return b;
}
enum class Fault { none, execute_skipped, alias_pip };
void run(const renderer_replay::Scene &scene, bool warp, unsigned repeat, Fault fault) {
    ComPtr<ID3D12Debug> debug;
    ck(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)), "required debug layer (install Graphics Tools)");
    debug->EnableDebugLayer();
    ComPtr<IDXGIFactory4> factory;
    ck(CreateDXGIFactory2(DXGI_CREATE_FACTORY_DEBUG, IID_PPV_ARGS(&factory)), "factory");
    ComPtr<IDXGIAdapter1> adapter;
    if (warp)
        ck(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)), "WARP adapter");
    else {
        for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
            DXGI_ADAPTER_DESC1 d{};
            ck(adapter->GetDesc1(&d), "adapter desc");
            if (!(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) &&
                SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device),
                                            nullptr)))
                break;
            adapter.Reset();
        }
        if (!adapter)
            throw std::runtime_error("no hardware adapter");
    }
    DXGI_ADAPTER_DESC1 ad{};
    ck(adapter->GetDesc1(&ad), "adapter desc");
    std::printf("Adapter: %ls (%s); debug layer enabled; repeats: %u\n", ad.Description,
                warp ? "WARP" : "hardware", repeat);
    ComPtr<ID3D12Device> d;
    ck(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&d)), "device");
    ComPtr<ID3D12InfoQueue> info;
    ck(d.As(&info), "info queue");
    D3D12_COMMAND_QUEUE_DESC qd{};
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ComPtr<ID3D12CommandQueue> q;
    ck(d->CreateCommandQueue(&qd, IID_PPV_ARGS(&q)), "queue");
    ComPtr<ID3D12CommandAllocator> alloc;
    ck(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc)), "allocator");
    ComPtr<ID3D12GraphicsCommandList> l;
    ck(d->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr, IID_PPV_ARGS(&l)),
       "list");
    ComPtr<ID3D12Fence> fence;
    ck(d->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "fence");
    Event event;
    if (!event.h)
        throw std::runtime_error("event");
    UINT64 serial = 0;
    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    hd.NumDescriptors = 3;
    ComPtr<ID3D12DescriptorHeap> rh;
    ck(d->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rh)), "RTV heap");
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    hd.NumDescriptors = 1;
    ComPtr<ID3D12DescriptorHeap> dh;
    ck(d->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&dh)), "DSV heap");
    auto rtv = rh->GetCPUDescriptorHandleForHeapStart();
    auto piprtv = rtv;
    piprtv.ptr += d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    auto idtv = piprtv;
    idtv.ptr += d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    auto dsv = dh->GetCPUDescriptorHandleForHeapStart();
    Target t[4];
    DXGI_FORMAT formats[] = {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R32_UINT,
                             DXGI_FORMAT_D32_FLOAT};
    for (int i = 0; i < 4; ++i) {
        D3D12_RESOURCE_DESC td{};
        td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        td.Width = scene.width;
        td.Height = scene.height;
        td.DepthOrArraySize = 1;
        td.MipLevels = 1;
        td.Format = formats[i];
        td.SampleDesc.Count = 1;
        td.Flags = i == 3 ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        t[i].state = i == 3 ? D3D12_RESOURCE_STATE_DEPTH_WRITE : D3D12_RESOURCE_STATE_RENDER_TARGET;
        auto h = heap(D3D12_HEAP_TYPE_DEFAULT);
        D3D12_CLEAR_VALUE cv{};
        cv.Format = formats[i];
        if (i == 3)
            cv.DepthStencil.Depth = scene.frames.front().passes.front().clear_depth;
        else if (i < 2)
            for (int c = 0; c < 4; ++c)
                cv.Color[c] = scene.frames.front().passes[1].clear_color[c] / 255.f;
        else
            cv.Color[0] = static_cast<float>(scene.frames.front().passes[1].clear_id);
        ck(d->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &td, t[i].state, &cv,
                                      IID_PPV_ARGS(&t[i].texture)),
           "target");
        UINT rows;
        UINT64 row;
        d->GetCopyableFootprints(&td, 0, 1, 0, &t[i].fp, &rows, &row, &t[i].bytes);
        t[i].readback =
            makebuffer(d.Get(), t[i].bytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    }
    // Preserve a separate post-PiP copy: the per-pass copy alone cannot prove main survived.
    auto main_after_pip = makebuffer(d.Get(), t[0].bytes, D3D12_HEAP_TYPE_READBACK,
                                     D3D12_RESOURCE_STATE_COPY_DEST);
    d->CreateRenderTargetView(t[0].texture.Get(), nullptr, rtv);
    d->CreateRenderTargetView(t[1].texture.Get(), nullptr, piprtv);
    d->CreateRenderTargetView(t[2].texture.Get(), nullptr, idtv);
    d->CreateDepthStencilView(t[3].texture.Get(), nullptr, dsv);
    auto vb = makebuffer(d.Get(), scene.vertices.size() * sizeof(scene.vertices[0]), D3D12_HEAP_TYPE_UPLOAD,
                         D3D12_RESOURCE_STATE_GENERIC_READ);
    auto ib = makebuffer(d.Get(), scene.indices.size() * sizeof(scene.indices[0]), D3D12_HEAP_TYPE_UPLOAD,
                         D3D12_RESOURCE_STATE_GENERIC_READ);
    void *ptr;
    D3D12_RANGE empty{0, 0};
    ck(vb->Map(0, &empty, &ptr), "map vertices");
    std::memcpy(ptr, scene.vertices.data(), scene.vertices.size() * sizeof(scene.vertices[0]));
    vb->Unmap(0, nullptr);
    ck(ib->Map(0, &empty, &ptr), "map indices");
    std::memcpy(ptr, scene.indices.data(), scene.indices.size() * sizeof(scene.indices[0]));
    ib->Unmap(0, nullptr);
    D3D12_VERTEX_BUFFER_VIEW vview{vb->GetGPUVirtualAddress(),
                                   static_cast<UINT>(scene.vertices.size() * sizeof(scene.vertices[0])),
                                   sizeof(scene.vertices[0])};
    D3D12_INDEX_BUFFER_VIEW iview{ib->GetGPUVirtualAddress(),
                                  static_cast<UINT>(scene.indices.size() * sizeof(scene.indices[0])),
                                  DXGI_FORMAT_R32_UINT};
    const char *source =
        R"(cbuffer C : register(b0) { row_major float4x4 world; row_major float4x4 view; float4 color; uint id; }; struct V { float4 p : SV_Position; }; V vs(float3 p:POSITION) { V o; o.p=mul(mul(float4(p,1),world),view); return o; } struct O { float4 c:SV_Target0; uint i:SV_Target1; }; O ps(V v) { O o; o.c=color; o.i=id; return o; })";
    auto vs = shader(source, "vs", "vs_5_0");
    auto ps = shader(source, "ps", "ps_5_0");
    D3D12_ROOT_PARAMETER param{};
    param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    param.Constants.ShaderRegister = 0;
    param.Constants.Num32BitValues = 37;
    param.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_ROOT_SIGNATURE_DESC rs{};
    rs.NumParameters = 1;
    rs.pParameters = &param;
    rs.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ComPtr<ID3DBlob> sig, err;
    ck(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err),
       "serialize root signature");
    ComPtr<ID3D12RootSignature> root;
    ck(d->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&root)),
       "root signature");
    D3D12_INPUT_ELEMENT_DESC element{
        "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
    p.pRootSignature = root.Get();
    p.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    p.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    p.InputLayout = {&element, 1};
    p.SampleMask = UINT_MAX;
    p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    p.RasterizerState.DepthClipEnable = TRUE;
    p.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    p.BlendState.RenderTarget[1].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    p.BlendState.IndependentBlendEnable = TRUE;
    p.DepthStencilState.DepthEnable = TRUE;
    p.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    p.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    p.DepthStencilState.StencilEnable = FALSE;
    p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    p.NumRenderTargets = 2;
    p.RTVFormats[0] = formats[0];
    p.RTVFormats[1] = formats[2];
    p.DSVFormat = formats[3];
    p.SampleDesc.Count = 1;
    ComPtr<ID3D12PipelineState> mainp, shadowp;
    ck(d->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&mainp)), "main PSO");
    p.NumRenderTargets = 0;
    p.RTVFormats[0] = p.RTVFormats[1] = DXGI_FORMAT_UNKNOWN;
    p.PS = {};
    ck(d->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&shadowp)), "shadow PSO");
    bool first = true;
    for (unsigned iteration = 0; iteration < repeat; ++iteration)
        for (const auto &frame : scene.frames) {
            auto result = renderer_replay::metadata(frame);
            for (size_t pi = 0; pi < frame.passes.size(); ++pi) {
                const auto &pass = frame.passes[pi];
                bool shadow = pass.kind == renderer_validation::Pass::shadow;
                if (pass.depth_target != "depth" ||
                    (shadow && (pass.color_target != "none" || pass.id_target != "none")) ||
                    (!shadow && (pass.id_target != "main_id" ||
                                 (pass.color_target != "main_color" && pass.color_target != "pip_color"))))
                    throw std::runtime_error("unsupported pass targets");
                const int color_index = pass.color_target == "pip_color" && fault != Fault::alias_pip ? 1 : 0;
                const auto color_rtv = color_index == 1 ? piprtv : rtv;
                const int indices[] = {color_index, 2, 3};
                if (!first) {
                    ck(alloc->Reset(), "reset allocator");
                    ck(l->Reset(alloc.Get(), nullptr), "reset list");
                }
                first = false;
                for (int slot = shadow ? 2 : 0; slot < 3; ++slot)
                    barrier(l.Get(), t[indices[slot]],
                            slot == 2 ? D3D12_RESOURCE_STATE_DEPTH_WRITE
                                      : D3D12_RESOURCE_STATE_RENDER_TARGET);
                float clear[4];
                for (int i = 0; i < 4; ++i)
                    clear[i] = pass.clear_color[i] / 255.f;
                float clearid[4] = {static_cast<float>(pass.clear_id), 0, 0, 0};
                if (!shadow) {
                    l->ClearRenderTargetView(color_rtv, clear, 0, nullptr);
                    l->ClearRenderTargetView(idtv, clearid, 0, nullptr);
                }
                l->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, pass.clear_depth, 0, 0, nullptr);
                D3D12_CPU_DESCRIPTOR_HANDLE rtvs[] = {color_rtv, idtv};
                l->OMSetRenderTargets(shadow ? 0 : 2, shadow ? nullptr : rtvs, FALSE, &dsv);
                l->SetPipelineState(shadow ? shadowp.Get() : mainp.Get());
                l->SetGraphicsRootSignature(root.Get());
                D3D12_VIEWPORT vp{0, 0, static_cast<float>(scene.width), static_cast<float>(scene.height),
                                  0, 1};
                D3D12_RECT rect{0, 0, static_cast<LONG>(scene.width), static_cast<LONG>(scene.height)};
                l->RSSetViewports(1, &vp);
                l->RSSetScissorRects(1, &rect);
                l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                l->IASetVertexBuffers(0, 1, &vview);
                l->IASetIndexBuffer(&iview);
                for (const auto &draw : pass.draws) {
                    result.passes[pi].draws.push_back(draw.identity);
                    if (draw.skipped) {
                        result.passes[pi].skipped.push_back(draw.identity);
                        if (iteration == 0)
                            std::printf("frame %u pass %zu skip draw %u: %s\n", frame.number, pi,
                                        draw.identity, draw.fallback_reason.c_str());
                        if (fault != Fault::execute_skipped || pass.kind != renderer_validation::Pass::main)
                            continue;
                    }
                    l->SetGraphicsRoot32BitConstants(0, 16, draw.current.data(), 0);
                    l->SetGraphicsRoot32BitConstants(0, 16, pass.view.data(), 16);
                    float col[4];
                    for (int i = 0; i < 4; ++i)
                        col[i] = draw.color[i] / 255.f;
                    l->SetGraphicsRoot32BitConstants(0, 4, col, 32);
                    l->SetGraphicsRoot32BitConstants(0, 1, &draw.object_id, 36);
                    l->DrawIndexedInstanced(draw.index_count, 1, draw.first_index, draw.base_vertex, 0);
                }
                for (int slot = shadow ? 2 : 0; slot < 3; ++slot) {
                    const int i = indices[slot];
                    barrier(l.Get(), t[i], D3D12_RESOURCE_STATE_COPY_SOURCE);
                    D3D12_TEXTURE_COPY_LOCATION src{};
                    src.pResource = t[i].texture.Get();
                    src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                    D3D12_TEXTURE_COPY_LOCATION dst{};
                    dst.pResource = t[i].readback.Get();
                    dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                    dst.PlacedFootprint = t[i].fp;
                    l->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
                }
                if (pass.kind == renderer_validation::Pass::pip) {
                    barrier(l.Get(), t[0], D3D12_RESOURCE_STATE_COPY_SOURCE);
                    D3D12_TEXTURE_COPY_LOCATION src{};
                    src.pResource = t[0].texture.Get();
                    src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                    D3D12_TEXTURE_COPY_LOCATION dst{};
                    dst.pResource = main_after_pip.Get();
                    dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                    dst.PlacedFootprint = t[0].fp;
                    l->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
                }
                ck(l->Close(), "close list");
                ID3D12CommandList *lists[] = {l.Get()};
                q->ExecuteCommandLists(1, lists);
                native12::retire(q.Get(), fence.Get(), d.Get(), event.h, ++serial);
                messages(info.Get());
                auto &pixels = result.passes[pi].image.pixels;
                pixels.resize(static_cast<size_t>(scene.width) * scene.height);
                for (int slot = shadow ? 2 : 0; slot < 3; ++slot) {
                    const int i = indices[slot];
                    D3D12_RANGE read{0, static_cast<SIZE_T>(t[i].bytes)};
                    ck(t[i].readback->Map(0, &read, &ptr), "map readback");
                    auto bytes = static_cast<const unsigned char *>(ptr) + t[i].fp.Offset;
                    for (unsigned y = 0; y < scene.height; ++y)
                        for (unsigned x = 0; x < scene.width; ++x) {
                            auto &pixel = pixels[static_cast<size_t>(y) * scene.width + x];
                            auto sourcepixel =
                                bytes + static_cast<size_t>(y) * t[i].fp.Footprint.RowPitch + x * 4;
                            if (slot == 0)
                                std::memcpy(pixel.color.data(), sourcepixel, 4);
                            else if (slot == 1)
                                std::memcpy(&pixel.id, sourcepixel, 4);
                            else
                                std::memcpy(&pixel.depth, sourcepixel, 4);
                        }
                    t[i].readback->Unmap(0, &empty);
                }
                if (pass.kind == renderer_validation::Pass::pip) {
                    D3D12_RANGE read{0, static_cast<SIZE_T>(t[0].bytes)};
                    ck(main_after_pip->Map(0, &read, &ptr), "map main after PiP");
                    const auto *bytes = static_cast<const unsigned char *>(ptr) + t[0].fp.Offset;
                    const auto &main_pixels = result.passes[1].image.pixels;
                    bool mismatch = false;
                    for (unsigned y = 0; y < scene.height && !mismatch; ++y)
                        for (unsigned x = 0; x < scene.width; ++x) {
                            const auto *pixel = bytes + static_cast<size_t>(y) * t[0].fp.Footprint.RowPitch + x * 4;
                            if (std::memcmp(pixel, main_pixels[static_cast<size_t>(y) * scene.width + x].color.data(), 4)) {
                                std::fprintf(stderr, "iteration %u frame %u: main color lost after PiP at pixel (%u,%u)\n", iteration, frame.number, x, y);
                                mismatch = true;
                                break;
                            }
                        }
                    main_after_pip->Unmap(0, &empty);
                    if (mismatch)
                        throw std::runtime_error("main color lost after PiP");
                }
            }
            auto errors = renderer_validation::compare(result);
            if (!errors.empty()) {
                for (const auto &e : errors)
                    std::fprintf(stderr, "iteration %u frame %u: %s\n", iteration, frame.number, e.c_str());
                throw std::runtime_error("replay comparison failed");
            }
        }
    messages(info.Get());
    std::printf("PASS: %u repetitions, %zu frames each; full pass readbacks compared\n", repeat,
                scene.frames.size());
}
} // namespace
int main(int argc, char **argv) {
    try {
        std::string path;
        bool warp = true, mode = false;
        unsigned repeat = 1;
        Fault fault = Fault::none;
        for (int i = 1; i < argc; ++i) {
#ifdef NATIVE12_REPLAY_TEST_FAULTS
            if (!std::strcmp(argv[i], "--test-execute-skipped") && fault == Fault::none)
                fault = Fault::execute_skipped;
            else if (!std::strcmp(argv[i], "--test-alias-pip") && fault == Fault::none)
                fault = Fault::alias_pip;
            else
#endif
            if (!std::strcmp(argv[i], "--fixture") && i + 1 < argc)
                path = argv[++i];
            else if ((!std::strcmp(argv[i], "--warp") || !std::strcmp(argv[i], "--hardware")) && !mode) {
                warp = !std::strcmp(argv[i], "--warp");
                mode = true;
            } else if (!std::strcmp(argv[i], "--repeat") && i + 1 < argc) {
                const char *s = argv[++i];
                char *end = nullptr;
                auto n = std::strtoul(s, &end, 10);
                if (!*s || *s == '-' || *end || !n || n > 10000)
                    throw std::runtime_error("repeat must be 1..10000");
                repeat = static_cast<unsigned>(n);
            } else
                throw std::runtime_error("usage: native12_replay --fixture path "
                                         "[--warp|--hardware] [--repeat N]");
        }
        if (path.empty())
            throw std::runtime_error("fixture path required");
        std::ifstream input(path);
        if (!input)
            throw std::runtime_error("cannot open fixture");
        auto fixture = renderer_fixture::read(input);
        auto scene = renderer_replay::decode(fixture);
        run(scene, warp, repeat, fault);
        return 0;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
