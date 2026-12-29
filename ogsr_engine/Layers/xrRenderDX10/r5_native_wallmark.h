#pragma once
#include "../../Include/r5_diag_gate.h"

// N7 M4 native level wallmarks. Header-only D3D12 pass over the frozen B
// stream. CPU compile uses strict O3; reflection pins every resource before
// a PSO is created. Per-target descriptors are retired by the caller's
// frame ring and are never rewritten while in flight.
// Author - mai-code-2 (GitHub Copilot, T3 Code).

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "../../Include/level_view.h"
#include "../../Include/level_wallmark.h"
#include "../../Include/level_wallmark_shader.h"
#include "../../Include/r5_audit.h"
#include "../../Include/level_texture.h"
#include "r5_native_arena.h"
#include "r5_native_level.h"
#include "r5_native_textures.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

class WallmarkPass
{
public:
    class Target
    {
    public:
        Target() = default;
        Target(const Target&) = delete;
        Target& operator=(const Target&) = delete;
        Target(Target&& other) noexcept = default;
        Target& operator=(Target&& other) noexcept = default;

        void reset() noexcept
        {
            heap_.Reset();
            descriptorCount_ = 0;
            stride_ = 0;
            issued_.clear();
        }

        HRESULT prepare(ID3D12Device* device, ID3D12Resource* id,
            const level_wallmark::Stream& stream)
        {
            reset();
            if (device == nullptr || id == nullptr || !stream.active)
                return E_INVALIDARG;
            if (stream.draws.size() > level_wallmark::kMaxDraws)
                return E_INVALIDARG;
            const D3D12_RESOURCE_DESC idDesc = id->GetDesc();
            if (idDesc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
                idDesc.DepthOrArraySize != 1 || idDesc.MipLevels != 1 ||
                idDesc.Format != DXGI_FORMAT_R32_UINT ||
                idDesc.SampleDesc.Count != 1 || idDesc.SampleDesc.Quality != 0 ||
                (idDesc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
            {
                return E_INVALIDARG;
            }
            const UINT descriptors =
                static_cast<UINT>(stream.draws.size()) + 1u;
            D3D12_DESCRIPTOR_HEAP_DESC heap{};
            heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
            heap.NumDescriptors = descriptors;
            heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
            Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> fresh;
            HRESULT hr = device->CreateDescriptorHeap(
                &heap, IID_PPV_ARGS(&fresh));
            if (FAILED(hr) || !fresh)
                return FAILED(hr) ? hr : E_FAIL;
            const UINT stride = device->GetDescriptorHandleIncrementSize(
                D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            if (stride == 0)
                return R5_UNEXPECTED;

            D3D12_CPU_DESCRIPTOR_HANDLE cpu =
                fresh->GetCPUDescriptorHandleForHeapStart();
            D3D12_SHADER_RESOURCE_VIEW_DESC idView{};
            idView.Format = DXGI_FORMAT_R32_UINT;
            idView.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            idView.Shader4ComponentMapping =
                D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            idView.Texture2D.MostDetailedMip = 0;
            idView.Texture2D.MipLevels = 1;
            device->CreateShaderResourceView(id, &idView, cpu);

            for (std::size_t i = 0; i < stream.draws.size(); ++i)
            {
                ID3D12Resource* resource = nullptr;
                D3D12_SHADER_RESOURCE_VIEW_DESC descriptor{};
                D3D12_CPU_DESCRIPTOR_HANDLE source{};
                D3D12_GPU_DESCRIPTOR_HANDLE sourceGpu{};
                hr = textureLookup(stream.draws[i].image, &resource,
                    &descriptor, &source, &sourceGpu);
                if (FAILED(hr))
                    return hr;
                if (resource == nullptr || source.ptr == 0 ||
                    sourceGpu.ptr == 0 ||
                    descriptor.Format == DXGI_FORMAT_UNKNOWN ||
                    descriptor.ViewDimension !=
                        D3D12_SRV_DIMENSION_TEXTURE2D)
                {
                    return R5_UNEXPECTED;
                }
                const D3D12_RESOURCE_DESC resourceDesc =
                    resource->GetDesc();
                if (resourceDesc.Dimension !=
                        D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
                    resourceDesc.DepthOrArraySize != 1 ||
                    resourceDesc.MipLevels == 0 ||
                    resourceDesc.Format != descriptor.Format)
                {
                    return R5_UNEXPECTED;
                }
                // Ensure all mips are accessible: use full mip chain.
                descriptor.Texture2D.MostDetailedMip = 0;
                descriptor.Texture2D.MipLevels = resourceDesc.MipLevels;
                descriptor.Texture2D.ResourceMinLODClamp = 0.0f;
                cpu.ptr += static_cast<SIZE_T>(stride);
                device->CreateShaderResourceView(resource, &descriptor, cpu);
            }

            try
            {
                issued_.reserve(stream.draws.size());
            }
            catch (...)
            {
                return E_OUTOFMEMORY;
            }
            heap_ = std::move(fresh);
            descriptorCount_ = descriptors;
            stride_ = stride;
            return S_OK;
        }

        ID3D12DescriptorHeap* heap() const noexcept
        {
            return heap_.Get();
        }

        D3D12_GPU_DESCRIPTOR_HANDLE id() const noexcept
        {
            D3D12_GPU_DESCRIPTOR_HANDLE handle{};
            if (heap_)
                handle = heap_->GetGPUDescriptorHandleForHeapStart();
            return handle;
        }

        D3D12_GPU_DESCRIPTOR_HANDLE texture(std::size_t draw) const noexcept
        {
            D3D12_GPU_DESCRIPTOR_HANDLE handle{};
            if (!heap_ || descriptorCount_ == 0 ||
                draw >= descriptorCount_ - 1)
                return handle;
            handle = heap_->GetGPUDescriptorHandleForHeapStart();
            handle.ptr += static_cast<UINT64>(
                stride_) * static_cast<UINT64>(draw + 1);
            return handle;
        }

        std::vector<level_wallmark::Draw>& issued() noexcept
        {
            return issued_;
        }

        const std::vector<level_wallmark::Draw>& issued() const noexcept
        {
            return issued_;
        }

        void clearIssued() noexcept
        {
            issued_.clear();
        }

    private:
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
        UINT descriptorCount_ = 0;
        UINT stride_ = 0;
        std::vector<level_wallmark::Draw> issued_;
    };

    HRESULT prepare(ID3D12Device* device)
    {
        if (device == nullptr)
            return E_INVALIDARG;

        // Fetch and validate mip bias from the texture catalog.
        const level_texture::Catalog& texCat = level_texture::instance();
        if (!texCat.ready)
            return E_INVALIDARG;
        float bias = texCat.sampler.mipBias;
        if (!std::isfinite(bias))
            return E_INVALIDARG;
        // D3D12 mip LOD bias range per SDK: [D3D12_MIP_LOD_BIAS_MIN, D3D12_MIP_LOD_BIAS_MAX] = [-16.0, 15.99].
        if (bias < D3D12_MIP_LOD_BIAS_MIN || bias > D3D12_MIP_LOD_BIAS_MAX)
            return E_INVALIDARG;

        // If already prepared, check if bias changed (fail closed until reset).
        if (root_) {
            if (device_ != device)
                return R5_UNEXPECTED;
            if (mipBiasCached_ && cachedMipBias_ == bias)
                return S_OK;
            // Bias changed: must reset and re-prepare.
            return E_INVALIDARG;
        }

        cachedMipBias_ = bias;
        mipBiasCached_ = true;

        Microsoft::WRL::ComPtr<ID3DBlob> vs;
        Microsoft::WRL::ComPtr<ID3DBlob> ps;
        HRESULT hr = compileStage("VSMain", "vs_5_0", vs);
        if (FAILED(hr))
            return fail(hr);
        hr = compileStage("PSMain", "ps_5_0", ps);
        if (FAILED(hr))
            return fail(hr);
        hr = reflectVertex(vs.Get());
        if (FAILED(hr))
            return fail(hr);
        hr = reflectPixel(ps.Get());
        if (FAILED(hr))
            return fail(hr);
        hr = createRoot(device);
        if (FAILED(hr))
            return fail(hr);
        hr = createPso(device, vs.Get(), ps.Get(), 24u, psos_[0]);
        if (FAILED(hr))
            return fail(hr);
        hr = createPso(device, vs.Get(), ps.Get(), 28u, psos_[1]);
        if (FAILED(hr))
            return fail(hr);

        vs_ = std::move(vs);
        ps_ = std::move(ps);
        device_ = device;
        return S_OK;
    }

    HRESULT record(ID3D12GraphicsCommandList* list, FrameArena* arena,
        const level_view::View& view, Target& target,
        ID3D12Resource* id, D3D12_CPU_DESCRIPTOR_HANDLE albedoRtv,
        D3D12_CPU_DESCRIPTOR_HANDLE dsv, const D3D12_VIEWPORT& viewport,
        const D3D12_RECT& scissor)
    {
        target.clearIssued();
        if (!view.wallmarks.active ||
            view.wallmarks.draws.size() > level_wallmark::kMaxDraws)
        {
            return E_INVALIDARG;
        }
        if (view.wallmarks.draws.empty())
            return S_OK;
        if (list == nullptr || arena == nullptr || id == nullptr ||
            albedoRtv.ptr == 0 || dsv.ptr == 0 || !root_ ||
            !target.heap())
        {
            return E_INVALIDARG;
        }

        try
        {
            target.issued().reserve(view.wallmarks.draws.size());
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }

        list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
        D3D12_RESOURCE_BARRIER barrier =
            transition(id, D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &barrier);
        ID3D12DescriptorHeap* const targetHeap = target.heap();
        list->SetDescriptorHeaps(1, &targetHeap);
        list->SetGraphicsRootSignature(root_.Get());
        list->SetGraphicsRootDescriptorTable(2, target.id());
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->OMSetRenderTargets(1, &albedoRtv, FALSE, &dsv);

        for (std::size_t i = 0; i < view.wallmarks.draws.size(); ++i)
        {
            const level_wallmark::Draw& draw = view.wallmarks.draws[i];
            ID3D12PipelineState* pso =
                psoForUv(draw.uvOffset);
            const D3D12_GPU_DESCRIPTOR_HANDLE texture = target.texture(i);
            if (pso == nullptr || texture.ptr == 0)
                return R5_UNEXPECTED;

            ID3D12Resource* vertex = nullptr;
            ID3D12Resource* indexBuffer = nullptr;
            UINT64 vertexBytes = 0;
            UINT64 indexBytes = 0;
            HRESULT hr = levelLookup(false, false, draw.vb,
                &vertex, &vertexBytes);
            if (FAILED(hr))
                return hr;
            hr = levelLookup(false, true, draw.ib,
                &indexBuffer, &indexBytes);
            if (FAILED(hr))
                return hr;
            const UINT64 vertexEnd =
                static_cast<UINT64>(draw.baseVertex) + draw.vertexCount;
            const UINT64 indexEnd =
                static_cast<UINT64>(draw.firstIndex) + draw.indexCount;
            if (vertexBytes > UINT_MAX || indexBytes > UINT_MAX ||
                vertexEnd > vertexBytes / draw.stride ||
                indexEnd > indexBytes / sizeof(std::uint16_t))
            {
                return E_INVALIDARG;
            }

            level_wallmark::Constants constants{};
            std::memcpy(constants.viewProjection, view.wallmarks.viewProjection,
                sizeof constants.viewProjection);
            for (std::size_t axis = 0; axis < 3; ++axis)
            {
                constants.eye[axis] = view.wallmarks.eye[axis];
                constants.direction[axis] =
                    view.wallmarks.direction[axis];
            }
            UploadSlice upload{};
            hr = arena->constants(
                &constants, sizeof constants, upload);
            if (FAILED(hr))
                return hr;

            D3D12_VERTEX_BUFFER_VIEW vb{};
            vb.BufferLocation = vertex->GetGPUVirtualAddress();
            vb.SizeInBytes = static_cast<UINT>(vertexBytes);
            vb.StrideInBytes = draw.stride;
            D3D12_INDEX_BUFFER_VIEW ib{};
            ib.BufferLocation = indexBuffer->GetGPUVirtualAddress();
            ib.SizeInBytes = static_cast<UINT>(indexBytes);
            ib.Format = DXGI_FORMAT_R16_UINT;
            list->SetPipelineState(pso);
            list->SetGraphicsRootConstantBufferView(0, upload.gpu);
            list->SetGraphicsRootDescriptorTable(1, texture);
            list->IASetVertexBuffers(0, 1, &vb);
            list->IASetIndexBuffer(&ib);
            list->DrawIndexedInstanced(draw.indexCount, 1,
                draw.firstIndex,
                static_cast<INT>(draw.baseVertex), 0);
            try
            {
                target.issued().push_back(draw);
            }
            catch (...)
            {
                return E_OUTOFMEMORY;
            }
        }

        list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
        barrier = transition(id,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
            D3D12_RESOURCE_STATE_RENDER_TARGET);
        list->ResourceBarrier(1, &barrier);
        return S_OK;
    }

    static std::string receipt(const Target& target)
    {
        std::string bytes;
        bytes.reserve(target.issued().size() * 14u *
            sizeof(std::uint32_t));
        for (const level_wallmark::Draw& draw : target.issued())
        {
            std::uint32_t distanceBits = 0;
            std::memcpy(&distanceBits, &draw.distance2,
                sizeof distanceBits);
            const std::uint32_t row[14] = {
                draw.ordinal, draw.visual, draw.material,
                draw.vb, draw.ib, draw.stride,
                draw.baseVertex, draw.vertexCount,
                draw.firstIndex, draw.indexCount,
                draw.image, draw.uvOffset, distanceBits,
                static_cast<std::uint32_t>(draw.lod),
            };
            for (std::uint32_t word : row)
            {
                for (unsigned shift = 0; shift < 32; shift += 8)
                    bytes.push_back(static_cast<char>(
                        (word >> shift) & 0xffu));
            }
        }
        return bytes;
    }

    void reset() noexcept
    {
        psos_[0].Reset();
        psos_[1].Reset();
        root_.Reset();
        vs_.Reset();
        ps_.Reset();
        device_ = nullptr;
        cachedMipBias_ = 0.0f;
        mipBiasCached_ = false;
    }

private:
    HRESULT fail(HRESULT hr) noexcept
    {
        reset();
        return FAILED(hr) ? hr : E_FAIL;
    }

    static HRESULT compileStage(const char* entry, const char* profile,
        Microsoft::WRL::ComPtr<ID3DBlob>& out)
    {
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS |
            D3DCOMPILE_OPTIMIZATION_LEVEL3 |
            D3DCOMPILE_WARNINGS_ARE_ERRORS;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        // Native-only matches R4's normal order; hybrid keeps its M1 output.
        const D3D_SHADER_MACRO r4Order[] = {{"R4_NORMAL_ORDER", "1"}, {nullptr, nullptr}};
        const HRESULT hr = r5_shader::compile(level_wallmark::source,
            sizeof(level_wallmark::source) - 1,
            "level_wallmark_shader.h",
            r5_audit::nativeOnlyRequested() && !r5_diag_gate::has("-m3_omit_wmorder") ? r4Order : nullptr, nullptr, entry, profile,
            flags, 0, &out, &errors);
        if (FAILED(hr) || !out || out->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    static HRESULT reflectVertex(ID3DBlob* code)
    {
        if (code == nullptr)
            return E_INVALIDARG;
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection> reflection;
        HRESULT hr = D3DReflect(code->GetBufferPointer(),
            code->GetBufferSize(), IID_PPV_ARGS(&reflection));
        if (FAILED(hr) || !reflection)
            return FAILED(hr) ? hr : E_FAIL;
        D3D12_SHADER_DESC shader{};
        hr = reflection->GetDesc(&shader);
        if (FAILED(hr) || shader.ConstantBuffers != 1 ||
            shader.BoundResources != 1)
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        D3D12_SHADER_INPUT_BIND_DESC bind{};
        hr = reflection->GetResourceBindingDesc(0, &bind);
        if (FAILED(hr) || bind.Type != D3D_SIT_CBUFFER ||
            bind.BindPoint != 0 || bind.BindCount != 1 ||
            bind.Space != 0 || bind.Name == nullptr ||
            std::strcmp(bind.Name, "WallmarkConstants") != 0)
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        ID3D12ShaderReflectionConstantBuffer* buffer =
            reflection->GetConstantBufferByIndex(0);
        if (buffer == nullptr)
            return R5_UNEXPECTED;
        D3D12_SHADER_BUFFER_DESC bufferDesc{};
        hr = buffer->GetDesc(&bufferDesc);
        if (FAILED(hr))
            return hr;
        if (bufferDesc.Size != 96 || bufferDesc.Variables != 3)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        const char* names[3] = {
            "viewProjection", "eye", "direction",
        };
        const UINT offsets[3] = { 0, 64, 80 };
        const UINT sizes[3] = { 64, 16, 16 };
        for (UINT i = 0; i < 3; ++i)
        {
            ID3D12ShaderReflectionVariable* variable =
                buffer->GetVariableByName(names[i]);
            if (variable == nullptr)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            D3D12_SHADER_VARIABLE_DESC variableDesc{};
            hr = variable->GetDesc(&variableDesc);
            if (FAILED(hr))
                return hr;
            if (variableDesc.StartOffset != offsets[i] ||
                variableDesc.Size != sizes[i])
            {
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            }
        }
        return S_OK;
    }

    static HRESULT reflectPixel(ID3DBlob* code)
    {
        if (code == nullptr)
            return E_INVALIDARG;
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection> reflection;
        HRESULT hr = D3DReflect(code->GetBufferPointer(),
            code->GetBufferSize(), IID_PPV_ARGS(&reflection));
        if (FAILED(hr) || !reflection)
            return FAILED(hr) ? hr : E_FAIL;
        D3D12_SHADER_DESC shader{};
        hr = reflection->GetDesc(&shader);
        if (FAILED(hr) || shader.ConstantBuffers != 0 ||
            shader.BoundResources != 3)
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        bool base = false;
        bool id = false;
        bool sampler = false;
        for (UINT i = 0; i < shader.BoundResources; ++i)
        {
            D3D12_SHADER_INPUT_BIND_DESC bind{};
            hr = reflection->GetResourceBindingDesc(i, &bind);
            if (FAILED(hr) || bind.BindCount != 1 || bind.Space != 0)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            if (bind.Type == D3D_SIT_TEXTURE &&
                bind.BindPoint == 0 &&
                bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D)
            {
                base = true;
            }
            else if (bind.Type == D3D_SIT_TEXTURE &&
                bind.BindPoint == 1 &&
                bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D)
            {
                id = true;
            }
            else if (bind.Type == D3D_SIT_SAMPLER &&
                bind.BindPoint == 0)
            {
                sampler = true;
            }
            else
            {
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            }
        }
        return base && id && sampler
            ? S_OK : HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    }

    HRESULT createRoot(ID3D12Device* device)
    {
        D3D12_DESCRIPTOR_RANGE ranges[2]{};
        for (UINT i = 0; i < 2; ++i)
        {
            ranges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            ranges[i].NumDescriptors = 1;
            ranges[i].BaseShaderRegister = i;
            ranges[i].RegisterSpace = 0;
            ranges[i].OffsetInDescriptorsFromTableStart = 0;
        }
        D3D12_ROOT_PARAMETER params[3]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[0].Descriptor.ShaderRegister = 0;
        params[0].Descriptor.RegisterSpace = 0;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        params[1].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable.NumDescriptorRanges = 1;
        params[1].DescriptorTable.pDescriptorRanges = &ranges[0];
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[2].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[2].DescriptorTable.NumDescriptorRanges = 1;
        params[2].DescriptorTable.pDescriptorRanges = &ranges[1];
        params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.MipLODBias = cachedMipBias_;
        sampler.MaxAnisotropy = 1;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        sampler.BorderColor =
            D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK;
        sampler.MinLOD = 0.0f;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        sampler.ShaderRegister = 0;
        sampler.RegisterSpace = 0;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_ROOT_SIGNATURE_DESC rootDesc{};
        rootDesc.NumParameters = 3;
        rootDesc.pParameters = params;
        rootDesc.NumStaticSamplers = 1;
        rootDesc.pStaticSamplers = &sampler;
        rootDesc.Flags =
            D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;
        Microsoft::WRL::ComPtr<ID3DBlob> blob;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = D3D12SerializeRootSignature(
            &rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors);
        if (FAILED(hr) || !blob || blob->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        hr = device->CreateRootSignature(0, blob->GetBufferPointer(),
            blob->GetBufferSize(), IID_PPV_ARGS(&root_));
        return FAILED(hr) || !root_ ? (FAILED(hr) ? hr : E_FAIL) : S_OK;
    }

    HRESULT createPso(ID3D12Device* device, ID3DBlob* vs,
        ID3DBlob* ps, UINT uvOffset,
        Microsoft::WRL::ComPtr<ID3D12PipelineState>& out)
    {
        if (uvOffset != 24u && uvOffset != 28u)
            return E_INVALIDARG;
        D3D12_INPUT_ELEMENT_DESC input[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TANGENT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "BINORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R16G16_SINT, 0, uvOffset,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root_.Get();
        desc.VS.pShaderBytecode = vs->GetBufferPointer();
        desc.VS.BytecodeLength = vs->GetBufferSize();
        desc.PS.pShaderBytecode = ps->GetBufferPointer();
        desc.PS.BytecodeLength = ps->GetBufferSize();
        desc.InputLayout.pInputElementDescs = input;
        desc.InputLayout.NumElements =
            static_cast<UINT>(sizeof(input) / sizeof(input[0]));
        desc.BlendState.IndependentBlendEnable = FALSE;
        D3D12_RENDER_TARGET_BLEND_DESC& blend =
            desc.BlendState.RenderTarget[0];
        blend.BlendEnable = TRUE;
        blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        blend.BlendOp = D3D12_BLEND_OP_ADD;
        blend.SrcBlendAlpha = D3D12_BLEND_ZERO;
        blend.DestBlendAlpha = D3D12_BLEND_ONE;
        blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        blend.LogicOpEnable = FALSE;
        blend.LogicOp = D3D12_LOGIC_OP_NOOP;
        blend.RenderTargetWriteMask =
            D3D12_COLOR_WRITE_ENABLE_RED |
            D3D12_COLOR_WRITE_ENABLE_GREEN |
            D3D12_COLOR_WRITE_ENABLE_BLUE;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
        desc.RasterizerState.FrontCounterClockwise = FALSE;
        desc.RasterizerState.DepthBias = 0;
        desc.RasterizerState.DepthBiasClamp = 0.0f;
        desc.RasterizerState.SlopeScaledDepthBias = 0.0f;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.RasterizerState.MultisampleEnable = FALSE;
        desc.RasterizerState.AntialiasedLineEnable = FALSE;
        desc.RasterizerState.ForcedSampleCount = 0;
        desc.RasterizerState.ConservativeRaster =
            D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
        desc.DepthStencilState.DepthEnable = TRUE;
        desc.DepthStencilState.DepthWriteMask =
            D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.DepthStencilState.DepthFunc =
            D3D12_COMPARISON_FUNC_LESS_EQUAL;
        desc.DepthStencilState.StencilEnable = FALSE;
        desc.IBStripCutValue =
            D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
        desc.PrimitiveTopologyType =
            D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        const HRESULT hr = r5_shader::graphicsPipeline(device,
            &desc, IID_PPV_ARGS(&out));
        return FAILED(hr) || !out
            ? (FAILED(hr) ? hr : E_FAIL) : S_OK;
    }

    ID3D12PipelineState* psoForUv(std::uint32_t uvOffset) const noexcept
    {
        if (uvOffset == 24u)
            return psos_[0].Get();
        if (uvOffset == 28u)
            return psos_[1].Get();
        return nullptr;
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
        barrier.Transition.Subresource =
            D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        return barrier;
    }

    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> psos_[2];
    Microsoft::WRL::ComPtr<ID3DBlob> vs_;
    Microsoft::WRL::ComPtr<ID3DBlob> ps_;
    ID3D12Device* device_ = nullptr;
    float cachedMipBias_ = 0.0f;
    bool mipBiasCached_ = false;
};

} // namespace r5::native
