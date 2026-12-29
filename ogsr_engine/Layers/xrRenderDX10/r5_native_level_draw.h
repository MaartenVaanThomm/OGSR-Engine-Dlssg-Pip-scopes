#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "../../Include/level_view.h"
#include "level_diagnostic_shader.h"
#include "r5_level_draw.h"
#include "r5_native_arena.h"
#include "r5_native_level.h"
#include "r5_native_pipeline.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

class LevelDiagnostic
{
public:
    static constexpr UINT kMaxViewDimension = 16384;
    static constexpr UINT64 kMaxViewPixels = 33554432;
    static constexpr UINT64 kMaxViewReadbackBytes = 256ull * 1024ull * 1024ull;
    static constexpr std::size_t kMaxDrawsPerView = 4096;

    LevelDiagnostic() = default;
    LevelDiagnostic(const LevelDiagnostic&) = delete;
    LevelDiagnostic& operator=(const LevelDiagnostic&) = delete;

    HRESULT enqueue(const level_view::View& view, const r5::LevelDrawOptions& options = {})
    {
        if (done_)
            return HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (pendingFence_ != 0 || recording_ || resourcesReady_)
            return R5_UNEXPECTED;
        HRESULT hr = validateView(view);
        if (FAILED(hr))
            return poison(hr);
        hr = validateOptions(view, options);
        if (FAILED(hr))
            return poison(hr);
        if (views_.empty())
        {
            try
            {
                views_.push_back(view);
            }
            catch (...)
            {
                return poison(E_OUTOFMEMORY);
            }
            options_ = options;
            return S_OK;
        }
        if (views_.size() != 1)
            return poison(R5_UNEXPECTED);
        const level_view::View& first = views_.front();
        if (first.pip == view.pip || first.frame != view.frame || first.play != view.play ||
            first.width != view.width || first.height != view.height ||
            first.directory != view.directory ||
            options_.fault.kind != options.fault.kind ||
            options_.fault.omitOrdinal != options.fault.omitOrdinal)
        {
            return poison(E_INVALIDARG);
        }
        try
        {
            views_.push_back(view);
        }
        catch (...)
        {
            return poison(E_OUTOFMEMORY);
        }
        return S_OK;
    }

    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list, FrameArena* arena)
    {
        if (done_)
            return S_OK;
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (pendingFence_ != 0)
            return S_OK;
        if (views_.empty())
            return S_OK;
        if (views_.size() != 2 || recording_ || resourcesReady_ || pendingFence_ != 0)
            return poison(R5_UNEXPECTED);
        if (device == nullptr || list == nullptr || arena == nullptr)
            return poison(E_POINTER);

        recording_ = true;
        HRESULT hr = ensurePipeline(device);
        if (FAILED(hr))
            return poison(hr);
        hr = createTargets(device);
        if (FAILED(hr))
            return poison(hr);

        list->SetGraphicsRootSignature(cache_->root());
        list->SetPipelineState(pso_);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        for (std::size_t i = 0; i < views_.size(); ++i)
        {
            hr = recordView(list, arena, i);
            if (FAILED(hr))
                return poison(hr);
        }
        hr = copyTargets(list);
        if (FAILED(hr))
            return poison(hr);
        resourcesReady_ = true;
        return S_OK;
    }

    HRESULT commit(UINT64 signalled)
    {
        if (done_ || pendingFence_ != 0)
            return S_OK;
        if (!recording_ && !resourcesReady_ && views_.empty())
            return S_OK;
        if (!recording_ || !resourcesReady_ || pendingFence_ != 0 ||
            signalled == 0 || signalled == UINT64_MAX)
        {
            return poison(E_INVALIDARG);
        }
        pendingFence_ = signalled;
        recording_ = false;
        return S_OK;
    }

    void abandon()
    {
        if (done_ || pendingFence_ != 0)
            return;
        if (recording_ || resourcesReady_)
            poison(E_ABORT);
    }

    HRESULT poison(HRESULT hr)
    {
        if (FAILED(hr) && SUCCEEDED(brokenHr_))
            brokenHr_ = hr;
        return hr;
    }

    HRESULT collect(UINT64 completed)
    {
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (pendingFence_ == 0)
            return S_OK;
        if (completed == UINT64_MAX)
            return poisonResult(DXGI_ERROR_DEVICE_REMOVED);
        if (completed < pendingFence_)
            return S_OK;
        HRESULT hr = writeOutputs();
        if (FAILED(hr))
            return poisonResult(hr);
        pendingFence_ = 0;
        recording_ = false;
        resourcesReady_ = false;
        views_.clear();
        resetResources();
        done_ = true;
        return S_OK;
    }

    HRESULT drain(UINT64 completed)
    {
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (done_)
            return S_OK;
        if (pendingFence_ == 0 && !views_.empty())
            return poison(R5_UNEXPECTED);
        return collect(completed);
    }

    void reset()
    {
        resetResources();
        views_.clear();
        options_ = r5::LevelDrawOptions{};
        pendingFence_ = 0;
        recording_ = false;
        resourcesReady_ = false;
        done_ = false;
        brokenHr_ = S_OK;
    }

    HRESULT failure() const { return brokenHr_; }

