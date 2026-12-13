// Offline D3D12 PSO compatibility probe for OGSR issue 7. See docs/DX12_RENDERER_ASSESSMENT.md.
// Accept only a trusted local OGSR shader cache. No game, draw, queue or swap chain.
#include <windows.h>
#include <d3d12.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <cstring>
#include <cwchar>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>
#include <stdexcept>
#include <algorithm>
#pragma comment(lib, "d3d12")
#pragma comment(lib, "dxgi")
#pragma comment(lib, "d3dcompiler")
#pragma comment(lib, "dxguid")
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

void check(HRESULT hr, const char* operation)
{
    if (FAILED(hr))
    {
        std::fprintf(stderr, "%s failed (0x%08lX)\n", operation, hr);
        throw std::runtime_error(operation);
    }
}

struct Shader
{
    std::vector<char> data;
    ComPtr<ID3D11ShaderReflection> reflection;
    D3D11_SHADER_DESC desc{};
    D3D12_SHADER_BYTECODE code() const { return {data.data(), data.size()}; }

    explicit Shader(const fs::path& path, size_t offset = 8)
    {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        auto size = file.tellg();
        if (size < 40 || size > 64 * 1024 * 1024)
            throw std::runtime_error("Unexpected cache size");
        data.resize(static_cast<size_t>(size) - offset); // Cache has two CRCs, raw FXC output has none.
        if (!file.seekg(offset).read(data.data(), data.size()) || std::memcmp(data.data(), "DXBC", 4))
            throw std::runtime_error("Expected OGSR DXBC cache entry");
        check(D3DReflect(data.data(), data.size(), IID_PPV_ARGS(&reflection)), "D3DReflect");
        check(reflection->GetDesc(&desc), "GetDesc");
    }
};

