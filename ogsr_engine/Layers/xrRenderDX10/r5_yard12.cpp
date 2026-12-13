// r5 native yard scene pass (DirectX 12, standalone Windows SDK).
//
// Contract with the caller:
//   - `output` arrives already in D3D12_RESOURCE_STATE_RENDER_TARGET and must
//     exit in RENDER_TARGET. It must be a single-sampled TEXTURE2D with
//     format DXGI_FORMAT_R8G8B8A8_UNORM (non-sRGB). The caller owns every
//     barrier on `output`, command-list submission, fence/retirement, and the
//     lifetime of `output`. This file never transitions `output`, never
//     submits, never waits, and never holds a reference to it beyond the
//     recorded calls.
//   - `index` selects the RTV/DSV descriptor slot in [0, 8). The caller
//     guarantees a slot is retired (GPU work finished) before the slot is
//     reused, so descriptors and the per-slot depth buffer are overwritten in
//     place with no fence here.
//   - Scene data comes from the shared "r5_yard.h" header (concurrent worker
//     owns it): yard::Vertex, yard::Mesh, yard::build(), yard::camera()
//     and yard::shader[].
//   - Cached device state (root signature, PSO, descriptor heaps, geometry
//     buffers plus their staging uploads, per-slot depth buffers) is built on
//     first use and reused across calls. Call r5::resetYard12() after the GPU
//     is drained to release it.
//   - No exceptions cross these functions; failures come back as HRESULT and
//     fail closed (nothing is drawn on failure).
//   - Single-threaded use only; there is deliberately no locking on this path.
//
// Build notes: this translation unit is standalone. It uses only the Windows
// SDK (d3d12.h, d3dcompiler.h, WRL) plus C++ standard headers and the shared
// "r5_yard.h" -- no engine headers and no precompiled header. Link d3d12.lib
// and d3dcompiler.lib (pragma comments below do that for MSVC consumers).

#include <windows.h>

#include <d3d12.h>
#include <d3dcompiler.h>

#include <wrl/client.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "r5_yard.h"

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "d3dcompiler.lib")