private:
    struct Target
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> id;
        Microsoft::WRL::ComPtr<ID3D12Resource> color;
        Microsoft::WRL::ComPtr<ID3D12Resource> depth;
        Microsoft::WRL::ComPtr<ID3D12Resource> idReadback;
        Microsoft::WRL::ComPtr<ID3D12Resource> colorReadback;
        Microsoft::WRL::ComPtr<ID3D12Resource> depthReadback;
        BYTE* idCpu = nullptr;
        BYTE* colorCpu = nullptr;
        BYTE* depthCpu = nullptr;
        D3D12_SUBRESOURCE_FOOTPRINT idFootprint{};
        D3D12_SUBRESOURCE_FOOTPRINT colorFootprint{};
        D3D12_SUBRESOURCE_FOOTPRINT depthFootprint{};
        UINT idRows = 0;
        UINT colorRows = 0;
        UINT depthRows = 0;
        UINT64 idBytes = 0;
        UINT64 colorBytes = 0;
        UINT64 depthBytes = 0;
        std::vector<level_view::Draw> issued;
    };

    struct Constants
    {
        float viewProjection[16];
        std::uint32_t visual;
        std::uint32_t material;
        std::uint32_t pad0;
        std::uint32_t pad1;
    };
    static_assert(sizeof(Constants) == 80);

    static HRESULT validateView(const level_view::View& view) noexcept
    {
        if (view.width == 0 || view.height == 0 || view.width > kMaxViewDimension ||
            view.height > kMaxViewDimension || view.directory.empty() ||
            view.draws.empty() || view.draws.size() > kMaxDrawsPerView)
        {
            return E_INVALIDARG;
        }
        const UINT64 pixels = static_cast<UINT64>(view.width) * view.height;
        if (pixels > kMaxViewPixels)
            return E_INVALIDARG;
        for (float value : view.viewProjection)
            if (!std::isfinite(value))
                return E_INVALIDARG;
        for (const level_view::Draw& draw : view.draws)
        {
            if (draw.stride < 12 || draw.stride > 2048 ||
                draw.vertexCount == 0 || draw.indexCount == 0 || draw.indexCount % 3 != 0 ||
                draw.baseVertex > static_cast<std::uint32_t>(INT_MAX) ||
                draw.baseVertex > std::numeric_limits<std::uint32_t>::max() - draw.vertexCount ||
                draw.firstIndex > std::numeric_limits<std::uint32_t>::max() - draw.indexCount)
            {
                return E_INVALIDARG;
            }
        }
        return S_OK;
    }

    static HRESULT validateOptions(
        const level_view::View& view, const r5::LevelDrawOptions& options) noexcept
    {
        switch (options.fault.kind)
        {
        case r5::LevelDrawFaultKind::None:
        case r5::LevelDrawFaultKind::Shift:
            return options.fault.omitOrdinal == 0 ? S_OK : E_INVALIDARG;
        case r5::LevelDrawFaultKind::Omit:
            if (!view.pip)
            {
                std::size_t matches = 0;
                for (const level_view::Draw& draw : view.draws)
                {
                    if (draw.ordinal == options.fault.omitOrdinal)
                        ++matches;
                }
                if (matches != 1)
                    return E_INVALIDARG;
            }
            return S_OK;
        default:
            return E_INVALIDARG;
        }
    }

    HRESULT ensurePipeline(ID3D12Device* device)
    {
        if (cache_)
            return R5_UNEXPECTED;
        constexpr UINT flags =
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = r5_shader::compile(level_diag::source, sizeof(level_diag::source) - 1,
            "level_diagnostic_shader.h", nullptr, nullptr, "VSMain", "vs_5_0",
            flags, 0, &vs_, &errors);
        if (FAILED(hr) || !vs_ || vs_->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = r5_shader::compile(level_diag::source, sizeof(level_diag::source) - 1,
            "level_diagnostic_shader.h", nullptr, nullptr, "PSMain", "ps_5_0",
            flags, 0, &ps_, &errors);
        if (FAILED(hr) || !ps_ || ps_->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;

        try
        {
            cache_.reset(new PipelineCache());
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        hr = cache_->init(device, 1);
        if (FAILED(hr))
            return hr;

        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        fillPipelineDesc(desc);
        const std::vector<ShaderBinding> vsBindings = {
            { "LevelConstants", D3D_SIT_CBUFFER, 0, 1, 0,
                static_cast<UINT>(sizeof(Constants)) },
        };
        const std::vector<ShaderBinding> psBindings;
        hr = cache_->get(desc, vsBindings, psBindings, &pso_);
        if (FAILED(hr) || pso_ == nullptr)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    void fillPipelineDesc(D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) const
    {
        static const D3D12_INPUT_ELEMENT_DESC input[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };
        desc.pRootSignature = cache_->root();
        desc.VS.pShaderBytecode = vs_->GetBufferPointer();
        desc.VS.BytecodeLength = vs_->GetBufferSize();
        desc.PS.pShaderBytecode = ps_->GetBufferPointer();
        desc.PS.BytecodeLength = ps_->GetBufferSize();
        desc.InputLayout.pInputElementDescs = input;
        desc.InputLayout.NumElements = 1;
        desc.BlendState.IndependentBlendEnable = FALSE;
        for (auto& target : desc.BlendState.RenderTarget)
        {
            target.BlendEnable = FALSE;
            target.LogicOpEnable = FALSE;
            target.SrcBlend = D3D12_BLEND_ONE;
            target.DestBlend = D3D12_BLEND_ZERO;
            target.BlendOp = D3D12_BLEND_OP_ADD;
            target.SrcBlendAlpha = D3D12_BLEND_ONE;
            target.DestBlendAlpha = D3D12_BLEND_ZERO;
            target.BlendOpAlpha = D3D12_BLEND_OP_ADD;
            target.LogicOp = D3D12_LOGIC_OP_NOOP;
            target.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        }
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = TRUE;
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
        desc.DepthStencilState.StencilEnable = FALSE;
        desc.DepthStencilState.StencilReadMask = D3D12_DEFAULT_STENCIL_READ_MASK;
        desc.DepthStencilState.StencilWriteMask = D3D12_DEFAULT_STENCIL_WRITE_MASK;
        for (D3D12_DEPTH_STENCILOP_DESC* face : {
                &desc.DepthStencilState.FrontFace, &desc.DepthStencilState.BackFace })
        {
            face->StencilFailOp = D3D12_STENCIL_OP_KEEP;
            face->StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
            face->StencilPassOp = D3D12_STENCIL_OP_KEEP;
            face->StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        }
        desc.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 2;
        desc.RTVFormats[0] = DXGI_FORMAT_R32_UINT;
        desc.RTVFormats[1] = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.SampleDesc.Quality = 0;
    }

    HRESULT createTargets(ID3D12Device* device)
    {
        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heap.NumDescriptors = 4;
        HRESULT hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&rtvHeap_));
        if (FAILED(hr))
            return hr;
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        heap.NumDescriptors = 2;
        hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&dsvHeap_));
        if (FAILED(hr))
            return hr;
        rtvStride_ = device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        dsvStride_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
        if (rtvStride_ == 0 || dsvStride_ == 0)
            return R5_UNEXPECTED;

        try
        {
            targets_.resize(views_.size());
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        UINT64 totalReadback = 0;
        for (std::size_t i = 0; i < targets_.size(); ++i)
        {
            hr = createTarget(device, i);
            if (FAILED(hr))
                return hr;
            const Target& target = targets_[i];
            if (totalReadback > UINT64_MAX - target.idBytes - target.colorBytes - target.depthBytes)
                return E_INVALIDARG;
            totalReadback += target.idBytes + target.colorBytes + target.depthBytes;
            if (totalReadback > kMaxViewReadbackBytes * targets_.size())
                return E_INVALIDARG;
        }
        return S_OK;
    }

    HRESULT createTarget(ID3D12Device* device, std::size_t index)
    {
        const level_view::View& view = views_[index];
        Target& target = targets_[index];
        D3D12_HEAP_PROPERTIES defaultHeap{};
        defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;

        D3D12_RESOURCE_DESC idDesc = textureDesc(
            view.width, view.height, DXGI_FORMAT_R32_UINT, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
        D3D12_CLEAR_VALUE idClear{};
        idClear.Format = idDesc.Format;
        HRESULT hr = createTexture(device, &defaultHeap, idDesc,
            D3D12_RESOURCE_STATE_RENDER_TARGET, &idClear, &target.id);
        if (FAILED(hr))
            return hr;
        D3D12_RESOURCE_DESC colorDesc = textureDesc(
            view.width, view.height, DXGI_FORMAT_R8G8B8A8_UNORM,
            D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
        D3D12_CLEAR_VALUE colorClear{};
        colorClear.Format = colorDesc.Format;
        hr = createTexture(device, &defaultHeap, colorDesc,
            D3D12_RESOURCE_STATE_RENDER_TARGET, &colorClear, &target.color);
        if (FAILED(hr))
            return hr;
        D3D12_RESOURCE_DESC depthDesc = textureDesc(
            view.width, view.height, DXGI_FORMAT_D32_FLOAT,
            D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
        D3D12_CLEAR_VALUE depthClear{};
        depthClear.Format = DXGI_FORMAT_D32_FLOAT;
        depthClear.DepthStencil.Depth = 1.0f;
        hr = createTexture(device, &defaultHeap, depthDesc,
            D3D12_RESOURCE_STATE_DEPTH_WRITE, &depthClear, &target.depth);
        if (FAILED(hr))
            return hr;

        D3D12_CPU_DESCRIPTOR_HANDLE rtv = offset(
            rtvHeap_->GetCPUDescriptorHandleForHeapStart(), rtvStride_, index * 2);
        D3D12_RENDER_TARGET_VIEW_DESC idRtv{};
        idRtv.Format = DXGI_FORMAT_R32_UINT;
        idRtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        device->CreateRenderTargetView(target.id.Get(), &idRtv, rtv);
        D3D12_RENDER_TARGET_VIEW_DESC colorRtv{};
        colorRtv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        colorRtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        device->CreateRenderTargetView(target.color.Get(), &colorRtv,
            offset(rtv, rtvStride_, 1));

        D3D12_CPU_DESCRIPTOR_HANDLE dsv = offset(
            dsvHeap_->GetCPUDescriptorHandleForHeapStart(), dsvStride_, index);
        D3D12_DEPTH_STENCIL_VIEW_DESC depthView{};
        depthView.Format = DXGI_FORMAT_D32_FLOAT;
        depthView.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
        device->CreateDepthStencilView(target.depth.Get(), &depthView, dsv);

        hr = footprint(device, idDesc, target.idFootprint, target.idRows, target.idBytes);
        if (FAILED(hr))
            return hr;
        hr = footprint(device, colorDesc, target.colorFootprint,
            target.colorRows, target.colorBytes);
        if (FAILED(hr))
            return hr;
        hr = footprint(device, depthDesc, target.depthFootprint,
            target.depthRows, target.depthBytes);
        if (FAILED(hr))
            return hr;
        if (target.idFootprint.Format != DXGI_FORMAT_R32_UINT ||
            target.colorFootprint.Format != DXGI_FORMAT_R8G8B8A8_UNORM ||
            target.depthFootprint.Format != DXGI_FORMAT_D32_FLOAT ||
            target.idRows != view.height || target.colorRows != view.height ||
            target.depthRows != view.height)
        {
            return R5_UNEXPECTED;
        }
        const UINT64 sum = target.idBytes + target.colorBytes + target.depthBytes;
        if (sum > kMaxViewReadbackBytes)
            return E_INVALIDARG;

        hr = createReadback(device, target.idBytes, &target.idReadback);
        if (FAILED(hr))
            return hr;
        hr = createReadback(device, target.colorBytes, &target.colorReadback);
        if (FAILED(hr))
            return hr;
        hr = createReadback(device, target.depthBytes, &target.depthReadback);
        if (FAILED(hr))
            return hr;
        hr = mapReadback(target.idReadback.Get(), target.idBytes, &target.idCpu);
        if (FAILED(hr))
            return hr;
        hr = mapReadback(target.colorReadback.Get(), target.colorBytes, &target.colorCpu);
        if (FAILED(hr))
            return hr;
        return mapReadback(target.depthReadback.Get(), target.depthBytes, &target.depthCpu);
    }

    HRESULT recordView(ID3D12GraphicsCommandList* list, FrameArena* arena, std::size_t index)
    {
        const level_view::View& view = views_[index];
        Target& target = targets_[index];
        D3D12_CPU_DESCRIPTOR_HANDLE rtv = offset(
            rtvHeap_->GetCPUDescriptorHandleForHeapStart(), rtvStride_, index * 2);
        D3D12_CPU_DESCRIPTOR_HANDLE dsv = offset(
            dsvHeap_->GetCPUDescriptorHandleForHeapStart(), dsvStride_, index);
        constexpr float zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        list->ClearRenderTargetView(rtv, zero, 0, nullptr);
        list->ClearRenderTargetView(offset(rtv, rtvStride_, 1), zero, 0, nullptr);
        list->ClearDepthStencilView(
            dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

        D3D12_VIEWPORT viewport{};
        viewport.TopLeftX = 0.0f;
        viewport.TopLeftY = 0.0f;
        viewport.Width = static_cast<float>(view.width);
        viewport.Height = static_cast<float>(view.height);
        viewport.MinDepth = 0.0f;
        viewport.MaxDepth = 1.0f;
        D3D12_RECT scissor{};
        scissor.left = 0;
        scissor.top = 0;
        scissor.right = static_cast<LONG>(view.width);
        scissor.bottom = static_cast<LONG>(view.height);
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->OMSetRenderTargets(2, &rtv, TRUE, &dsv);

        try
        {
            target.issued.reserve(view.draws.size());
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        const bool isMain = !view.pip;
        for (const level_view::Draw& draw : view.draws)
        {
            if (isMain && options_.fault.kind == r5::LevelDrawFaultKind::Omit &&
                draw.ordinal == options_.fault.omitOrdinal)
            {
                continue;
            }
            ID3D12Resource* vertex = nullptr;
            ID3D12Resource* indexBuffer = nullptr;
            UINT64 vertexBytes = 0;
            UINT64 indexBytes = 0;
            HRESULT hr = levelLookup(false, false, draw.vb, &vertex, &vertexBytes);
            if (FAILED(hr))
                return hr;
            hr = levelLookup(false, true, draw.ib, &indexBuffer, &indexBytes);
            if (FAILED(hr))
                return hr;
            const UINT64 vertexEnd = static_cast<UINT64>(draw.baseVertex) + draw.vertexCount;
            const UINT64 indexEnd = static_cast<UINT64>(draw.firstIndex) + draw.indexCount;
            if (draw.stride < sizeof(float) * 3 || vertexBytes > UINT_MAX ||
                indexBytes > UINT_MAX || vertexEnd > vertexBytes / draw.stride ||
                indexEnd > indexBytes / sizeof(std::uint16_t))
            {
                return E_INVALIDARG;
            }

            Constants constants{};
            std::memcpy(constants.viewProjection, view.viewProjection,
                sizeof constants.viewProjection);
            if (isMain && options_.fault.kind == r5::LevelDrawFaultKind::Shift)
            {
                for (std::size_t row = 0; row < 4; ++row)
                {
                    constants.viewProjection[row * 4 + 0] +=
                        0.125f * constants.viewProjection[row * 4 + 3];
                }
            }
            constants.visual = draw.visual;
            constants.material = draw.material;
            UploadSlice upload{};
            hr = arena->constants(&constants, sizeof constants, upload);
            if (FAILED(hr))
                return hr;
            list->SetGraphicsRootConstantBufferView(0, upload.gpu);

            D3D12_VERTEX_BUFFER_VIEW vb{};
            vb.BufferLocation = vertex->GetGPUVirtualAddress();
            vb.SizeInBytes = static_cast<UINT>(vertexBytes);
            vb.StrideInBytes = draw.stride;
            D3D12_INDEX_BUFFER_VIEW ib{};
            ib.BufferLocation = indexBuffer->GetGPUVirtualAddress();
            ib.SizeInBytes = static_cast<UINT>(indexBytes);
            ib.Format = DXGI_FORMAT_R16_UINT;
            list->IASetVertexBuffers(0, 1, &vb);
            list->IASetIndexBuffer(&ib);
            list->DrawIndexedInstanced(
                draw.indexCount, 1, draw.firstIndex, static_cast<INT>(draw.baseVertex), 0);
            target.issued.push_back(draw);
        }
        return S_OK;
    }

    HRESULT copyTargets(ID3D12GraphicsCommandList* list)
    {
        D3D12_RESOURCE_BARRIER barriers[6]{};
        for (std::size_t i = 0; i < targets_.size(); ++i)
        {
            barriers[i * 3] = transition(targets_[i].id.Get(),
                D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
            barriers[i * 3 + 1] = transition(targets_[i].color.Get(),
                D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
            barriers[i * 3 + 2] = transition(targets_[i].depth.Get(),
                D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE);
        }
        list->ResourceBarrier(6, barriers);

        for (Target& target : targets_)
        {
            copyTexture(list, target.idReadback.Get(), 0, target.idFootprint,
                target.id.Get());
            copyTexture(list, target.colorReadback.Get(), 0, target.colorFootprint,
                target.color.Get());
            copyTexture(list, target.depthReadback.Get(), 0, target.depthFootprint,
                target.depth.Get());
        }
        return S_OK;
    }

    HRESULT writeOutputs()
    {
        if (targets_.size() != 2 || views_.size() != 2 || pendingFence_ == 0)
            return R5_UNEXPECTED;
        std::vector<std::wstring> paths;
        std::vector<std::string> receipts;
        try
        {
            paths.reserve(8);
            receipts.reserve(2);
            for (const level_view::View& view : views_)
            {
                const wchar_t* name = view.pip ? L"pip" : L"main";
                paths.push_back(filePath(view.directory, name, L".id.raw"));
                paths.push_back(filePath(view.directory, name, L".color.raw"));
                paths.push_back(filePath(view.directory, name, L".depth.raw"));
                receipts.emplace_back();
                const Target& target = targets_[&view - views_.data()];
                receipts.back() = receipt(target.issued);
            }
            paths.insert(paths.begin() + 3, filePath(
                views_[0].directory, views_[0].pip ? L"pip" : L"main", L".issued"));
            paths.insert(paths.begin() + 7, filePath(
                views_[1].directory, views_[1].pip ? L"pip" : L"main", L".issued"));
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }

        std::vector<HANDLE> files(paths.size(), INVALID_HANDLE_VALUE);
        std::size_t created = 0;
        HRESULT hr = S_OK;
        for (std::size_t i = 0; i < files.size(); ++i)
        {
            files[i] = CreateFileW(paths[i].c_str(), GENERIC_WRITE, 0, nullptr,
                CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (files[i] == INVALID_HANDLE_VALUE)
            {
                hr = HRESULT_FROM_WIN32(GetLastError());
                break;
            }
            ++created;
        }
        if (SUCCEEDED(hr))
        {
            for (std::size_t i = 0; i < views_.size(); ++i)
            {
                const std::size_t base = i == 0 ? 0 : 4;
                Target& target = targets_[i];
                const level_view::View& view = views_[i];
                hr = writeTexture(files[base], target.idCpu, target.idFootprint,
                    view.width, view.height);
                if (FAILED(hr))
                    break;
                hr = writeTexture(files[base + 1], target.colorCpu, target.colorFootprint,
                    view.width, view.height);
                if (FAILED(hr))
                    break;
                hr = writeTexture(files[base + 2], target.depthCpu, target.depthFootprint,
                    view.width, view.height);
                if (FAILED(hr))
                    break;
                hr = writeFileContents(
                    files[base + 3], receipts[i].data(), receipts[i].size());
                if (FAILED(hr))
                    break;
            }
        }

        for (HANDLE file : files)
            if (file != INVALID_HANDLE_VALUE && !CloseHandle(file) && SUCCEEDED(hr))
                hr = HRESULT_FROM_WIN32(GetLastError());
        if (FAILED(hr))
        {
            for (std::size_t i = 0; i < created; ++i)
                DeleteFileW(paths[i].c_str());
        }
        return hr;
    }

    static std::wstring filePath(
        const std::wstring& directory, const wchar_t* view, const wchar_t* suffix)
    {
        std::wstring path = directory;
        if (!path.empty() && path.back() != L'\\' && path.back() != L'/')
            path.push_back(L'\\');
        path.append(view);
        path.append(suffix);
        return path;
    }

    static std::string receipt(const std::vector<level_view::Draw>& draws)
    {
        std::string text;
        for (const level_view::Draw& draw : draws)
        {
            text.append(std::to_string(draw.ordinal)).push_back(' ');
            text.append(std::to_string(draw.visual)).push_back(' ');
            text.append(std::to_string(draw.material)).push_back(' ');
            text.append(std::to_string(draw.vb)).push_back(' ');
            text.append(std::to_string(draw.ib)).push_back(' ');
            text.append(std::to_string(draw.stride)).push_back(' ');
            text.append(std::to_string(draw.baseVertex)).push_back(' ');
            text.append(std::to_string(draw.vertexCount)).push_back(' ');
            text.append(std::to_string(draw.firstIndex)).push_back(' ');
            text.append(std::to_string(draw.indexCount)).push_back('\n');
        }
        return text;
    }

    static HRESULT writeTexture(HANDLE file, const BYTE* cpu,
        const D3D12_SUBRESOURCE_FOOTPRINT& footprint, UINT width, UINT height)
    {
        if (file == INVALID_HANDLE_VALUE || cpu == nullptr || width == 0 || height == 0)
            return E_INVALIDARG;
        const UINT64 tightRow = static_cast<UINT64>(width) * 4;
        if (footprint.RowPitch < tightRow)
            return E_INVALIDARG;
        for (UINT y = 0; y < height; ++y)
        {
            const BYTE* row = cpu + static_cast<std::size_t>(y) *
                static_cast<std::size_t>(footprint.RowPitch);
            HRESULT hr = writeBytes(file, row, static_cast<std::size_t>(tightRow));
            if (FAILED(hr))
                return hr;
        }
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(file, &size))
            return HRESULT_FROM_WIN32(GetLastError());
        return size.QuadPart == static_cast<LONGLONG>(tightRow * height) ? S_OK : E_FAIL;
    }

    static HRESULT writeBytes(HANDLE file, const void* data, std::size_t bytes)
    {
        const auto* cursor = static_cast<const BYTE*>(data);
        std::size_t remaining = bytes;
        while (remaining != 0)
        {
            const DWORD chunk = remaining > UINT_MAX
                ? UINT_MAX
                : static_cast<DWORD>(remaining);
            DWORD written = 0;
            if (!WriteFile(file, cursor, chunk, &written, nullptr))
                return HRESULT_FROM_WIN32(GetLastError());
            if (written == 0 || written > chunk)
                return E_FAIL;
            cursor += written;
            remaining -= written;
        }
        return S_OK;
    }

    static HRESULT writeFileContents(HANDLE file, const void* data, std::size_t bytes)
    {
        HRESULT hr = writeBytes(file, data, bytes);
        if (FAILED(hr))
            return hr;
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(file, &size))
            return HRESULT_FROM_WIN32(GetLastError());
        return size.QuadPart == static_cast<LONGLONG>(bytes) ? S_OK : E_FAIL;
    }

    static D3D12_RESOURCE_DESC textureDesc(
        UINT width, UINT height, DXGI_FORMAT format, D3D12_RESOURCE_FLAGS flags)
    {
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        desc.Flags = flags;
        return desc;
    }

    static HRESULT createTexture(ID3D12Device* device, const D3D12_HEAP_PROPERTIES* heap,
        const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES state,
        const D3D12_CLEAR_VALUE* clear, ID3D12Resource** out)
    {
        return device->CreateCommittedResource(
            heap, D3D12_HEAP_FLAG_NONE, &desc, state, clear, IID_PPV_ARGS(out));
    }

    static HRESULT createReadback(ID3D12Device* device, UINT64 bytes, ID3D12Resource** out)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = bytes;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        return device->CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(out));
    }

    static HRESULT mapReadback(ID3D12Resource* resource, UINT64 bytes, BYTE** out)
    {
        if (resource == nullptr || out == nullptr || bytes > SIZE_MAX)
            return E_INVALIDARG;
        *out = nullptr;
        const D3D12_RANGE range{ 0, static_cast<SIZE_T>(bytes) };
        void* mapped = nullptr;
        const HRESULT hr = resource->Map(0, &range, &mapped);
        if (FAILED(hr))
            return hr;
        *out = static_cast<BYTE*>(mapped);
        return S_OK;
    }

    static HRESULT footprint(ID3D12Device* device, const D3D12_RESOURCE_DESC& desc,
        D3D12_SUBRESOURCE_FOOTPRINT& out, UINT& rows, UINT64& bytes)
    {
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT placed{};
        UINT64 rowPitch = 0;
        rows = 0;
        bytes = 0;
        device->GetCopyableFootprints(
            &desc, 0, 1, 0, &placed, &rows, &rowPitch, &bytes);
        if (rows == 0 || rowPitch == 0 || bytes == 0 ||
            placed.Footprint.Width != desc.Width ||
            placed.Footprint.Height != desc.Height ||
            placed.Footprint.Depth != 1)
        {
            return R5_UNEXPECTED;
        }
        out = placed.Footprint;
        return S_OK;
    }

    static D3D12_CPU_DESCRIPTOR_HANDLE offset(
        D3D12_CPU_DESCRIPTOR_HANDLE base, UINT stride, std::size_t index)
    {
        base.ptr += static_cast<SIZE_T>(stride * index);
        return base;
    }

    static D3D12_RESOURCE_BARRIER transition(
        ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
        D3D12_RESOURCE_STATES after)
    {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = resource;
        barrier.Transition.StateBefore = before;
        barrier.Transition.StateAfter = after;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        return barrier;
    }

    static void copyTexture(ID3D12GraphicsCommandList* list, ID3D12Resource* readback,
        UINT64 offset, const D3D12_SUBRESOURCE_FOOTPRINT& footprint,
        ID3D12Resource* source)
    {
        D3D12_TEXTURE_COPY_LOCATION destination{};
        destination.pResource = readback;
        destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        destination.PlacedFootprint.Offset = offset;
        destination.PlacedFootprint.Footprint = footprint;
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = source;
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        list->CopyTextureRegion(&destination, 0, 0, 0, &src, nullptr);
    }

    HRESULT poisonResult(HRESULT hr)
    {
        poison(hr);
        return hr;
    }

    void resetResources()
    {
        for (Target& target : targets_)
        {
            if (target.idCpu && target.idReadback)
                target.idReadback->Unmap(0, nullptr);
            if (target.colorCpu && target.colorReadback)
                target.colorReadback->Unmap(0, nullptr);
            if (target.depthCpu && target.depthReadback)
                target.depthReadback->Unmap(0, nullptr);
            target = Target{};
        }
        targets_.clear();
        pso_ = nullptr;
        cache_.reset();
        vs_.Reset();
        ps_.Reset();
        rtvHeap_.Reset();
        dsvHeap_.Reset();
        rtvStride_ = 0;
        dsvStride_ = 0;
    }

    std::vector<level_view::View> views_;
    std::vector<Target> targets_;
    r5::LevelDrawOptions options_{};
    std::unique_ptr<PipelineCache> cache_;
    Microsoft::WRL::ComPtr<ID3DBlob> vs_;
    Microsoft::WRL::ComPtr<ID3DBlob> ps_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dsvHeap_;
    ID3D12PipelineState* pso_ = nullptr;
    UINT rtvStride_ = 0;
    UINT dsvStride_ = 0;
    UINT64 pendingFence_ = 0;
    HRESULT brokenHr_ = S_OK;
    bool recording_ = false;
    bool resourcesReady_ = false;
    bool done_ = false;
};

} // namespace r5::native
