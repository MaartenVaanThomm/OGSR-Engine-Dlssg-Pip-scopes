// r5 fullscreen composition blit (DirectX 12, standalone Windows SDK).
//
// Contract with the caller (r5_device.cpp, per-present path):
//   - `input`  arrives already in D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE.
//   - `output` arrives already in D3D12_RESOURCE_STATE_RENDER_TARGET.
//   - The caller owns every resource barrier, command-list submission,
//     fence/retirement, and the lifetime of `input`/`output`. This file never
//     transitions states, never submits, never waits, and never holds a
//     reference to either texture beyond the recorded calls.
//   - `index` selects the SRV/RTV descriptor slot in [0, 8). The caller
//     guarantees a slot is retired (GPU work finished) before the slot is
//     reused, so descriptors are overwritten in place with no fence here.
//   - Both textures must be single-sampled TEXTURE2D resources with identical
//     width/height and format DXGI_FORMAT_R8G8B8A8_UNORM. The copy is an exact
//     texel copy including alpha: Texture2D.Load at the integer pixel taken
//     from SV_Position, no sampler, no filtering, no format conversion.
//   - Cached device state (root signature, PSO, descriptor heaps) is built
//     once per ID3D12Device and reused across calls. Call
//     r5::resetComposition() on resize/destroy (or device loss) to release it.
//   - No exceptions cross these functions; failures come back as HRESULT.
//   - Single-threaded use only (the present thread serializes calls); there
//     is deliberately no locking on this path.
//
// Build notes: this translation unit is standalone. It uses only the Windows
// SDK (d3d12.h, d3dcompiler.h, WRL) plus C++ standard headers -- no engine
// headers and no precompiled header. Link d3d12.lib and d3dcompiler.lib
// (pragma comments below do that for MSVC consumers).

#include <windows.h>

#include <d3d12.h>
#include <d3dcompiler.h>

#include <wrl/client.h>

#include <cstddef>
#include <cstring>
#include "../../Include/r5_shader.h"

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "d3dcompiler.lib")