namespace r5
{
namespace
{

using Microsoft::WRL::ComPtr;

constexpr UINT kSlots = 8;
constexpr DXGI_FORMAT kRTFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr DXGI_FORMAT kDSFormat = DXGI_FORMAT_D32_FLOAT;
constexpr float kClearColour[4] = { 0.65f, 0.73f, 0.78f, 1.0f };

static_assert(sizeof(yard::Vertex) == 36);
static_assert(offsetof(yard::Vertex, position) == 0);
static_assert(offsetof(yard::Vertex, normal) == 12);
static_assert(offsetof(yard::Vertex, colour) == 24);

// Cached device state. Built on first use by ensure(), torn down by
// resetYard12(). Plain namespace-scope state: no locks by design, the caller
// serializes yard12()/resetYard12().
ComPtr<ID3D12Device> g_device;
ComPtr<ID3D12RootSignature> g_root;
ComPtr<ID3D12PipelineState> g_pso;
ComPtr<ID3DBlob> g_vs;
ComPtr<ID3DBlob> g_ps;
ComPtr<ID3D12DescriptorHeap> g_rtvHeap; // RTV, kSlots
ComPtr<ID3D12DescriptorHeap> g_dsvHeap; // DSV, kSlots
UINT g_rtvStride = 0;
UINT g_dsvStride = 0;
ComPtr<ID3D12Resource> g_vb; // DEFAULT heap, VERTEX_AND_CONSTANT_BUFFER
ComPtr<ID3D12Resource> g_vbUpload; // UPLOAD heap, retained until reset
ComPtr<ID3D12Resource> g_ib; // DEFAULT heap, INDEX_BUFFER
ComPtr<ID3D12Resource> g_ibUpload; // UPLOAD heap, retained until reset
D3D12_VERTEX_BUFFER_VIEW g_vbView{};
D3D12_INDEX_BUFFER_VIEW g_ibView{};
UINT g_indexCount = 0;
ComPtr<ID3D12Resource> g_depth[kSlots]; // DEFAULT heap, DEPTH_WRITE
UINT64 g_depthW[kSlots] = {};
UINT g_depthH[kSlots] = {};

D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle(ID3D12DescriptorHeap* heap, UINT stride, UINT slot)
{
    D3D12_CPU_DESCRIPTOR_HANDLE h = heap->GetCPUDescriptorHandleForHeapStart();
    h.ptr += static_cast<SIZE_T>(stride) * slot;
    return h;
}

// Releases per-device state but keeps compiled shader blobs: they are
// device-independent and reused if a new device is adopted later.
void releaseForDevice()
{
    for (UINT i = 0; i < kSlots; ++i)
    {
        g_depth[i].Reset();
        g_depthW[i] = 0;
        g_depthH[i] = 0;
    }
    g_ibUpload.Reset();
    g_ib.Reset();
    g_vbUpload.Reset();
    g_vb.Reset();
    g_indexCount = 0;
    g_vbView = {};
    g_ibView = {};
    g_dsvHeap.Reset();
    g_rtvHeap.Reset();
    g_pso.Reset();
    g_root.Reset();
    g_device.Reset();
    g_rtvStride = 0;
    g_dsvStride = 0;
}

void releaseEverything()
{
    releaseForDevice();
    g_ps.Reset();
    g_vs.Reset();
}

HRESULT compileOnce()
{
    if (g_vs && g_ps)
        return S_OK;

    const char* src = yard::shader;
    const SIZE_T len = std::strlen(src);
    if (!len)
        return E_FAIL;

    ComPtr<ID3DBlob> errors;
    HRESULT hr = D3DCompile(src, len, nullptr, nullptr, nullptr, "VSMain", "vs_5_0",
        D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &g_vs, &errors);
    if (FAILED(hr))
    {
        g_vs.Reset();
        return hr;
    }
    errors.Reset();
    hr = D3DCompile(src, len, nullptr, nullptr, nullptr, "PSMain", "ps_5_0",
        D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &g_ps, &errors);
    if (FAILED(hr))
    {
        g_ps.Reset();
        return hr;
    }
    return S_OK;
}

HRESULT ensureRootAndPso(ID3D12Device* device)
{
    if (g_root && g_pso)
        return S_OK;

    // Root signature: 16 vertex-visible root constants (cbuffer b0, vp only).
    // No textures, samplers or other bindings.
    D3D12_ROOT_PARAMETER param{};
    param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    param.Constants.Num32BitValues = 16;
    param.Constants.ShaderRegister = 0;
    param.Constants.RegisterSpace = 0;
    param.ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;

    D3D12_ROOT_SIGNATURE_DESC rs{};
    rs.NumParameters = 1;
    rs.pParameters = &param;
    rs.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
        D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
        D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
        D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS |
        D3D12_ROOT_SIGNATURE_FLAG_DENY_PIXEL_SHADER_ROOT_ACCESS;

    ComPtr<ID3DBlob> rsBlob;
    ComPtr<ID3DBlob> rsErrors;
    HRESULT hr =
        D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &rsBlob, &rsErrors);
    if (FAILED(hr))
        return hr;
    hr = device->CreateRootSignature(
        0, rsBlob->GetBufferPointer(), rsBlob->GetBufferSize(), IID_PPV_ARGS(&g_root));
    if (FAILED(hr))
    {
        g_root.Reset();
        return hr;
    }

    static const D3D12_INPUT_ELEMENT_DESC layout[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };

    D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
    pso.pRootSignature = g_root.Get();
    pso.VS.pShaderBytecode = g_vs->GetBufferPointer();
    pso.VS.BytecodeLength = g_vs->GetBufferSize();
    pso.PS.pShaderBytecode = g_ps->GetBufferPointer();
    pso.PS.BytecodeLength = g_ps->GetBufferSize();
    pso.InputLayout.pInputElementDescs = layout;
    pso.InputLayout.NumElements = 3;
    // No blending: default (disabled) blend state, write all channels.
    pso.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pso.SampleMask = UINT_MAX;
    pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pso.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pso.RasterizerState.DepthClipEnable = TRUE;
    pso.DepthStencilState.DepthEnable = TRUE;
    pso.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    pso.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    pso.DepthStencilState.StencilEnable = FALSE;
    pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pso.NumRenderTargets = 1;
    pso.RTVFormats[0] = kRTFormat;
    pso.DSVFormat = kDSFormat;
    pso.SampleDesc.Count = 1;
    pso.SampleDesc.Quality = 0;
    hr = device->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&g_pso));
    if (FAILED(hr))
    {
        g_pso.Reset();
        return hr;
    }
    return S_OK;
}

HRESULT ensureHeaps(ID3D12Device* device)
{
    if (g_rtvHeap && g_dsvHeap)
        return S_OK;

    D3D12_DESCRIPTOR_HEAP_DESC heap{};
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    heap.NumDescriptors = kSlots;
    heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    HRESULT hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&g_rtvHeap));
    if (FAILED(hr))
    {
        g_rtvHeap.Reset();
        return hr;
    }
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&g_dsvHeap));
    if (FAILED(hr))
    {
        g_dsvHeap.Reset();
        return hr;
    }

    g_rtvStride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    g_dsvStride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    if (!g_rtvStride || !g_dsvStride)
        return E_FAIL;
    return S_OK;
}