// Fixed per-stage tables with separate sampler heaps. Deliberately independent of NVRHI.
ComPtr<ID3D12RootSignature> makeRoot(ID3D12Device* device)
{
    D3D12_DESCRIPTOR_RANGE ranges[] = {
        {D3D12_DESCRIPTOR_RANGE_TYPE_CBV, 14, 0, 0, 0},
        {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 128, 0, 0, 14},
        {D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 16, 0, 0, 0}};
    D3D12_ROOT_PARAMETER tables[10]{};
    for (UINT i = 0; i < 10; ++i)
    {
        tables[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        tables[i].ShaderVisibility = static_cast<D3D12_SHADER_VISIBILITY>(D3D12_SHADER_VISIBILITY_VERTEX + i / 2);
        tables[i].DescriptorTable = i % 2 ? D3D12_ROOT_DESCRIPTOR_TABLE{1, ranges + 2}
                                          : D3D12_ROOT_DESCRIPTOR_TABLE{2, ranges};
    }
    D3D12_ROOT_SIGNATURE_DESC desc{10, tables, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
    ComPtr<ID3DBlob> bytes, error;
    HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &bytes, &error);
    if (error) std::fprintf(stderr, "%s\n", static_cast<const char*>(error->GetBufferPointer()));
    check(hr, "Serialize root signature");
    ComPtr<ID3D12RootSignature> root;
    check(device->CreateRootSignature(0, bytes->GetBufferPointer(), bytes->GetBufferSize(), IID_PPV_ARGS(&root)), "Root signature");
    return root;
}

using Cache = std::map<std::string, Shader>;
struct Pair { const char* vs; const char* ps; const char* gs = nullptr; const char* tess = nullptr; };

HRESULT probe(ID3D12Device* device, ID3D12RootSignature* root, const Cache& cache, const Pair& pair)
{
    const Shader& vs = cache.at(std::string(pair.vs) + ".vs");
    const Shader& ps = cache.at(std::string(pair.ps) + ".ps");
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
    p.pRootSignature = root;
    p.VS = vs.code();
    p.PS = ps.code();
    if (pair.gs) p.GS = cache.at(std::string(pair.gs) + ".gs").code();
    if (pair.tess)
    {
        p.HS = cache.at(std::string(pair.tess) + ".hs").code();
        p.DS = cache.at(std::string(pair.tess) + ".ds").code();
    }
    // Synthetic input and attachment formats test stage linkage, not OGSR's actual pass state.
    std::vector<D3D12_INPUT_ELEMENT_DESC> input;
    for (UINT i = 0; i < vs.desc.InputParameters; ++i)
    {
        D3D11_SIGNATURE_PARAMETER_DESC a{};
        check(vs.reflection->GetInputParameterDesc(i, &a), "VS input");
        if (a.SystemValueType == D3D_NAME_VERTEX_ID || a.SystemValueType == D3D_NAME_INSTANCE_ID) continue;
        auto format = a.ComponentType == D3D_REGISTER_COMPONENT_UINT32 ? DXGI_FORMAT_R32G32B32A32_UINT :
                      a.ComponentType == D3D_REGISTER_COMPONENT_SINT32 ? DXGI_FORMAT_R32G32B32A32_SINT :
                                                                       DXGI_FORMAT_R32G32B32A32_FLOAT;
        input.push_back({a.SemanticName, a.SemanticIndex, format, 0, UINT(input.size()) * 16,
                         D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
    }
    p.InputLayout = {input.data(), UINT(input.size())};
    for (UINT i = 0; i < ps.desc.OutputParameters; ++i)
    {
        D3D11_SIGNATURE_PARAMETER_DESC a{};
        check(ps.reflection->GetOutputParameterDesc(i, &a), "PS output");
        if (a.SystemValueType == D3D_NAME_TARGET && a.SemanticIndex < 8)
            p.NumRenderTargets = std::max<UINT>(p.NumRenderTargets, a.SemanticIndex + 1);
    }
    for (UINT i = 0; i < p.NumRenderTargets; ++i)
        p.RTVFormats[i] = i == 2 ? DXGI_FORMAT_R16G16_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT;
    p.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    p.DepthStencilState.DepthEnable = TRUE;
    p.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    p.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    p.SampleMask = UINT_MAX;
    p.SampleDesc.Count = 1;
    p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    p.RasterizerState.DepthClipEnable = TRUE;
    p.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    p.PrimitiveTopologyType = pair.tess ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH : D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    ComPtr<ID3D12PipelineState> state;
    return device->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&state));
}

int wmain(int argc, wchar_t** argv) try
{
    const bool validate = argc < 2 || std::wcscmp(argv[argc - 1], L"--no-debug") != 0;
    if (!validate) --argc;
    if (argc != 2 && argc != 4)
        throw std::runtime_error("Usage: dxbc_probe <shaders_cache> [3dss_base.cso deffer_model_bump.cso] [--no-debug]");
    const fs::path dir(argv[1]);
    Cache cache;
    UINT maxB = 0, maxT = 0, maxS = 0, arrays = 0, other = 0;
    for (const auto& entry : fs::recursive_directory_iterator(dir))
    {
        if (!entry.is_regular_file()) continue;
        const auto key = entry.path().parent_path().lexically_relative(dir).generic_string();
        auto [it, inserted] = cache.try_emplace(key, entry.path());
        if (!inserted) throw std::runtime_error("Multiple permutations in one folder. Select one per folder in a scratch copy.");
        const auto& shader = it->second;
        for (UINT i = 0; i < shader.desc.BoundResources; ++i)
        {
            D3D11_SHADER_INPUT_BIND_DESC r{};
            check(shader.reflection->GetResourceBindingDesc(i, &r), "Binding");
            arrays += r.BindCount != 1;
            const UINT end = r.BindPoint + r.BindCount;
            switch (r.Type)
            {
            case D3D_SIT_CBUFFER: maxB = std::max(maxB, end); break;
            case D3D_SIT_TEXTURE: maxT = std::max(maxT, end); break;
            case D3D_SIT_SAMPLER: maxS = std::max(maxS, end); break;
            default: ++other;
            }
        }
    }
    std::printf("Reflected %zu. Max end (exclusive) b/t/s %u/%u/%u. Arrays %u, other %u\n",
                cache.size(), maxB, maxT, maxS, arrays, other);

    if (argc == 4)
    {
        cache.at("3dss_base_0.vs") = Shader(argv[2], 0);
        cache.at("deffer_model_bump(tess_pn,)_0.vs") = Shader(argv[3], 0);
        std::puts("Two VS overrides active");
    }
    ComPtr<ID3D12Debug> debug;
    if (validate)
    {
        check(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)), "Graphics Tools debug layer");
        debug->EnableDebugLayer();
    }
    std::printf("Debug layer %s\n", debug ? "on" : "off");
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> device;
    check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "DXGI");
    check(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)), "WARP");
    check(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)), "D3D12");
    ComPtr<ID3D12InfoQueue> info;
    if (validate) check(device.As(&info), "Info queue");
    auto root = makeRoot(device.Get());
    const Pair pairs[] = {
        {"stub_screen_space", "combine_1"},
        {"stub_screen_space", "combine_distort"},
        {"stub_screen_space", "combine_tonemap"},
        {"stub_screen_space", "combine_2_naa"},
        {"deffer_base_flat", "deffer_base_flat"},
        {"deffer_base_bump", "deffer_base_bump"},
        {"deffer_grass", "deffer_grass"},
        {"deffer_model_bump(tess_pn,)_0", "deffer_base_bump(tess_pn,)", nullptr, "dx11/tess(tess_pn,)"},
        {"3dss_base_0", "3dss_base", "3dss_base"},
        {"3dss_base_0", "3dss_zwrite", "3dss_base"},
        {"3dss_reticle_0", "3dss_reticle", "3dss_reticle"},
    };
    unsigned failed = 0, skipped = 0, errors = 0;
    for (const Pair& pair : pairs)
    {
        try
        {
            HRESULT hr = probe(device.Get(), root.Get(), cache, pair);
            std::printf("%s + %s: 0x%08lX\n", pair.vs, pair.ps, hr);
            failed += FAILED(hr);
        }
        catch (const std::out_of_range&)
        {
            std::printf("Missing shader for %s + %s\n", pair.vs, pair.ps);
            ++skipped;
        }
    }
    if (info)
    {
        for (UINT64 i = 0; i < info->GetNumStoredMessages(); ++i)
        {
            SIZE_T size = 0;
            check(info->GetMessage(i, nullptr, &size), "Message length");
            std::vector<char> bytes(size);
            auto m = reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
            check(info->GetMessage(i, m, &size), "Message");
            errors += m->Severity <= D3D12_MESSAGE_SEVERITY_ERROR;
            if (m->Severity <= D3D12_MESSAGE_SEVERITY_WARNING) std::puts(m->pDescription);
        }
    }
    std::printf("Cases %zu, failed %u, skipped %u\n", std::size(pairs), failed, skipped);
    if (info) std::printf("Debug errors %u\n", errors);
    return failed || skipped || errors ? 1 : 0;
}
catch (const std::exception& e)
{
    std::fprintf(stderr, "%s\n", e.what());
    return 2;
}
