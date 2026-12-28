#pragma once

#include "r5_native_arena.h"
#include "../../Include/level_scope_depth.h"
#include "../../Include/level_scope_depth_shader.h"

#include <d3dcompiler.h>

#include <cstddef>
#include <iterator>

#include "r5_native_fail.h"

namespace r5::native
{
class ScopeDepthPass
{
public:
    enum class Mode { Restore, Prime, RestoreHud };
    explicit ScopeDepthPass(Mode mode = Mode::Restore) : mode_(mode) {}

    using Texture = Microsoft::WRL::ComPtr<ID3D12Resource>;

    static bool enabled()
    {
        static const bool enabled = [] {
            wchar_t value[2]{};
            return GetEnvironmentVariableW(L"OGSR_N8_SCOPE_DEPTH", value, 2) != 1 || value[0] != L'0';
        }();
        return enabled;
    }

    // The target belongs to the retired main-view slot. Both textures
    // return to their starting states, with the OM unbound.
    static HRESULT snapshot(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        ID3D12Resource* liveDepth, Texture& worldDepth)
    {
        const auto desc = liveDepth->GetDesc();
        if (desc.Format != DXGI_FORMAT_R32_TYPELESS || desc.SampleDesc.Count != 1)
            return R5_UNEXPECTED;
        if (!worldDepth)
        {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            heap.CreationNodeMask = heap.VisibleNodeMask = 1;
            const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
                &desc, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr,
                IID_PPV_ARGS(worldDepth.GetAddressOf()));
            if (FAILED(hr))
                return hr;
        }