HRESULT createBuffer(ID3D12Device* device, UINT64 size, D3D12_HEAP_TYPE heapType,
    D3D12_RESOURCE_STATES state, ID3D12Resource** out)
{
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = heapType;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = size;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return device->CreateCommittedResource(
        &heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(out));
}

// Builds the geometry buffers on first use and records the staging upload
// into `list`. The upload heaps stay cached until resetYard12 so no lifetime
// tracking against the GPU is needed here.
HRESULT ensureGeometry(ID3D12Device* device, ID3D12GraphicsCommandList* list)
{
    if (g_vb && g_ib)
        return S_OK;

    const yard::Mesh mesh = yard::build();
    if (mesh.vertices.empty() || mesh.indices.empty() || mesh.indices.size() % 3 != 0)
        return E_FAIL;
    const UINT64 vbSize = static_cast<UINT64>(mesh.vertices.size()) * sizeof(yard::Vertex);
    const UINT64 ibSize = static_cast<UINT64>(mesh.indices.size()) * sizeof(std::uint32_t);
    if (!vbSize || !ibSize || vbSize > UINT32_MAX || ibSize > UINT32_MAX ||
        mesh.indices.size() > UINT32_MAX)
        return E_FAIL;

    ComPtr<ID3D12Resource> vb;
    HRESULT hr = createBuffer(device, vbSize, D3D12_HEAP_TYPE_DEFAULT,
        D3D12_RESOURCE_STATE_COPY_DEST, &vb);
    if (FAILED(hr))
        return hr;
    ComPtr<ID3D12Resource> vbUp;
    hr = createBuffer(
        device, vbSize, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, &vbUp);
    if (FAILED(hr))
        return hr;
    ComPtr<ID3D12Resource> ib;
    hr = createBuffer(device, ibSize, D3D12_HEAP_TYPE_DEFAULT,
        D3D12_RESOURCE_STATE_COPY_DEST, &ib);
    if (FAILED(hr))
        return hr;
    ComPtr<ID3D12Resource> ibUp;
    hr = createBuffer(
        device, ibSize, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, &ibUp);
    if (FAILED(hr))
        return hr;

    void* mapped = nullptr;
    hr = vbUp->Map(0, nullptr, &mapped);
    if (FAILED(hr))
        return hr;
    std::memcpy(mapped, mesh.vertices.data(), static_cast<size_t>(vbSize));
    vbUp->Unmap(0, nullptr);
    mapped = nullptr;
    hr = ibUp->Map(0, nullptr, &mapped);
    if (FAILED(hr))
        return hr;
    std::memcpy(mapped, mesh.indices.data(), static_cast<size_t>(ibSize));
    ibUp->Unmap(0, nullptr);

    list->CopyBufferRegion(vb.Get(), 0, vbUp.Get(), 0, vbSize);
    list->CopyBufferRegion(ib.Get(), 0, ibUp.Get(), 0, ibSize);

    D3D12_RESOURCE_BARRIER barriers[2]{};
    for (int i = 0; i < 2; ++i)
    {
        barriers[i].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barriers[i].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barriers[i].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    }
    barriers[0].Transition.pResource = vb.Get();
    barriers[0].Transition.StateAfter = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
    barriers[1].Transition.pResource = ib.Get();
    barriers[1].Transition.StateAfter = D3D12_RESOURCE_STATE_INDEX_BUFFER;
    list->ResourceBarrier(2, barriers);

    g_vbView.BufferLocation = vb->GetGPUVirtualAddress();
    g_vbView.SizeInBytes = static_cast<UINT>(vbSize);
    g_vbView.StrideInBytes = sizeof(yard::Vertex);
    g_ibView.BufferLocation = ib->GetGPUVirtualAddress();
    g_ibView.SizeInBytes = static_cast<UINT>(ibSize);
    g_ibView.Format = DXGI_FORMAT_R32_UINT;
    g_indexCount = static_cast<UINT>(mesh.indices.size());

    g_vb = vb;
    g_vbUpload = vbUp;
    g_ib = ib;
    g_ibUpload = ibUp;
    return S_OK;
}