namespace r5
{
namespace
{

using Microsoft::WRL::ComPtr;

constexpr UINT kSlots = 8;
constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_R8G8B8A8_UNORM;

// Fullscreen triangle from SV_VertexID; no vertex buffer, no input layout.
// id = 0 -> (-1, +1), id = 1 -> (+3, +1), id = 2 -> (-1, -3): covers the view.
constexpr char kVertexShader[] =
    "struct VSOut { float4 pos : SV_Position; };\n"
    "VSOut main(uint id : SV_VertexID)\n"
    "{\n"
    "    VSOut o;\n"
    "    float2 uv = float2((id << 1) & 2u, id & 2u);\n"
    "    o.pos = float4(uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);\n"
    "    return o;\n"
    "}\n";

// Exact texel copy: integer load at the pixel centre, alpha included.
constexpr char kPixelShader[] =
    "Texture2D<float4> g_src : register(t0);\n"
    "float4 main(float4 pos : SV_Position) : SV_Target\n"
    "{\n"
    "    return g_src.Load(int3(int2(pos.xy), 0));\n"
    "}\n";

// Cached device state. Built once per device by ensure(), torn down by
// resetComposition(). Plain function-local statics: no locks by design,
// the present thread serializes compose()/resetComposition().
ComPtr<ID3D12Device> g_device;
ComPtr<ID3D12RootSignature> g_root;
ComPtr<ID3D12PipelineState> g_pso;
ComPtr<ID3DBlob> g_vs;
ComPtr<ID3DBlob> g_ps;
ComPtr<ID3D12DescriptorHeap> g_srvHeap; // CBV_SRV_UAV, shader-visible, kSlots
ComPtr<ID3D12DescriptorHeap> g_rtvHeap; // RTV, kSlots
UINT g_srvStride = 0;
UINT g_rtvStride = 0;

D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle(ID3D12DescriptorHeap* heap, UINT stride, UINT slot)
{
    D3D12_CPU_DESCRIPTOR_HANDLE h = heap->GetCPUDescriptorHandleForHeapStart();
    h.ptr += static_cast<SIZE_T>(stride) * slot;
    return h;
}

D3D12_GPU_DESCRIPTOR_HANDLE gpuHandle(ID3D12DescriptorHeap* heap, UINT stride, UINT slot)
{
    D3D12_GPU_DESCRIPTOR_HANDLE h = heap->GetGPUDescriptorHandleForHeapStart();
    h.ptr += static_cast<UINT64>(stride) * slot;
    return h;
}

void releaseCache()
{
    g_srvHeap.Reset();
    g_rtvHeap.Reset();
    g_pso.Reset();
    g_root.Reset();
    // Compiled shader blobs are kept: D3DCompile runs once per process and
    // the blobs are reused if a new device is adopted later.
    g_device.Reset();
    g_srvStride = 0;
    g_rtvStride = 0;
}

HRESULT compileOnce()
{
    if (g_vs && g_ps)
        return S_OK;

    ComPtr<ID3DBlob> errors;
    HRESULT hr = r5_shader::compile(kVertexShader, sizeof(kVertexShader) - 1, nullptr, nullptr, nullptr,
        "main", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &g_vs, &errors);
    if (FAILED(hr))
    {
        g_vs.Reset();
        return hr;
    }
    errors.Reset();
    hr = r5_shader::compile(kPixelShader, sizeof(kPixelShader) - 1, nullptr, nullptr, nullptr, "main",
        "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &g_ps, &errors);
    if (FAILED(hr))
    {
        g_ps.Reset();
        return hr;
    }
    return S_OK;
}

// (Re)build the cached state for `device`. Keeps compiled blobs across
// devices; everything else is per-device and recreated on device change.
HRESULT ensure(ID3D12Device* device)
{
    if (g_device.Get() == device && g_root && g_pso && g_srvHeap && g_rtvHeap)
        return S_OK;

    releaseCache();

    HRESULT hr = compileOnce();
    if (FAILED(hr))
        return hr;

    // Root signature: one pixel-visible table with a single t0 SRV.
    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 1;
    range.BaseShaderRegister = 0;
    range.RegisterSpace = 0;
    range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    D3D12_ROOT_PARAMETER param{};
    param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    param.DescriptorTable.NumDescriptorRanges = 1;
    param.DescriptorTable.pDescriptorRanges = &range;
    param.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC rs{};
    rs.NumParameters = 1;
    rs.pParameters = &param;
    rs.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ComPtr<ID3DBlob> rsBlob;
    ComPtr<ID3DBlob> rsErrors;
    hr = D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &rsBlob, &rsErrors);
    if (FAILED(hr))
        return hr;
    hr = device->CreateRootSignature(
        0, rsBlob->GetBufferPointer(), rsBlob->GetBufferSize(), IID_PPV_ARGS(&g_root));
    if (FAILED(hr))
    {
        releaseCache();
        return hr;
    }

    D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
    pso.pRootSignature = g_root.Get();
    pso.VS.pShaderBytecode = g_vs->GetBufferPointer();
    pso.VS.BytecodeLength = g_vs->GetBufferSize();
    pso.PS.pShaderBytecode = g_ps->GetBufferPointer();
    pso.PS.BytecodeLength = g_ps->GetBufferSize();
    pso.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pso.SampleMask = UINT_MAX;
    pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pso.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pso.RasterizerState.DepthClipEnable = TRUE;
    pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pso.NumRenderTargets = 1;
    pso.RTVFormats[0] = kFormat;
    pso.DSVFormat = DXGI_FORMAT_UNKNOWN;
    pso.SampleDesc.Count = 1;
    pso.SampleDesc.Quality = 0;
    hr = r5_shader::graphicsPipeline(device, &pso, IID_PPV_ARGS(&g_pso));
    if (FAILED(hr))
    {
        releaseCache();
        return hr;
    }

    D3D12_DESCRIPTOR_HEAP_DESC heap{};
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap.NumDescriptors = kSlots;
    heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&g_srvHeap));
    if (FAILED(hr))
    {
        releaseCache();
        return hr;
    }
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&g_rtvHeap));
    if (FAILED(hr))
    {
        releaseCache();
        return hr;
    }

    g_srvStride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    g_rtvStride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    if (!g_srvStride || !g_rtvStride)
    {
        releaseCache();
        return E_FAIL;
    }

    g_device = device;
    return S_OK;
}

} // namespace