        list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
        D3D12_RESOURCE_BARRIER barriers[2]{};
        barriers[0].Type = barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barriers[0].Transition = {liveDepth, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
            D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE};
        barriers[1].Transition = {worldDepth.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST};
        list->ResourceBarrier(2, barriers);
        list->CopyResource(worldDepth.Get(), liveDepth);
        for (auto& barrier : barriers)
            std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list->ResourceBarrier(2, barriers);
        return S_OK;
    }

    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        FrameArena& arena, ID3D12Resource* worldDepth, D3D12_CPU_DESCRIPTOR_HANDLE dsv,
        const D3D12_VIEWPORT& viewport, const D3D12_RECT& scissor,
        const std::vector<level_scope_depth::Vertex>& vertices, ID3D12Resource* hudIds = nullptr)
    {
        using Vertex = level_scope_depth::Vertex;
        const bool guarded = mode_ == Mode::RestoreHud;
        if (guarded && (!hudIds || hudIds->GetDesc().Format != DXGI_FORMAT_R32_UINT))
            return E_INVALIDARG;
        HRESULT hr = ensurePipeline(device);
        if (FAILED(hr))
            return hr;

        // The validated stream bounds the vertex count and byte size to UINT.
        const auto bytes = static_cast<UINT>(vertices.size() * sizeof(Vertex));
        UploadSlice upload{};
        hr = arena.upload(bytes, alignof(Vertex), upload);
        if (FAILED(hr))
            return hr;
        std::memcpy(upload.cpu, vertices.data(), bytes);
        // Allocate the frame-arena descriptors before changing any resource
        // state. The arena keeps them alive through this submission's fence.
        Table table{};
        if (mode_ != Mode::Prime)
        {
            hr = arena.table(guarded ? 2 : 1, table);
            if (FAILED(hr))
                return hr;
            D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
            srv.Format = DXGI_FORMAT_R32_FLOAT;
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srv.Texture2D.MipLevels = 1;
            device->CreateShaderResourceView(worldDepth, &srv, table.cpu);
            if (guarded)
            {
                srv.Format = DXGI_FORMAT_R32_UINT;
                device->CreateShaderResourceView(hudIds, &srv, {table.cpu.ptr + table.stride});
            }
        }

        const D3D12_VERTEX_BUFFER_VIEW vb{upload.gpu, bytes, static_cast<UINT>(sizeof(Vertex))};
        list->OMSetRenderTargets(0, nullptr, FALSE, &dsv);
        D3D12_RESOURCE_BARRIER idBarrier{};
        if (guarded)
        {
            idBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            idBarrier.Transition = {hudIds, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
            list->ResourceBarrier(1, &idBarrier);
        }
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->SetPipelineState(pso_.Get());
        list->SetGraphicsRootSignature(root_.Get());
        if (mode_ != Mode::Prime)
        {
            list->SetDescriptorHeaps(1, &table.heap);
            list->SetGraphicsRootDescriptorTable(0, table.gpu);
        }
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->IASetVertexBuffers(0, 1, &vb);
        list->DrawInstanced(static_cast<UINT>(vertices.size()), 1, 0, 0);
        if (guarded)
        {
            std::swap(idBarrier.Transition.StateBefore, idBarrier.Transition.StateAfter);
            list->ResourceBarrier(1, &idBarrier);
        }
        return S_OK;
    }

    void reset()
    {
        pso_.Reset();
        root_.Reset();
    }

private:
    HRESULT ensurePipeline(ID3D12Device* device)
    {
        if (pso_)
            return S_OK;

        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,
            mode_ == Mode::RestoreHud ? 2u : 1u, 0, 0, 0};
        D3D12_ROOT_PARAMETER param{};
        param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        param.DescriptorTable = {1, &range};
        param.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC signature{};
        if (mode_ != Mode::Prime)
        {
            signature.NumParameters = 1;
            signature.pParameters = &param;
        }
        signature.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        Microsoft::WRL::ComPtr<ID3DBlob> blob;
        HRESULT hr = D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1,
            blob.GetAddressOf(), nullptr);
        if (FAILED(hr))
            return hr;
        Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
        hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
            IID_PPV_ARGS(root.GetAddressOf()));
        if (FAILED(hr))
            return hr;

        using level_scope_depth_shader::source;
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        Microsoft::WRL::ComPtr<ID3DBlob> vs, ps;
        hr = D3DCompile(source, sizeof(source) - 1, "level_scope_depth_shader.h", nullptr, nullptr,
            "VSMain", "vs_5_0", flags, 0, vs.GetAddressOf(), nullptr);
        if (FAILED(hr))
            return hr;
        const char* psEntry = mode_ == Mode::Prime ? "PSPrime" :
            mode_ == Mode::RestoreHud ? "PSRestoreHud" : "PSMain";
        hr = D3DCompile(source, sizeof(source) - 1, "level_scope_depth_shader.h", nullptr, nullptr,
            psEntry, "ps_5_0", flags, 0, ps.GetAddressOf(), nullptr);
        if (FAILED(hr))
            return hr;

        using Vertex = level_scope_depth::Vertex;
        constexpr D3D12_INPUT_ELEMENT_DESC layout[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Vertex, clip),
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, uv),
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 1, DXGI_FORMAT_R32_UINT, 0, offsetof(Vertex, flags),
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}
        };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root.Get();
        desc.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        desc.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        desc.InputLayout = {layout, static_cast<UINT>(std::size(layout))};
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = TRUE;
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        // E[0] tests and writes HUD depth. The HUD-aware E[1] shader uses
        // the winning HUD ID to reproduce the stencil exclusion.
        desc.DepthStencilState.DepthFunc = mode_ == Mode::Prime ?
            D3D12_COMPARISON_FUNC_LESS_EQUAL : D3D12_COMPARISON_FUNC_ALWAYS;
        desc.DepthStencilState.FrontFace = desc.DepthStencilState.BackFace = {
            D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP,
            D3D12_COMPARISON_FUNC_ALWAYS};
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 0;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(pso_.GetAddressOf()));
        if (SUCCEEDED(hr))
            root_ = std::move(root);
        return hr;
    }

    Mode mode_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_;
};
} // namespace r5::native