// Per-slot depth buffer in D3D12_RESOURCE_STATE_DEPTH_WRITE. Recreated lazily
// when the output extent changes; replacing slot `index` is safe because the
// caller retires the slot before reuse.
HRESULT ensureDepth(ID3D12Device* device, UINT index, UINT64 width, UINT height)
{
    if (g_depth[index] && g_depthW[index] == width && g_depthH[index] == height)
        return S_OK;
    g_depth[index].Reset();

    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = width;
    desc.Height = height;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = kDSFormat;
    desc.SampleDesc.Count = 1;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12_CLEAR_VALUE clear{};
    clear.Format = kDSFormat;
    clear.DepthStencil.Depth = 1.0f;
    clear.DepthStencil.Stencil = 0;

    HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
        D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear, IID_PPV_ARGS(&g_depth[index]));
    if (FAILED(hr))
    {
        g_depth[index].Reset();
        return hr;
    }

    D3D12_DEPTH_STENCIL_VIEW_DESC dsv{};
    dsv.Format = kDSFormat;
    dsv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    dsv.Flags = D3D12_DSV_FLAG_NONE;
    dsv.Texture2D.MipSlice = 0;
    device->CreateDepthStencilView(
        g_depth[index].Get(), &dsv, cpuHandle(g_dsvHeap.Get(), g_dsvStride, index));

    g_depthW[index] = width;
    g_depthH[index] = height;
    return S_OK;
}

// (Re)builds cached state for `device` and the current output extent.
// Keeps compiled blobs across devices; everything else is per-device.
HRESULT ensure(ID3D12Device* device, ID3D12GraphicsCommandList* list, UINT index, UINT64 width,
    UINT height)
{
    if (g_device.Get() != device)
        releaseForDevice();

    HRESULT hr = compileOnce();
    if (FAILED(hr))
        return hr;
    hr = ensureRootAndPso(device);
    if (FAILED(hr))
    {
        releaseForDevice();
        return hr;
    }
    hr = ensureHeaps(device);
    if (FAILED(hr))
    {
        releaseForDevice();
        return hr;
    }
    hr = ensureGeometry(device, list);
    if (FAILED(hr))
    {
        releaseForDevice();
        return hr;
    }
    hr = ensureDepth(device, index, width, height);
    if (FAILED(hr))
    {
        releaseForDevice();
        return hr;
    }

    g_device = device;
    return S_OK;
}

} // namespace

// Draws the whole yard scene directly into `output` (already RENDER_TARGET).
// See the file header for the state/ownership contract.
HRESULT yard12(ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* output,
    UINT index, UINT frame)
{
    try
    {
        if (!device || !list || !output)
            return E_POINTER;
        if (index >= kSlots)
            return E_INVALIDARG;

        const D3D12_RESOURCE_DESC out = output->GetDesc();
        if (out.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D)
            return E_INVALIDARG;
        if (!out.Width || !out.Height)
            return E_INVALIDARG;
        if (out.Format != kRTFormat)
            return E_INVALIDARG;
        if (out.SampleDesc.Count != 1 || out.SampleDesc.Quality != 0)
            return E_INVALIDARG;
        if (out.Width > static_cast<UINT64>(LONG_MAX) || out.Height > static_cast<UINT>(LONG_MAX))
            return E_INVALIDARG;

        const UINT width = static_cast<UINT>(out.Width);
        const UINT height = out.Height;

        HRESULT hr = ensure(device, list, index, out.Width, height);
        if (FAILED(hr))
            return hr;

        D3D12_RENDER_TARGET_VIEW_DESC rtv{};
        rtv.Format = kRTFormat;
        rtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        rtv.Texture2D.MipSlice = 0;
        rtv.Texture2D.PlaneSlice = 0;
        const D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle =
            cpuHandle(g_rtvHeap.Get(), g_rtvStride, index);
        device->CreateRenderTargetView(output, &rtv, rtvHandle);
        const D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle =
            cpuHandle(g_dsvHeap.Get(), g_dsvStride, index);

        const float aspect = static_cast<float>(width) / static_cast<float>(height);
        const std::array<float, 16> vp = yard::camera(frame, aspect);

        D3D12_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(width);
        viewport.Height = static_cast<float>(height);
        viewport.MaxDepth = 1.0f;
        D3D12_RECT scissor{};
        scissor.right = static_cast<LONG>(width);
        scissor.bottom = static_cast<LONG>(height);

        list->OMSetRenderTargets(1, &rtvHandle, FALSE, &dsvHandle);
        list->ClearRenderTargetView(rtvHandle, kClearColour, 0, nullptr);
        list->ClearDepthStencilView(
            dsvHandle, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
        list->SetGraphicsRootSignature(g_root.Get());
        list->SetPipelineState(g_pso.Get());
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->IASetVertexBuffers(0, 1, &g_vbView);
        list->IASetIndexBuffer(&g_ibView);
        list->SetGraphicsRoot32BitConstants(0, 16, vp.data(), 0);
        list->DrawIndexedInstanced(g_indexCount, 1, 0, 0, 0);
        return S_OK;
    }
    catch (...)
    {
        return E_FAIL; // never let an exception cross into the caller
    }
}

// Releases cached device state. Safe to call at any time, including with no
// prior yard12() call; never throws. Call only after the GPU is drained.
void resetYard12()
{
    try
    {
        releaseEverything();
    }
    catch (...)
    {
    }
}

} // namespace r5