// Records a fullscreen exact-copy blit of `input` into `output`.
// See the file header for the state/ownership contract.
extern bool yardActive;
extern unsigned yardFrame;
HRESULT yard12(ID3D12Device*, ID3D12GraphicsCommandList*, ID3D12Resource*, UINT, UINT);
void resetYard12();
HRESULT compose(ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* input,
    ID3D12Resource* output, UINT index)
{
    try
    {
        if (!device || !list || (!input && !yardActive) || !output)
            return E_POINTER;
        if (index >= kSlots)
            return E_INVALIDARG;
        // The yard owns every pixel. It consumes no R4 render target.
        if (yardActive)
            return yard12(device, list, output, index, yardFrame % 600);
        if (input == output)
            return E_INVALIDARG; // same subresource as SRV and RTV is undefined

        const D3D12_RESOURCE_DESC in = input->GetDesc();
        const D3D12_RESOURCE_DESC out = output->GetDesc();

        if (in.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
            out.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D)
            return E_INVALIDARG;
        if (!in.Width || !out.Width || !in.Height || !out.Height)
            return E_INVALIDARG;
        if (in.Width != out.Width || in.Height != out.Height)
            return E_INVALIDARG; // exact same-size copy only, no scaling
        if (in.Format != kFormat || out.Format != kFormat)
            return E_INVALIDARG;
        if (in.SampleDesc.Count != 1 || out.SampleDesc.Count != 1 || in.SampleDesc.Quality != 0 ||
            out.SampleDesc.Quality != 0)
            return E_INVALIDARG; // no MSAA resolve path
        if (in.Width > static_cast<UINT64>(LONG_MAX) || in.Height > static_cast<UINT>(LONG_MAX))
            return E_INVALIDARG;

        const HRESULT hr = ensure(device);
        if (FAILED(hr))
            return hr;

        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = kFormat;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MostDetailedMip = 0;
        srv.Texture2D.MipLevels = 1;
        device->CreateShaderResourceView(input, &srv, cpuHandle(g_srvHeap.Get(), g_srvStride, index));

        D3D12_RENDER_TARGET_VIEW_DESC rtv{};
        rtv.Format = kFormat;
        rtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        rtv.Texture2D.MipSlice = 0;
        rtv.Texture2D.PlaneSlice = 0;
        const D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle =
            cpuHandle(g_rtvHeap.Get(), g_rtvStride, index);
        device->CreateRenderTargetView(output, &rtv, rtvHandle);

        const float width = static_cast<float>(out.Width);
        const float height = static_cast<float>(out.Height);
        D3D12_VIEWPORT viewport{};
        viewport.Width = width;
        viewport.Height = height;
        viewport.MaxDepth = 1.0f;
        D3D12_RECT scissor{};
        scissor.right = static_cast<LONG>(out.Width);
        scissor.bottom = static_cast<LONG>(out.Height);

        ID3D12DescriptorHeap* heaps[] = { g_srvHeap.Get() };
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(g_root.Get());
        list->SetPipelineState(g_pso.Get());
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->OMSetRenderTargets(1, &rtvHandle, FALSE, nullptr);
        list->SetGraphicsRootDescriptorTable(0, gpuHandle(g_srvHeap.Get(), g_srvStride, index));
        list->DrawInstanced(3, 1, 0, 0);
        return S_OK;
    }
    catch (...)
    {
        return E_FAIL; // never let an exception cross into the caller
    }
}

// Releases cached device state. Safe to call at any time, including with no
// prior compose() call; never throws.
void resetComposition()
{
    resetYard12();
    try
    {
        releaseCache();
    }
    catch (...)
    {
    }
}

} // namespace r5
